#include "s9raw.h"
#include <arm_neon.h>
#include <math.h>
#include <string.h>

enum { BLACK = 64, FULL = 1023 - BLACK, MAX_GAIN = 960, MIN_EXPOSURE = 8, MAX_WIDTH = 4032, MAX_OUT = 1920 };

/* Linear light to video, sRGB's curve: 4096 steps are enough for 10-bit input with gains. The first call must be from one thread. */
static uint8_t curve[4096];
static void
make_curve(void)
{
	if (curve[4095] != 0) {
		return;
	}
	for (int i = 0; i < 4096; i++) {
		float v = (float)i / 4095;
		v = v <= 0.0031308f ? 12.92f * v : 1.055f * powf(v, 1 / 2.4f) - 0.055f;
		curve[i] = (uint8_t)(v * 255 + 0.5f);
	}
}

/* One cell (2x2 pixels), column c: rows a (green, red) and b (blue, green). Two cells share five bytes. */
static inline void
cell(const uint8_t *a, const uint8_t *b, uint32_t c, int *r, int *g, int *bl)
{
	uint32_t i = c / 2 * 5, k = c % 2 * 2;
	int g0 = a[i + k] << 2 | (a[i + 4] >> (2 * k) & 3), rr = a[i + k + 1] << 2 | (a[i + 4] >> (2 * k + 2) & 3);
	int bb = b[i + k] << 2 | (b[i + 4] >> (2 * k) & 3), g1 = b[i + k + 1] << 2 | (b[i + 4] >> (2 * k + 2) & 3);

	*r = rr;
	*g = (g0 + g1) >> 1;
	*bl = bb;
}
static inline int
limit(int v, int top)
{
	return v < 0 ? 0 : v > top ? top : v;
}

static inline float
between(float v, float low, float high)
{
	return v < low ? low : v > high ? high : v;
}

/* One row to plain numbers, black level taken off; below black stays below it, or noise would come out as light. Even columns, then odd. */
static void
unpack(const uint8_t *restrict p, int16_t *restrict even, int16_t *restrict odd, uint32_t width)
{
	static const uint8_t high_at[16] = { 0, 255, 1, 255, 2, 255, 3, 255, 5, 255, 6, 255, 7, 255, 8, 255 },
	    low_at[16] = { 4, 255, 4, 255, 4, 255, 4, 255, 9, 255, 9, 255, 9, 255, 9, 255 };
	static const int16_t down[8] = { 0, -2, -4, -6, 0, -2, -4, -6 };
	const uint8x16_t highs = vld1q_u8(high_at), lows = vld1q_u8(low_at);
	const int16x8_t shift = vld1q_s16(down), black = vdupq_n_s16(BLACK);
	uint32_t i = 0;

	/* eight pixels from ten bytes; it loads sixteen, so not at the very end */
	for (; (i + 4) * 5 <= width / 4 * 5; i += 2) {
		uint8x16_t raw = vld1q_u8(p + i * 5);
		uint16x8_t high = vshlq_n_u16(vreinterpretq_u16_u8(vqtbl1q_u8(raw, highs)), 2);
		uint16x8_t low = vandq_u16(vshlq_u16(vreinterpretq_u16_u8(vqtbl1q_u8(raw, lows)), shift), vdupq_n_u16(3));
		int16x8_t v = vsubq_s16(vreinterpretq_s16_u16(vorrq_u16(high, low)), black);
		vst1_s16(even + i * 2, vget_low_s16(vuzp1q_s16(v, v)));
		vst1_s16(odd + i * 2, vget_low_s16(vuzp2q_s16(v, v)));
	}
	for (; i < width / 4; i++) {
		int low = p[i * 5 + 4];
		even[i * 2] = (int16_t)((p[i * 5] << 2 | (low & 3)) - BLACK);
		odd[i * 2] = (int16_t)((p[i * 5 + 1] << 2 | (low >> 2 & 3)) - BLACK);
		even[i * 2 + 1] = (int16_t)((p[i * 5 + 2] << 2 | (low >> 4 & 3)) - BLACK);
		odd[i * 2 + 1] = (int16_t)((p[i * 5 + 3] << 2 | (low >> 6 & 3)) - BLACK);
	}
}

/* Where along one colour's samples (every second raw pixel, the first at `first`) a place in raw pixels lies: the sample before it, and how
 * far to the next in sixteenths */
static inline uint32_t
place(float at, uint32_t first, uint32_t count, int *part)
{
	float v = (at - (float)first) / 2;
	uint32_t i;

	v = v < 0 ? 0 : v > (float)count - 1.001f ? (float)count - 1.001f : v;
	i = (uint32_t)v;
	*part = (int)((v - (float)i) * 16 + 0.5f);
	return i;
}

/* Four picture pixels of one colour: each from the two samples at its place, loaded together, times their weights (sixteen in all) */
static inline int32x4_t
four(const int16_t *samples, const uint16_t *at, const int16_t *weights)
{
	int32x4_t pairs = vdupq_n_s32(0);

	pairs = vld1q_lane_s32((const int32_t *)(const void *)(samples + at[0]), pairs, 0);
	pairs = vld1q_lane_s32((const int32_t *)(const void *)(samples + at[1]), pairs, 1);
	pairs = vld1q_lane_s32((const int32_t *)(const void *)(samples + at[2]), pairs, 2);
	pairs = vld1q_lane_s32((const int32_t *)(const void *)(samples + at[3]), pairs, 3);
	int16x8_t two = vreinterpretq_s16_s32(pairs), w = vld1q_s16(weights);
	return vpaddq_s32(vmull_s16(vget_low_s16(two), vget_low_s16(w)), vmull_high_s16(two, w));
}

/* A raw row, unpacked, with room for the neighbours of its ends: even and odd columns, sample i at [i + PAD] */
enum { PAD = 8, HALF = MAX_WIDTH / 2 };	/* a whole step of eight at each end */
struct split {
	int16_t of[2][HALF + 2 * PAD];
};
/* What a raw row gives once its missing green is worked out: green at every pixel, and its red (even rows) or blue less the green there */
struct full {
	int16_t green[MAX_WIDTH + 4 * PAD], off[HALF + 2 * PAD];
};

