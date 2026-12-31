/* A check of package/s9tools/s9raw.c on the Mac with made-up pictures: colours, the sensor's bars, the exposure loop, the time a frame takes.
 *   cc -O3 -I UniXNU-star2qlte/package/s9tools experiments/camera/s9raw-test.c UniXNU-star2qlte/package/s9tools/s9raw.c -o /tmp/t && /tmp/t */
#include "s9raw.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { VW = 1280, VH = 720 };
static int W = 2640, H = 1980, LINE = 3312;	/* the front's; then the rear's */
static uint8_t raw[3312 * 1980], luma[VW * VH], chroma[VW * VH / 2];
static int bad;

static void put(int x, int y, int v)
{
	uint8_t *p = raw + y * LINE + x / 4 * 5;
	v = v < 0 ? 0 : v > 1023 ? 1023 : v;
	p[x % 4] = (uint8_t)(v >> 2);
	p[4] = (uint8_t)((p[4] & ~(3 << 2 * (x % 4))) | (v & 3) << 2 * (x % 4));
}
static void convert(float red, float blue)
{
	struct s9raw_tone tone = { red, blue, 1, 1 };
	s9raw_convert_rows(raw, (uint32_t)W, (uint32_t)H, (uint32_t)LINE, &tone, luma, VW, chroma, VW, VW, VH, 0, VH, 0);
}
static void fill(int x0, int x1, float r, float g, float b)	/* linear light, 0..1 */
{
	for (int y = 0; y < H; y++)
		for (int x = x0; x < x1; x++)
			put(x, y, 64 + (int)(959 * (y % 2 ? (x % 2 ? g : b) : (x % 2 ? r : g))));
}
static void rgb(int x, int y, int *out)
{
	float Y = 1.164f * (luma[y * VW + x] - 16), u = chroma[y / 2 * VW + (x & ~1)] - 128, v = chroma[y / 2 * VW + (x | 1)] - 128;
	float c[3] = { Y + 1.793f * v, Y - 0.213f * u - 0.533f * v, Y + 2.112f * u };
	for (int i = 0; i < 3; i++) out[i] = (int)fminf(255, fmaxf(0, c[i] + 0.5f));
}
static void expect(const char *what, int x, const int *want, int slack)
{
	int c[3], ok = 1;
	rgb(x, 360, c);
	for (int i = 0; i < 3; i++) ok &= abs(c[i] - want[i]) <= slack;
	bad += !ok;
	printf("%-8s %3d %3d %3d, expected %3d %3d %3d  %s\n", what, c[0], c[1], c[2], want[0], want[1], want[2], ok ? "ok" : "WRONG");
}

