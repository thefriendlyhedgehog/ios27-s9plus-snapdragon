/* A camera's raw picture to video, and the automatic exposure and white balance that go with it (s9raw.c). */
#ifndef S9RAW_H
#define S9RAW_H
#include <stdint.h>

struct s9raw_look {		/* what a frame looked like, linear light, 0..1023 after the black level */
	float r, g, b;		/* averages of the cells that are neither black nor blown out */
	float level;		/* the brightness exposure goes by: the middle of the picture counts double */
	float middle;		/* the brightness of the middle alone, half the width and half the height */
	float blown;		/* the share of cells with a channel at its limit */
};
struct s9raw_auto {		/* starts as all zeros */
	uint32_t exposure, gain;	/* the sensor's lines and gain code to use next */
	float red, blue;		/* white balance against green */
	float digital;			/* brightening after the sensor's own, in the dark */
	uint32_t frames, fixed;		/* fixed: no white balance (the colour bars) */
	uint32_t front;			/* the front camera: a face fills much of its picture */
};

struct s9raw_tone {
	float red, blue, digital;	/* gains: white balance against green, and all of them alike */
	float colour;			/* how much of the colour matrix: 1, less in the dark */
	uint32_t front;			/* the front camera's colour matrix */
	float shade;			/* how much of its lens's falloff towards the corners to make up for: 0 to 1, less in the dark */
	float zoom;			/* only the middle of the picture, this many times as large; 0 or 1: all of it */
	uint32_t tele;			/* the telephoto's falloff, not the main lens's */
};

/* RAW10 (four pixels in five bytes, green-red over blue-green: both the front and the rear sensor) to NV12, video range, BT.709: the sensor's
 * whole width (less with tone->zoom), the middle of its height. width (up to 1920) is a multiple of 4, height even. The picture's rows from..to only (from even), for threads: the
 * calls together give the same picture. The first call ever must be alone. turned: half a turn, for a sensor mounted the other way up. */
void s9raw_convert_rows(const uint8_t *raw, uint32_t raw_width, uint32_t raw_height, uint32_t line, const struct s9raw_tone *tone, uint8_t *luma,
    uint32_t luma_line, uint8_t *chroma, uint32_t chroma_line, uint32_t width, uint32_t height, uint32_t from, uint32_t to, int turned);

/* How far a picture (its brightness) is from the one before, up to S9RAW_REACH pixels each way: what is at x, y now was at x + dx, y + dy. */
enum { S9RAW_REACH = 24 };
struct s9raw_sums {		/* starts as all zeros */
	int32_t columns[1920], rows[1920];
	int any;
};
void s9raw_moved(struct s9raw_sums *past, const uint8_t *luma, uint32_t line, uint32_t width, uint32_t height, int *dx, int *dy);

/* Noise reduction over time, for a plane of the finished picture, rows from..to (multiples of 8, or the last rows stay as they are), width a
 * multiple of 8. past: width * height numbers, sixteenths, kept from picture to picture (NULL: none yet), read dx, dy further on; next: the ones
 * for the next picture. noise: from s9raw_noise() over the last picture's offs, which this adds to. */
enum { S9RAW_OFFS = 512 };
void s9raw_steady(const uint16_t *past, uint16_t *next, int dx, int dy, float noise, uint32_t *offs, uint8_t *plane, uint32_t line, uint32_t width,
    uint32_t height, uint32_t from, uint32_t to);
/* Noise reduction within a picture: every sample a little towards those of its eight neighbours, `apart` samples away, that differ from it by less than
 * about `threshold`; edges stay. One plane into another; pair: 1 for the brightness, 2 for the colours. Once for each of 1, 2 and 4 apart. Reads
 * `apart` rows above and below from..to. */
void s9raw_smooth(const uint8_t *in, uint8_t *out, uint32_t line, uint32_t width, uint32_t height, uint32_t pair, uint32_t apart, float threshold,
    uint32_t from, uint32_t to);
/* Edges a little stronger, for the brightness. Reads a row above and below from..to. noise: about what is left in the picture. */
void s9raw_sharpen(const uint8_t *in, uint32_t in_line, uint8_t *out, uint32_t out_line, uint32_t width, uint32_t height, float noise, uint32_t from,
    uint32_t to);
float s9raw_noise(const uint32_t *offs);

void s9raw_measure(const uint8_t *raw, uint32_t raw_width, uint32_t raw_height, uint32_t line, struct s9raw_look *look);
/* A zoomed picture has fewer of the sensor's pixels to each of its own, so more noise, and in larger spots. How much more s9raw_noise() may find than
 * at 1x (1 to 2), and how many rounds of s9raw_smooth, 1, 2, 4 and 8 apart, take care of the spots (0: none). experiments/s9raw/zoomed.py */
float s9raw_louder(float zoom);
uint32_t s9raw_rounds(float zoom);

/* Which of the rear lenses a zoom is for: 1 the main one, 2 the telephoto. lens: the one in use; light: how much longer than a frame, or brighter by
 * gain and afterwards, it exposes (1: a whole frame, no gain). A pixel of the telephoto gets about a fifth of the main one's light. But of the same
 * thing it gets 77 % in all (openings of 6.05 / 2.4 and 4.3 / 1.5 mm), over four times as many pixels: worth it even in a dim room
 * (experiments/s9raw/lenses.py), until it can't be brightened any more: at most 2 frames, 16 times gain and 8 times afterwards, 256. */
#define S9RAW_TELE 1.97f	/* its picture against the main lens's: 6.05 mm over 1.0 um pixels, 4.3 mm over 1.4 um */
uint32_t s9raw_lens(uint32_t lens, float zoom, float light);

/* The next exposure from a frame taken with (exposure, gain); 1 if the sensor needs new values */
int s9raw_adjust(struct s9raw_auto *a, const struct s9raw_look *look, uint32_t exposure, uint32_t gain, uint32_t max_exposure,
    uint32_t slowest);

/* Focus by contrast: the lens is swept over its range, then in small steps around the sharpest place, and stays there until the picture changes. */
struct s9raw_focus {		/* starts as all zeros, but for lens */
	uint32_t lens;		/* 0 the main camera's, 1 the front one's, 2 the telephoto's: each has its own range */
	uint32_t position;	/* where the lens should be */
	uint32_t state, end, step, best_at, arrived, count, still, off;
	uint32_t found, near, previous_at;	/* the last search's place; looking around that first */
	float best, lowest, last, reference, level, before, after, previous;
};
/* How sharp the middle third of the picture is, whatever its brightness */
float s9raw_sharpness(const uint8_t *raw, uint32_t raw_width, uint32_t raw_height, uint32_t line);
/* Once for each frame: its number, the lens position it reports (0: no motor), its sharpness and level. 1 if the lens should move. */
int s9raw_refocus(struct s9raw_focus *f, uint64_t frame, uint32_t at, float sharpness, float level);
/* 1 while it searches: leave the exposure alone then */
int s9raw_focusing(const struct s9raw_focus *f);
/* 1 when a search is over and the picture has been looked at since */
int s9raw_settled(const struct s9raw_focus *f);
#endif