static void
split_row(const uint8_t *raw, struct split *s, uint32_t width, float gain, uint32_t coloured)
{
	uint32_t half = width / 2;
	int16_t *c = s->of[coloured] + PAD;

	unpack(raw, s->of[0] + PAD, s->of[1] + PAD, width);
	/* red and blue in balance with green, or the slopes of one say nothing about the other; no brighter than green can get: white stays white */
	const int16_t by = (int16_t)(gain * 8192);	/* up to 3.2; every row ends in the padding or in the next field, so eight at a time is fine */
	for (uint32_t i = 0; i < half; i += 8) {
		int16x8_t v = vqrdmulhq_n_s16(vshlq_n_s16(vld1q_s16(c + i), 2), by);
		vst1q_s16(c + i, vminq_s16(v, vdupq_n_s16(FULL)));
	}
	for (uint32_t k = 0; k < 2; k++) {
		int16_t *v = s->of[k];
		v[PAD - 1] = v[PAD - 2] = v[PAD];
		v[half + PAD] = v[half + PAD + 1] = v[half + PAD - 1];
	}
}

/* The green a red or blue pixel didn't see: along the edge there, not across it, and with the detail its own colour shows (Hamilton and Adams).
 * r: the rows from two above to two below. detail: how much of that, less in the dark; same: differences up to about this are noise. */
static void
fill_green(const struct split *const r[5], struct full *restrict f, uint32_t width, uint32_t coloured, float detail, float same)
{
	const uint32_t half = width / 2;
	const int16_t *restrict c = r[2]->of[coloured] + PAD, *restrict g = r[2]->of[1 - coloured] + PAD;
	const int16_t *restrict up = r[1]->of[coloured] + PAD, *restrict down = r[3]->of[coloured] + PAD;
	const int16_t *restrict above = r[0]->of[coloured] + PAD, *restrict below = r[4]->of[coloured] + PAD;
	/* the greens left and right of colour sample i */
	const int16_t *restrict left = coloured ? g : g - 1, *restrict right = coloured ? g + 1 : g;
	int16_t *restrict off = f->off + PAD, *restrict green = f->green + PAD;
	const int16x8_t much = vdupq_n_s16((int16_t)(detail * 8192)), noise = vdupq_n_s16((int16_t)same);

	for (uint32_t i = 0; i < half; i += 8) {
		int16x8_t here = vld1q_s16(c + i), l = vld1q_s16(left + i), rr = vld1q_s16(right + i), u = vld1q_s16(up + i), d = vld1q_s16(down + i);
		int16x8_t twice = vshlq_n_s16(here, 1);
		int16x8_t bend_h = vsubq_s16(twice, vaddq_s16(vld1q_s16(c + (int)i - 1), vld1q_s16(c + i + 1)));
		int16x8_t bend_v = vsubq_s16(twice, vaddq_s16(vld1q_s16(above + i), vld1q_s16(below + i)));
		/* the middle of the two greens, and a quarter of the bend: (8192 * 2 >> 16 = 1/4) */
		int16x8_t h = vaddq_s16(vhaddq_s16(l, rr), vqdmulhq_s16(bend_h, much)), v = vaddq_s16(vhaddq_s16(u, d), vqdmulhq_s16(bend_v, much));
		int16x8_t across = vaddq_s16(vabdq_s16(l, rr), vabsq_s16(bend_h)), along = vaddq_s16(vabdq_s16(u, d), vabsq_s16(bend_v));
		/* half of each; three quarters of the smoother way if it is a little smoother; that alone if it is by far */
		int16x8_t both = vhaddq_s16(h, v), e = both;
		e = vbslq_s16(vcgtq_s16(along, vaddq_s16(across, noise)), vhaddq_s16(both, h), e);
		e = vbslq_s16(vcgtq_s16(across, vaddq_s16(along, noise)), vhaddq_s16(both, v), e);
		int16x8_t more = vaddq_s16(noise, noise);
		e = vbslq_s16(vcgtq_s16(along, vaddq_s16(vaddq_s16(across, across), more)), h, e);
		e = vbslq_s16(vcgtq_s16(across, vaddq_s16(vaddq_s16(along, along), more)), v, e);
		/* not beyond the greens around it by more than a little: no ringing */
		int16x8_t low = vminq_s16(vminq_s16(l, rr), vminq_s16(u, d)), high = vmaxq_s16(vmaxq_s16(l, rr), vmaxq_s16(u, d));
		int16x8_t slack = vaddq_s16(vshrq_n_s16(vsubq_s16(high, low), 1), vdupq_n_s16(4));
		e = vminq_s16(vmaxq_s16(e, vsubq_s16(low, slack)), vaddq_s16(high, slack));
		vst1q_s16(off + i, vsubq_s16(here, e));
		int16x8x2_t pair = { { coloured ? vld1q_s16(g + i) : e, coloured ? e : vld1q_s16(g + i) } };
		vst2q_s16(green + 2 * i, pair);
	}
	off[-1] = off[0];
	off[half] = off[half - 1];
	green[-1] = green[0];
	green[-2] = green[1];
	green[width] = green[width - 1];
	green[width + 1] = green[width - 2];
}

/* Four neighbours' shares for a place `part` (0..1) after the second: a cubic through them (Catmull-Rom), which keeps detail that a straight line
 * between two loses. For a picture about as large as the raw one. */
static inline void
cubic(float part, float *w)
{
	float t = part, t2 = t * t, t3 = t2 * t;

	w[0] = -0.5f * t3 + t2 - 0.5f * t;
	w[1] = 1.5f * t3 - 2.5f * t2 + 1;
	w[2] = -1.5f * t3 + 2 * t2 + 0.5f * t;
	w[3] = 0.5f * t3 - 0.5f * t2;
}

static const float SIDE = 0.08f;	/* s9raw_convert_rows, wide */
/* The same four, for a picture about half as large as the raw one: all of them count, the nearer the more (a tent 0.65 `step` wide each way: wider is softer, not cleaner), so that no
 * light is thrown away. Between only two, every other sample did nothing: a coarser grain, and stairs along edges. */