static void colours(void)
{
	static const char *names[8] = { "white", "yellow", "cyan", "green", "magenta", "red", "blue", "black" };
	static const int bars[8] = { 7, 6, 3, 2, 5, 4, 1, 0 };
	for (int i = 0; i < 8; i++) fill(i * W / 8, (i + 1) * W / 8, bars[i] >> 2 & 1, bars[i] >> 1 & 1, bars[i] & 1);
	convert(1, 1);
	/* the picture shows vis raw pixels from x0 on */
	float step = (float)W / VW, x0 = 0;
	printf("%d x %d\n", W, H);
	for (int i = 0; i < 8; i++) {
		int want[3] = { 255 * (bars[i] >> 2 & 1), 255 * (bars[i] >> 1 & 1), 255 * (bars[i] & 1) };
		expect(names[i], (int)(((i + 0.5f) * (float)W / 8 - x0) / step), want, 6);
	}
}
/* Zoomed, the picture's middle: every place must show what the raw picture has there, whatever the size and the turn; and 1 is as good as nothing */
static void zooming(void)
{
	static uint8_t plain[VW * VH * 3 / 2], out[1920 * 1080], uv[1920 * 540];
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) put(x, y, 64 + (int)(300 + 150 * sinf((float)x / 60) + 120 * sinf((float)y / 45 + 1)));
	struct s9raw_tone tone = { 1, 1, 1, 1 };
	convert(1, 1);
	memcpy(plain, luma, sizeof luma);
	memcpy(plain + sizeof luma, chroma, sizeof chroma);
	tone.zoom = 1;
	s9raw_convert_rows(raw, (uint32_t)W, (uint32_t)H, (uint32_t)LINE, &tone, luma, VW, chroma, VW, VW, VH, 0, VH, 0);
	int ok = memcmp(plain, luma, sizeof luma) == 0 && memcmp(plain + sizeof luma, chroma, sizeof chroma) == 0;
	bad += !ok;
	printf("zoom 1 is the same picture as none  %s\n", ok ? "ok" : "WRONG");
	for (int n = 0; n < 10; n++) {
		float z = (float[]){ 1.1f, 1.5f, 2, 5, 10 }[n % 5], most = 0;
		int w = n < 5 ? VW : 1920, h = w * 9 / 16, turned = n % 2;
		tone.zoom = z;
		struct timespec t0, t1;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		for (int part = 0; part < 4; part++)	/* in bands, as s9cam does */
			s9raw_convert_rows(raw, (uint32_t)W, (uint32_t)H, (uint32_t)LINE, &tone, out, (uint32_t)w, uv, (uint32_t)w, (uint32_t)w, (uint32_t)h,
			    (uint32_t)(h / 8 * part / 4 * 8), (uint32_t)(h / 8 * (part + 1) / 4 * 8), turned);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		for (int y = 4; y < h - 4; y += 7)
			for (int x = 4; x < w - 4; x += 7) {
				float step = (float)W / (float)w / z, sign = turned ? -1 : 1;
				float rx = ((float)W - 1) / 2 + sign * ((float)x - (float)(w - 1) / 2) * step, ry = ((float)H - 1) / 2 + sign * ((float)y - (float)(h - 1) / 2) * step;
				float light = (300 + 150 * sinf(rx / 60) + 120 * sinf(ry / 45 + 1)) / 959;
				float want = 16 + 219 * (light <= 0.0031308f ? 12.92f * light : 1.055f * powf(light, 1 / 2.4f) - 0.055f);
				most = fmaxf(most, fabsf((float)out[y * w + x] - want));
			}
		bad += most > 3;
		printf("zoom %4.1f to %d x %d%s: at most %.1f of 219 off, %.1f ms  %s\n", z, w, h, turned ? ", turned" : "", most,
		    ((double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6), most > 3 ? "WRONG" : "ok");
	}
}
/* The lens for a zoom, on a finger's way up, about the edge and back, by day, in a room and in the dark */
static void lenses(void)
{
	struct { float zoom, light; uint32_t want; } way[] = { { 1, 0.1f, 1 }, { 1.9f, 0.1f, 1 }, { 2, 0.1f, 2 }, { 1.985f, 0.5f, 2 }, { 1.97f, 0.5f, 1 }, { 1.985f, 0.1f, 1 },
	    { 3, 1, 2 }, { 3, 5, 2 }, { 3, 240, 2 }, { 3, 250, 1 }, { 3, 50, 1 }, { 3, 43, 1 }, { 3, 41, 2 }, { 0, 1, 1 }, { 10, 10, 2 } };
	uint32_t lens = 1;
	int ok = 1;
	for (unsigned i = 0; i < sizeof way / sizeof way[0]; i++) {
		lens = s9raw_lens(lens, way[i].zoom, way[i].light);
		ok &= lens == way[i].want;
	}
	/* what it does to the light must not send it straight back */
	for (float z = 1; z < 4; z += 0.01f)
		for (float light = 0.01f; light < 256; light *= 1.1f)
			ok &= s9raw_lens(1, z, light) == 1 || s9raw_lens(2, z, light * 5) == 2;
	bad += !ok;
	printf("the lens for a zoom  %s\n", ok ? "ok" : "WRONG");
}
static void speed(void)
{
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int i = 0; i < 60; i++) convert(1.2f, 1.3f);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	printf("%.1f ms a frame on this machine\n", ((double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6) / 60);
}