static inline void
tent(float part, float step, float *w)
{
	float all = 0;

	for (int k = 0; k < 4; k++) {
		w[k] = fmaxf(1 - fabsf((float)(k - 1) - part) / (0.65f * step), 0);
		all += w[k];
	}
	for (int k = 0; k < 4; k++) {
		w[k] /= all;
	}
}

/* Green at the raw picture's full detail, and red and blue as what they differ from it, which changes slowly: read at the picture pixel's own place.
 * (Until cam45 each colour was read between its own samples alone, two raw pixels apart: half the detail.) */
void
s9raw_convert_rows(const uint8_t *raw, uint32_t raw_width, uint32_t raw_height, uint32_t line, const struct s9raw_tone *tone, uint8_t *luma,
    uint32_t luma_line, uint8_t *chroma, uint32_t chroma_line, uint32_t width, uint32_t height, uint32_t from, uint32_t to, int turned)
{
	/* the whole width of the sensor, whatever it has; zoomed, the middle of it */
	const float zoom = tone->zoom > 1 ? tone->zoom : 1, step = (float)raw_width / (float)width / zoom,
	    left = (zoom > 1 ? ((float)raw_width - (float)width * step) / 2 : 0) + step / 2 - 0.5f,
	    top = ((float)raw_height - (float)height * step) / 2 + step / 2 - 0.5f;
	const int k64 = (int)(4095.0f / FULL * 64 * tone->digital), fine = step < 1.4f, wide = step > 1.8f;
	/* a mild colour matrix, rows adding up to 1, so grey stays grey: the sensor's filters overlap. Less of it in the dark, where it adds noise */
	const int c = (int)(tone->colour * 256);
	/* the front one's is stronger: its filters overlap more (about what Samsung's tuning has for lamps) */
	static const int matrix[2][6] = { { -110, -24, -46, -56, -118, -10 }, { -190, -90, -24, -66, -246, 4 } };
	const int *m6 = matrix[tone->front != 0];
	const int rg = m6[0] * c / 256, rb = m6[1] * c / 256, gr = m6[2] * c / 256, gb = m6[3] * c / 256, bg = m6[4] * c / 256, br = m6[5] * c / 256;
	/* The lenses give their corners little light: a curve over the distance from the middle (squared, 1 at the full sensor's corner), fitted to the
	 * tables in Samsung's tuning. The front one's mode is the middle 2640x1980 of 3280x2464. The rear one's table isn't the same all round (up to an
	 * eighth off this curve), so it gets 85 % of it: a corner a little dark looks right, one too bright doesn't. The telephoto's is small and round to 2 %.
	 * experiments/camera/shading.py shows them. */
	static const float curves[3][3] = { { 0.85f * 1.79f, 0.85f * -0.49f, 0.85f * 0.97f }, { 1.45f, 3.33f, -3.54f }, { 0.54f, -0.10f, 0.10f } };
	const float *f3 = curves[tone->tele != 0 ? 2 : tone->front != 0];
	const float shade = tone->shade, corner = tone->front != 0 ? 1640.0f * 1640 + 1232.0f * 1232 : 1008.0f * 1008 + 756.0f * 756;
	int bright[MAX_OUT];
	const int rr = 256 - rg - rb, gg = 256 - gr - gb, bb = 256 - bg - br;
	const uint32_t half = raw_width / 2;
	const float noisy = tone->digital * (2 - tone->colour), same = between(10 * noisy, 0, 200), detail = between(1.5f * tone->colour - 0.5f, 0.25f, 1);
	uint16_t even[MAX_OUT], odd[MAX_OUT], all[MAX_OUT];
	int16_t even_part[2 * MAX_OUT], odd_part[2 * MAX_OUT], all_part[2 * MAX_OUT];	/* pairs: what the sample before and the one after count, in sixteenths */
	float taps[4][MAX_OUT];
	struct split split[8];		/* raw row q is in q % 8, and so is what came of it */
	struct full full[8];
	int have_split[8], have_full[8];
	int16_t blend[MAX_WIDTH + 2 * PAD];
	int16_t mixed[3][MAX_WIDTH + 2 * PAD];	/* green, red's and blue's difference at this picture row */
	int32_t r[MAX_OUT], g[MAX_OUT], b[MAX_OUT];
	uint8_t R[2][MAX_OUT], G[2][MAX_OUT], B[2][MAX_OUT];	/* the picture's last even and odd row */

	if (width > MAX_OUT || width % 4 != 0 || raw_width > MAX_WIDTH || raw_width < width || (float)height * step > (float)raw_height + 0.5f || from % 2 != 0) {
		return;
	}
	make_curve();
	for (int i = 0; i < 8; i++) {
		have_split[i] = have_full[i] = -1;
	}
	for (uint32_t x = 0; x < width; x++) {
		float at = left + (float)(turned ? width - 1 - x : x) * step, w[4];
		int part;
		even[x] = (uint16_t)place(at, 0, half, &part);
		even_part[2 * x] = (int16_t)(16 - part);
		even_part[2 * x + 1] = (int16_t)part;
		odd[x] = (uint16_t)place(at, 1, half, &part);
		odd_part[2 * x] = (int16_t)(16 - part);
		odd_part[2 * x + 1] = (int16_t)part;
		at = between(at, 0, (float)raw_width - 1.001f);
		all[x] = (uint16_t)at;
		part = (int)((at - (float)all[x]) * 16 + 0.5f);
		all_part[2 * x] = (int16_t)(16 - part);
		all_part[2 * x + 1] = (int16_t)part;
		cubic(at - (float)all[x], w);
		for (int k = 0; k < 4; k++) {
			taps[k][x] = w[k];
		}
	}
	for (uint32_t x = 0; x < width; x++) {
		bright[x] = k64;
	}
	for (uint32_t y = from; y < to && y < height; y++) {
		float at = between(top + (float)(turned ? height - 1 - y : y) * step, 0, (float)raw_height - 1.001f), w[4];
		const struct full *rows[4];	/* from the raw row before the one above this place */
		int first = (int)at;
		for (int n = 0; n < 4; n++) {
			int q = first - 1 + n;
			q = q < 0 ? q + 2 : q >= (int)raw_height ? q - 2 : q;	/* two: a row of the same colours */
			rows[n] = &full[q % 8];
			if (have_full[q % 8] == q) {
				continue;
			}
			const struct split *near[5];
			for (int k = 0; k < 5; k++) {
				int t = q - 2 + k;
				t = t < 0 ? t + 2 : t >= (int)raw_height ? t - 2 : t;
				near[k] = &split[t % 8];
				if (have_split[t % 8] != t) {
					split_row(raw + (size_t)t * line, &split[t % 8], raw_width, t % 2 ? tone->blue : tone->red, t % 2 ? 0 : 1);
					have_split[t % 8] = t;
				}
			}
			fill_green(near, &full[q % 8], raw_width, q % 2 ? 0 : 1, detail, same);
			have_full[q % 8] = q;
		}
		if (wide) {	/* no share is below 0, so sixteen bits hold it */
			tent(at - (float)first, step, w);
			const int16_t w0 = (int16_t)(w[0] * 16 + 0.5f), w2 = (int16_t)(w[2] * 16 + 0.5f), w3 = (int16_t)(w[3] * 16 + 0.5f), w1 = (int16_t)(16 - w0 - w2 - w3);
			const int16_t *a = rows[0]->green, *b1 = rows[1]->green, *b2 = rows[2]->green, *z = rows[3]->green;
			for (uint32_t i = 0; i < raw_width + 2 * PAD; i += 8) {
				int16x8_t v = vmlaq_n_s16(vmulq_n_s16(vld1q_s16(b1 + i), w1), vld1q_s16(b2 + i), w2);
				v = w0 != 0 ? vmlaq_n_s16(v, vld1q_s16(a + i), w0) : v;
				vst1q_s16(blend + i, w3 != 0 ? vmlaq_n_s16(v, vld1q_s16(z + i), w3) : v);
			}
			/* and across, for the whole row at once: SIDE of each neighbour; the read between two samples below does the rest */
			for (uint32_t i = 8; i < raw_width + PAD; i += 8) {
				int16x8_t v = vld1q_s16(blend + i), n = vhaddq_s16(vld1q_s16(blend + i - 1), vld1q_s16(blend + i + 1));
				vst1q_s16(mixed[0] + i, vaddq_s16(v, vqrdmulhq_n_s16(vsubq_s16(n, v), (int16_t)(2 * SIDE * 32768))));
			}
		} else if (fine) {
			cubic(at - (float)first, w);
			const int w0 = (int)(w[0] * 16), w2 = (int)(w[2] * 16), w3 = (int)(w[3] * 16), w1 = 16 - w0 - w2 - w3;
			for (uint32_t i = 0; i < raw_width + 2 * PAD; i++) {
				int v = rows[0]->green[i] * w0 + rows[1]->green[i] * w1 + rows[2]->green[i] * w2 + rows[3]->green[i] * w3;
				mixed[0][i] = (int16_t)(v > INT16_MAX ? INT16_MAX : v);
			}
		} else {
			int part = (int)((at - (float)first) * 16 + 0.5f);
			const int16_t *restrict a = rows[1]->green, *restrict n = rows[2]->green;
			for (uint32_t i = 0; i < raw_width + 2 * PAD; i++) {
				mixed[0][i] = (int16_t)(a[i] * (16 - part) + n[i] * part);
			}
		}
		for (int kind = 0; kind < 2; kind++) {	/* red's rows are even, blue's odd: of the four, the two around this place */
			int n = (first + 1) % 2 == kind ? 0 : 1;
			float before = (float)(first - 1 + n);
			int part = (int)((at - before) * 8 + 0.5f);
			const int16_t *restrict a = rows[n]->off + PAD, *restrict z = rows[n + 2]->off + PAD;
			int16_t *restrict m = mixed[1 + kind];
			for (uint32_t i = 0; i < half; i++) {
				m[i] = (int16_t)(a[i] * (16 - part) + z[i] * part);
			}
		}
		uint8_t *l = luma + (size_t)y * luma_line, *uv = chroma + (size_t)(y / 2) * chroma_line;
		uint8_t *Ro = R[y % 2], *Go = G[y % 2], *Bo = B[y % 2];
		/* loops apart, so that the compiler can do the arithmetic of most of them several pixels at a time */
		for (uint32_t x = 0; x < width; x += 4) {
			vst1q_s32(r + x, four(mixed[1], odd + x, odd_part + 2 * x));
			vst1q_s32(b + x, four(mixed[2], even + x, even_part + 2 * x));
		}
		if (fine) {
			for (uint32_t x = 0; x < width; x++) {
				const int16_t *m = mixed[0] + PAD + all[x];
				g[x] = (int)((m[-1] * taps[0][x] + m[0] * taps[1][x] + m[1] * taps[2][x] + m[2] * taps[3][x]) * 16);
			}
		} else {
			for (uint32_t x = 0; x < width; x += 4) {
				vst1q_s32(g + x, four(mixed[0] + PAD, all + x, all_part + 2 * x));
			}
		}
		const float across = ((float)(y | 7) - ((float)height - 1) / 2) * step;	/* the same for eight rows: it changes slowly */
		for (uint32_t x = 0; x < width && shade > 0 && (y == from || y % 8 == 0); x++) {
			float along = ((float)x - ((float)width - 1) / 2) * step, d = (along * along + across * across) / corner;
			bright[x] = (int)((float)k64 * (1 + shade * d * (f3[0] + d * (f3[1] + d * f3[2]))));
		}
		for (uint32_t x = 0; x < width; x++) {
			const int k = bright[x];
			int vg = (g[x] >> 2) * k >> 12, vr = ((r[x] + g[x]) >> 2) * k >> 12, vb = ((b[x] + g[x]) >> 2) * k >> 12;
			vr = vr > 4095 ? 4095 : vr;
			vg = vg > 4095 ? 4095 : vg;
			vb = vb > 4095 ? 4095 : vb;
			r[x] = limit((vr * rr + vg * rg + vb * rb) >> 8, 4095);
			g[x] = limit((vr * gr + vg * gg + vb * gb) >> 8, 4095);
			b[x] = limit((vr * br + vg * bg + vb * bb) >> 8, 4095);
			}
		/* front: what comes near the top loses its colour on the way there, or bright skin turns yellow: green ends first */
		for (uint32_t x = 0; x < width && tone->front != 0; x++) {
			int m = r[x] > g[x] ? r[x] : g[x];
			m = m > b[x] ? m : b[x];
			int w = m > 3300 ? (m - 3300) * 82 >> 8 : 0;	/* 256 / 795 in 256ths */
			r[x] += (m - r[x]) * w >> 8;
			g[x] += (m - g[x]) * w >> 8;
			b[x] += (m - b[x]) * w >> 8;
		}
		for (uint32_t x = 0; x < width; x++) {
			Ro[x] = curve[r[x]];
			Go[x] = curve[g[x]];
			Bo[x] = curve[b[x]];
		}
		for (uint32_t x = 0; x < width; x++) {
			l[x] = (uint8_t)(16 + ((47 * Ro[x] + 157 * Go[x] + 16 * Bo[x] + 128) >> 8));
		}
		for (uint32_t x = 0; y % 2 == 1 && x + 1 < width; x += 2) {
			int cr = R[0][x] + R[0][x + 1] + R[1][x] + R[1][x + 1], cg = G[0][x] + G[0][x + 1] + G[1][x] + G[1][x + 1],
			    cb = B[0][x] + B[0][x + 1] + B[1][x] + B[1][x + 1];
			uv[x] = (uint8_t)(128 + ((-26 * cr - 86 * cg + 112 * cb + 512) >> 10));
			uv[x + 1] = (uint8_t)(128 + ((112 * cr - 102 * cg - 10 * cb + 512) >> 10));
		}
	}
}

/* How far the whole picture moved: the sums of its columns and rows, their slopes against those of the picture before. Slopes, as a change of
 * brightness must not count. */
static int
moved_by(const int32_t *now, const int32_t *past, uint32_t count)
{
	int64_t least = INT64_MAX, still = 0;
	int by = 0;

	for (int k = 0; k <= 2 * S9RAW_REACH; k++) {
		int d = k % 2 != 0 ? -(k + 1) / 2 : k / 2;	/* 0, -1, 1, -2, 2 ... */
		int64_t sum = 0;
		for (uint32_t i = S9RAW_REACH; i + S9RAW_REACH + 4 < count; i++) {
			int64_t e = (int64_t)(now[i + 4] - now[i]) - (past[(int)i + d + 4] - past[(int)i + d]);
			sum += e < 0 ? -e : e;
		}
		if (d == 0) {
			still = sum;
		}
		if (sum < least) {
			least = sum;
			by = d;
		}
	}
	return least * 10 < still * 9 ? by : 0;		/* a clear gain, or it is noise */
}

void
s9raw_moved(struct s9raw_sums *past, const uint8_t *luma, uint32_t line, uint32_t width, uint32_t height, int *dx, int *dy)
{
	struct s9raw_sums now;

	memset(&now, 0, sizeof now);
	*dx = *dy = 0;
	if (width > MAX_OUT || height > MAX_OUT) {
		return;
	}
	for (uint32_t y = 0; y < height; y++) {
		const uint8_t *restrict p = luma + (size_t)y * line;
		uint32_t row = 0;
		for (uint32_t x = 0; x < width; x++) {
			row += p[x];
		}
		now.rows[y] = (int32_t)row;
		for (uint32_t x = 0; y % 2 == 0 && x < width; x++) {
			now.columns[x] += p[x];
		}
	}
	if (past->any) {
		*dx = moved_by(now.columns, past->columns, width);
		*dy = moved_by(now.rows, past->rows, height);
	}
	now.any = 1;
	*past = now;
}