/* A textured scene through a lens out of place: a box blur that grows with the distance from its sharp place, and the sensor's noise */
static float texture[1600];
static void scene(float contrast, int blur, int noise)
{
	static float sum[1601];
	for (int i = 0; i < 1600; i++) sum[i + 1] = sum[i] + texture[i];
	for (int y = H / 3 - 8; y < H * 2 / 3 + 8; y++)
		for (int x = W / 3 - 8; x < W * 2 / 3 + 8; x++) {
			int i = (x / 2 + (y / 2) * 3) % 1400 + 100;
			float t = (sum[i + blur + 1] - sum[i - blur]) / (float)(2 * blur + 1);
			put(x, y, 64 + (int)(150 * (1 + contrast * t)) + rand() % (2 * noise + 1) - noise);
		}
}
static void focusing(const char *what, float contrast, int noise, int sharp1, int sharp2, int want1, int want2)
{
	struct s9raw_focus f = { 0 };
	uint32_t lens = 172, before = 172;
	int moves = 0, moves1 = 0, settled1 = 0, settled = 0, at1 = 0;
	for (int n = 1; n <= 400; n++) {
		int sharp = n <= 200 ? sharp1 : sharp2;
		/* the picture was taken with the lens where it was a frame earlier; the header has where it is now */
		scene(contrast, abs((int)before - sharp) / 12, noise);
		before = lens;
		if (s9raw_refocus(&f, (uint64_t)n, lens, s9raw_sharpness(raw, W, H, LINE), 150)) { lens = f.position; moves++; if (n <= 200) settled1 = n; settled = n; }
		if (n == 200) { at1 = (int)lens; moves1 = moves; }
	}
	int ok = abs(at1 - want1) <= 10 && abs((int)lens - want2) <= 10 && f.state >= 3 && settled1 < 120 && settled < 390;
	bad += !ok;
	printf("focus, %s: %d (%d moves, %d frames), then %d (%d moves, frame %d); wanted %d and %d  %s\n", what, at1, moves1, settled1, (int)lens, moves - moves1,
	    settled, want1, want2, ok ? "ok" : "WRONG");
}

int main(void)
{
	lenses();
	colours();
	speed();
	zooming();
	W = 2016; H = 1512; LINE = 2528;
	colours();
	zooming();
	speed();
	/* a grey wall under a lamp: red strong, blue weak; it must come out grey at sRGB's value for its light */
	struct s9raw_look look;
	struct s9raw_auto a = { 0 };
	fill(0, W, 0.16f, 0.2f, 0.08f);
	s9raw_measure(raw, W, H, LINE, &look);
	s9raw_adjust(&a, &look, 1000, 0, 2574, 2 * 2574);
	convert(a.red, a.blue);
	expect("grey", 640, (int[3]){ 124, 124, 124 }, 3);
	/* exposure: a scene at light s, seen two frames late, from too bright and from too dark */
	for (int k = 0; k < 3; k++) {
		float s = (float[]){ 0.02f, 0.00005f, 0.000004f }[k];
		uint32_t e[3] = { 1000, 1000, 1000 }, g[3] = { 0 };
		int settled = 0;
		memset(&a, 0, sizeof a);
		for (int n = 1; n <= 90; n++) {
			float v = fminf(959, 959 * s * (float)e[2] * 1024 / (1024 - (float)g[2]));
			look = (struct s9raw_look){ v, v, v, v, v >= 939 };
			e[2] = e[1]; g[2] = g[1]; e[1] = e[0]; g[1] = g[0];
			if (s9raw_adjust(&a, &look, e[2], g[2], 2574, 2 * 2574)) { e[0] = a.exposure; g[0] = a.gain; settled = n; }
		}
		printf("light %.6f: %u lines, gain code %u, level %.0f of 959, last change at frame %d\n", s, e[0], g[0], look.level, settled);
		bad += settled > 45 || (k < 2 && fabsf(look.level - 153) > 22);
	}
	for (int i = 0; i < 1600; i++) texture[i] = (float)(rand() % 201 - 100) / 100;
	focusing("far, then near", 0.6f, 6, 130, 390, 130, 390);
	focusing("middle, nothing changes", 0.6f, 6, 251, 251, 251, 251);
	focusing("little contrast, noisy", 0.25f, 30, 300, 150, 300, 150);
	focusing("a blank wall", 0, 30, 300, 300, 172, 172);
	puts(bad ? "FAILED" : "all right");
	return bad != 0;
}