/* One 8x8 block against the past: where nothing moved, what was there before counts most, and the noise averages out */
static inline void
steady_block(uint8_t *restrict now, uint32_t line, const uint16_t *restrict past, uint16_t *restrict next, uint32_t width, float noise, uint32_t *off)
{
	int most = 0, away = 0;

	for (int q = 0; q < 4; q++) {	/* a quarter's average shows a movement that single pixels hide in the noise */
		const uint8_t *n = now + (size_t)(q / 2 * 4) * line + q % 2 * 4;
		const uint16_t *p = past + (size_t)(q / 2 * 4) * width + q % 2 * 4;
		int sum = 0;
		for (int y = 0; y < 4; y++) {
			for (int x = 0; x < 4; x++) {
				int d = n[(size_t)y * line + x] * 16 - p[(size_t)y * width + x];
				sum += d;
				away += d < 0 ? -d : d;
			}
		}
		sum = sum < 0 ? -sum : sum;
		most = sum > most ? sum : most;
	}
	*off = (uint32_t)away / 64;	/* in sixteenths */
	float calm = (0.8f * noise + 0.5f) * 256, least = 0.6f - 0.12f * noise;
	least = least < 0.12f ? 0.12f : least;
	float moved = ((float)most - calm) / (1.5f * calm);
	moved = moved < 0 ? 0 : moved > 1 ? 1 : moved;
	int k = (int)((least + (1 - least) * moved) * 256 + 0.5f);
	for (int y = 0; y < 8; y++) {
		for (int x = 0; x < 8; x++) {
			int p = past[(size_t)y * width + x], v = p + (((now[(size_t)y * line + x] * 16 - p) * k + 128) >> 8);
			next[(size_t)y * width + x] = (uint16_t)v;
			now[(size_t)y * line + x] = (uint8_t)((v + 8) >> 4);
		}
	}
}

void
s9raw_steady(const uint16_t *past, uint16_t *next, int dx, int dy, float noise, uint32_t *offs, uint8_t *plane, uint32_t line, uint32_t width,
    uint32_t height, uint32_t from, uint32_t to)
{
	for (uint32_t y = from; y + 8 <= to; y += 8) {
		for (uint32_t x = 0; x + 8 <= width; x += 8) {
			int px = (int)x + dx, py = (int)y + dy;
			uint8_t *now = plane + (size_t)y * line + x;
			uint16_t *kept = next + (size_t)y * width + x;
			uint32_t off;
			if (past == NULL || px < 0 || py < 0 || px + 8 > (int)width || py + 8 > (int)height) {	/* not in the picture before */
				for (uint32_t i = 0; i < 64; i++) {
					kept[i / 8 * width + i % 8] = (uint16_t)(now[(size_t)(i / 8) * line + i % 8] << 4);
				}
				continue;
			}
			steady_block(now, line, past + (size_t)py * width + px, kept, width, noise, &off);
			offs[off < S9RAW_OFFS ? off : S9RAW_OFFS - 1]++;
		}
	}
}

/* Two neighbours: what each adds. Its difference counts in full up to half of `most`, then less and less, and not at all from `most` on. */
static inline int8x16_t
towards(uint8x16_t here, uint8x16_t n, uint8x16_t k, uint8x16_t most)
{
	uint8x16_t an = vabdq_u8(n, here), ak = vabdq_u8(k, here);
	int8x16_t vn = vreinterpretq_s8_u8(vminq_u8(an, vqsubq_u8(most, an))), vk = vreinterpretq_s8_u8(vminq_u8(ak, vqsubq_u8(most, ak)));

	return vaddq_s8(vbslq_s8(vcgeq_u8(n, here), vn, vnegq_s8(vn)), vbslq_s8(vcgeq_u8(k, here), vk, vnegq_s8(vk)));	/* at most 2 * 60 */
}

void
s9raw_smooth(const uint8_t *in, uint8_t *out, uint32_t line, uint32_t width, uint32_t height, uint32_t pair, uint32_t apart, float threshold,
    uint32_t from, uint32_t to)
{
	const uint8_t most = (uint8_t)(2 * between(threshold, 0, 60) + 0.5f);
	const uint32_t off = apart * pair;
	const uint8x16_t reach = vdupq_n_u8(most);

	for (uint32_t y = from; y < to && y < height; y++) {
		const uint8_t *v = in + (size_t)y * line, *u = y >= apart ? v - (size_t)apart * line : v, *d = y + apart < height ? v + (size_t)apart * line : v;
		uint8_t *o = out + (size_t)y * line;
		if (most < 2 || width < 2 * off + 16) {
			memcpy(o, v, width);
			continue;
		}
		memcpy(o, v, off);
		memcpy(o + width - off, v + width - off, off);
		for (uint32_t x = off; ; x = x + 16 < width - off - 16 ? x + 16 : width - off - 16) {	/* the last sixteen may overlap the ones before */
			uint8x16_t here = vld1q_u8(v + x);
			int8x16_t a = towards(here, vld1q_u8(v + x - off), vld1q_u8(v + x + off), reach), b = towards(here, vld1q_u8(u + x), vld1q_u8(d + x), reach),
			    e = towards(here, vld1q_u8(u + x - off), vld1q_u8(d + x + off), reach), f = towards(here, vld1q_u8(u + x + off), vld1q_u8(d + x - off), reach);
			int16x8_t low = vaddl_s8(vget_low_s8(a), vget_low_s8(b)), high = vaddl_high_s8(a, b);
			low = vaddw_s8(vaddw_s8(vaddq_s16(low, low), vget_low_s8(e)), vget_low_s8(f));
			high = vaddw_high_s8(vaddw_high_s8(vaddq_s16(high, high), e), f);
			vst1q_u8(o + x, vreinterpretq_u8_s8(vaddq_s8(vreinterpretq_s8_u8(here), vrshrn_high_n_s16(vrshrn_n_s16(low, 4), high, 4))));
			if (x == width - off - 16) {
				break;
			}
		}
	}
}

void
s9raw_sharpen(const uint8_t *in, uint32_t in_line, uint8_t *out, uint32_t out_line, uint32_t width, uint32_t height, float noise, uint32_t from, uint32_t to)
{
	/* what differs from its neighbours by no more than the noise left in it stays as it is */
	const int16_t floor = (int16_t)(4 + 4 * between(noise, 0, 12)), most = 28;

	for (uint32_t y = from; y < to && y < height; y++) {
		const uint8_t *restrict v = in + (size_t)y * in_line, *restrict u = y > 0 ? v - in_line : v, *restrict d = y + 1 < height ? v + in_line : v;
		uint8_t *restrict o = out + (size_t)y * out_line;
		o[0] = v[0];
		o[width - 1] = v[width - 1];
		for (uint32_t x = 1; x < width - 1; x++) {
			int16_t e = (int16_t)(4 * v[x] - v[x - 1] - v[x + 1] - u[x] - d[x]);
			int16_t a = (int16_t)((e < 0 ? -e : e) - floor);
			a = (int16_t)(a < 0 ? 0 : a >> 3);
			a = a > most ? most : a;
			int16_t w = (int16_t)(v[x] + (e < 0 ? -a : a));
			o[x] = (uint8_t)(w < 16 ? 16 : w > 235 ? 235 : w);
		}
	}
}

float
s9raw_noise(const uint32_t *offs)
{
	uint32_t all = 0, seen = 0, i = 0;

	for (uint32_t k = 0; k < S9RAW_OFFS; k++) {
		all += offs[k];
	}
	/* the calmer blocks: a third of the picture may move without being taken for noise */
	while (i < S9RAW_OFFS - 1 && (seen += offs[i]) * 5 < all * 2) {
		i++;
	}
	return (float)i / 16 * 1.25f;
}

void
s9raw_measure(const uint8_t *raw, uint32_t raw_width, uint32_t raw_height, uint32_t line, struct s9raw_look *look)
{
	double r = 0, g = 0, b = 0, level = 0, weight = 0, middle = 0, inside = 0;
	uint32_t good = 0, blown = 0, all = 0;
	uint32_t cols = raw_width / 2, rows = raw_height / 2;

	for (uint32_t y = 8; y + 4 <= rows; y += 16) {
		for (uint32_t x = 8; x + 4 <= cols; x += 16) {
			int sr = 0, sg = 0, sb = 0, w = x > cols / 4 && x < cols * 3 / 4 && y > rows / 4 && y < rows * 3 / 4 ? 2 : 1;
			/* sixteen cells together, below black as it is: in the dark a single one is all noise */
			for (uint32_t k = 0; k < 16; k++) {
				const uint8_t *a = raw + (size_t)(y + k / 4) * 2 * line;
				int cr, cg, cb;
				cell(a, a + line, x + k % 4, &cr, &cg, &cb);
				sr += cr - BLACK;
				sg += cg - BLACK;
				sb += cb - BLACK;
			}
			float fr = (float)sr / 16, fg = (float)sg / 16, fb = (float)sb / 16;
			level += w * (0.25 * fr + 0.6 * fg + 0.15 * fb);
			middle += (w - 1) * (0.25 * fr + 0.6 * fg + 0.15 * fb);
			inside += w - 1;
			weight += w;
			all++;
			if (fr >= FULL - 20 || fg >= FULL - 20 || fb >= FULL - 20) {
				blown++;
			} else {
				r += fr;
				g += fg;
				b += fb;
				good++;
			}
		}
	}
	memset(look, 0, sizeof *look);
	if (good != 0) {
		look->r = (float)(r / good);
		look->g = (float)(g / good);
		look->b = (float)(b / good);
	}
	look->level = weight > 0 ? (float)(level / weight) : 0;
	look->level = look->level < 0 ? 0 : look->level;
	look->middle = inside > 0 && middle > 0 ? (float)(middle / inside) : 0;
	look->blown = all != 0 ? (float)blown / (float)all : 0;
}

float
s9raw_louder(float zoom)
{
	return between(zoom, 1, 2);
}

uint32_t
s9raw_rounds(float zoom)
{
	return zoom >= 2.95f ? 4 : zoom > 1.2f ? 3 : 0;
}

uint32_t
s9raw_lens(uint32_t lens, float zoom, float light)
{
	if (lens == 2) {	/* back a little later than there, or a hand on the edge would change them all the time */
		return zoom < 1.98f || light > 245 ? 1 : 2;
	}
	return zoom >= 1.995f && light < 42 ? 2 : 1;
}

int
s9raw_adjust(struct s9raw_auto *a, const struct s9raw_look *look, uint32_t exposure, uint32_t gain, uint32_t max_exposure, uint32_t slowest)
{
	/* a lamp above the head mustn't leave the face dark: the front one goes mostly by the middle */
	const float level = a->front ? 0.3f * look->level + 0.7f * look->middle : look->level;

	/* white balance: the picture's average is taken as grey, within what daylight and lamps give, and approached slowly */
	if (!a->fixed && look->r > 2 && look->b > 2 && look->g > 4) {
		float red = between(look->g / look->r, 1.0f, 3.2f), blue = between(look->g / look->b, 1.0f, 3.2f);
		float step = a->frames < 8 ? 0.5f : 0.05f;
		if (a->front) {
			/* A face makes the average warm in any light: to call that grey takes the colour out of the skin. So only the kinds of light there are
			 * (red's gain times blue's is about 3.3 for daylight and for lamps), and lamps stay a little warm. */
			float warm = log2f(blue / red), tint = between(red * blue, 3.0f, 3.65f);
			warm = -0.2f + 0.75f * (between(warm, -0.6f, 1.6f) + 0.2f);
			red = sqrtf(tint / exp2f(warm));
			blue = tint / red;
		}
		if (a->red == 0) {
			a->red = red;
			a->blue = blue;
		}
		a->red += (red - a->red) * step;
		a->blue += (blue - a->blue) * step;
	} else if (a->red == 0) {
		a->red = a->blue = a->fixed ? 1 : 1.8f;	/* too dark to tell: about daylight */
	}
	a->frames++;

	/* the sensor can give no more: brighten what there is, up to eight times */
	float full = exposure >= slowest && gain >= MAX_GAIN ? between(0.15f * FULL / between(level, 1, FULL), 1, 8) : 1;
	a->digital = a->digital == 0 ? full : a->digital + (full - a->digital) * 0.2f;

	/* exposure: the average at 16 % of full scale; new values show two frames later, so change on every third frame only */
	float want = 0.16f * FULL / between(level, 1, FULL);
	if (look->blown > (a->front ? 0.2f : 0.10f)) {
		want = fminf(want, 0.8f);
	}
	if (a->frames % 3 != 1 || (want > 0.9f && want < 1.12f)) {
		return 0;
	}
	float now = (float)exposure * 1024 / (1024 - (float)gain);
	float total = between(now * between(want, 0.25f, 4), MIN_EXPOSURE, (float)slowest * 1024 / (1024 - MAX_GAIN));
	/* A hand shakes, and nothing steadies the lens: the shutter first, up to half a frame (1/60 s); then the gain up to four times; the shutter up to
	 * a full frame; the rest of the gain; and only then fewer, longer pictures. Averaging takes care of the noise, nothing of a smear. */
	float full_frame = (float)max_exposure, t = total / full_frame;
	float open = full_frame * (t < 0.5f ? t : t < 2 ? 0.5f : t < 4 ? t / 4 : t < 16 ? 1 : t / 16);
	open = between(open, MIN_EXPOSURE, (float)slowest);
	uint32_t lines = (uint32_t)open;
	uint32_t code = (uint32_t)between(1024 - 1024 * (float)lines / total + 0.5f, 0, MAX_GAIN);
	if (lines == exposure && code == gain) {
		return 0;
	}
	a->exposure = lines;
	a->gain = code;
	return 1;
}

/* Green, two cells wide (the noise halves), differences to the place four cells to the right and below; over the square of the brightness */
float
s9raw_sharpness(const uint8_t *raw, uint32_t raw_width, uint32_t raw_height, uint32_t line)
{
	enum { APART = 2, MOST = MAX_WIDTH / 6 + 1 };
	uint32_t cols = raw_width / 6 & ~1u, rows = raw_height / 6, left = (raw_width / 2 - cols) / 2 & ~1u, top = (raw_height / 2 - rows) / 2;
	double sum = 0, light = 0;
	uint32_t n = 0;

	if (raw_width > MAX_WIDTH || cols < 16 || rows < 16) {
		return 0;
	}
	for (uint32_t y = 0; y + APART < rows; y += 4) {
		int g[2][MOST];
		for (uint32_t k = 0; k < 2; k++) {
			const uint8_t *a = raw + (size_t)(top + y + k * APART) * 2 * line;
			int before = 0;
			for (uint32_t x = 0; x < cols; x++) {
				int rr, gg, bb;
				cell(a, a + line, left + x, &rr, &gg, &bb);
				gg -= BLACK;
				g[k][x] = gg + before;
				before = gg;
			}
		}
		for (uint32_t x = 1; x + APART < cols; x++) {
			int across = g[0][x + APART] - g[0][x], down = g[1][x] - g[0][x];
			sum += across * across + down * down;
			light += g[0][x];
			n++;
		}
	}
	light = light / n + 4;
	return (float)(sum / n / (light * light));
}

enum { COARSE = 24, FINE = 8 };
static const struct { uint32_t far, near, rest; } RANGE[] = { { 100, 420, 172 }, { 220, 436, 269 }, { 64, 472, 256 } };	/* the telephoto's: nearly all it can */
enum { WAIT, SWEEP, CLOSE, SETTLE, HOLD };

int
s9raw_focusing(const struct s9raw_focus *f)
{
	return f->state == SWEEP || f->state == CLOSE;
}

int
s9raw_settled(const struct s9raw_focus *f)
{
	return f->state == HOLD;
}

static int
go(struct s9raw_focus *f, uint32_t state, uint32_t position)
{
	f->state = state;
	f->position = position;
	f->arrived = 0;
	f->count = 0;
	return 1;
}

/* Where a parabola through the best place and its two neighbours is highest */
static uint32_t
summit(const struct s9raw_focus *f)
{
	float bend = f->before + f->after - 2 * f->best, off = 0;

	if (f->before != 0 && f->after != 0 && bend < 0) {
		off = between((f->before - f->after) / (2 * bend), -0.5f, 0.5f) * (float)f->step;
	}
	return (uint32_t)((float)f->best_at + off + 0.5f);
}

int
s9raw_refocus(struct s9raw_focus *f, uint64_t frame, uint32_t at, float sharpness, float level)
{
	if (at == 0) {
		f->state = WAIT;
		f->count = 0;
		return 0;
	}
	const uint32_t far = RANGE[f->lens].far, nearest = RANGE[f->lens].near;

	if (f->state == WAIT) {		/* until the picture is steady, or a second and a half */
		float change = f->last > 0 ? fabsf(sharpness / f->last - 1) : 1;
		f->still = change < 0.15f ? f->still + 1 : 0;
		f->last = sharpness;
		if (++f->count < 45 && f->still < 5) {
			return 0;
		}
		f->best = 0;
		f->before = f->after = f->previous = 0;
		f->best_at = f->previous_at = 0;
		f->lowest = INFINITY;
		f->step = COARSE;
		f->end = nearest;
		/* a second search looks around the last place first */
		f->near = f->found != 0 && f->found >= far + 2 * COARSE && f->found + 2 * COARSE <= nearest;
		if (f->near) {
			f->end = f->found + 2 * COARSE;
			return go(f, SWEEP, f->found - 2 * COARSE);
		}
		return go(f, SWEEP, far);
	}
	if (at != f->position) {	/* the driver hasn't moved it yet */
		return 0;
	}
	/* a frame's first rows were exposed up to a frame before its end, and the lens needs a moment: the second one after the move counts */
	if (f->arrived == 0) {
		f->arrived = (uint32_t)frame;
	}
	if ((uint32_t)frame - f->arrived < 2) {
		return 0;
	}
	if (s9raw_focusing(f)) {
		if (f->after == 0 && f->best_at != 0 && at == f->best_at + f->step) {
			f->after = sharpness;
		}
		if (sharpness > f->best) {
			f->before = f->best != 0 && at == f->previous_at + f->step ? f->previous : 0;
			f->after = 0;
			f->best = sharpness;
			f->best_at = at;
		}
		f->previous = sharpness;
		f->previous_at = at;
		f->lowest = fminf(f->lowest, sharpness);
		/* well past a clear peak there is nothing more to find */
		int past = f->state == SWEEP && at >= f->best_at + 4 * COARSE && f->best > 2 * f->lowest &&
		    sharpness < f->lowest + (f->best - f->lowest) / 3;
		if (at + f->step <= f->end && !past) {
			return go(f, f->state, at + f->step);
		}
		if (f->near && f->state == SWEEP && (f->best < 1.5f * f->lowest || f->before == 0 || f->after == 0)) {
			f->near = 0;	/* the peak isn't here: all the way */
			f->best = f->before = f->after = 0;
			f->best_at = 0;
			f->lowest = INFINITY;
			f->end = nearest;
			return go(f, SWEEP, far);
		}
		if (f->best < 1.2f * f->lowest) {	/* nothing to focus on: Lineage's place in the dark */
			return go(f, SETTLE, RANGE[f->lens].rest);
		}
		if (f->state == SWEEP) {
			uint32_t top = summit(f);
			f->step = FINE;
			f->end = top + FINE;
			f->best = f->before = f->after = 0;
			f->best_at = 0;
			return go(f, CLOSE, top - FINE);
		}
		f->found = summit(f);
		return go(f, SETTLE, f->found);
	}
	if (f->state == SETTLE) {	/* what the picture is like now, over eight frames */
		f->reference = f->count == 0 ? sharpness : f->reference + (sharpness - f->reference) / (float)(f->count + 1);
		f->level = level;
		if (++f->count >= 8) {
			f->state = HOLD;
			f->off = f->count = 0;
		}
		return 0;
	}
	/* HOLD: search again when the picture has been another one for half a second, but not all the time */
	float s = sharpness / fmaxf(f->reference, 1e-9f), l = (level + 2) / (f->level + 2);
	f->off = s < 0.6f || s > 1.7f || l < 0.5f || l > 2 ? f->off + 1 : 0;
	if (++f->count > 60 && f->off > 15) {
		f->state = WAIT;
		f->count = f->still = 0;
	}
	return 0;
}
