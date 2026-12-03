#include "bootmark.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bootmark_labels.h"

// See bootmark.h. Everything is a dot on a square grid: a broad ribbon that
// twists as it sweeps across the screen, and under it the word RIBBON in 5x7
// dot-matrix letters. Lit dots take the Ribbon spectrum (the six theme
// accents in a row), dithered from dot to dot between neighbouring colours
// like an old palette display.

#define SS 3		  // subsamples per pixel, per axis, for the dots' edges
#define NONE 0xFFFF	  // no dot here
#define RIBBON_END 0.82f // progress at which the ribbon is complete; the word follows

typedef struct {
	float r, g, b;
} col;

struct bootmark {
	int x, y, w, h;
	uint8_t bg_r, bg_g, bg_b;
	// Per pixel of the rectangle.
	uint8_t *ghost;	   // 3 bytes: not yet lit (and the boot logo)
	uint8_t *lit;	   // 3 bytes: lit at full strength
	uint16_t *lit565;  // the same, ready to draw
	uint16_t *thr;	   // progress (0..65534) from which the pixel's dot is lit; NONE
};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static col rgbf(uint32_t c) {
	return (col){(float)((c >> 16) & 0xFF) / 255.0f, (float)((c >> 8) & 0xFF) / 255.0f, (float)(c & 0xFF) / 255.0f};
}
static col cmix(col a, col b, float t) {
	return (col){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
static uint16_t pack565(const uint8_t *c) {
	return (uint16_t)(((c[0] & 0xF8) << 8) | ((c[1] & 0xFC) << 3) | (c[2] >> 3));
}
static void store(uint8_t *out, col c) {
	out[0] = (uint8_t)lroundf(clampf(c.r, 0, 1) * 255.0f);
	out[1] = (uint8_t)lroundf(clampf(c.g, 0, 1) * 255.0f);
	out[2] = (uint8_t)lroundf(clampf(c.b, 0, 1) * 255.0f);
}

// The Ribbon spectrum: theme.c's accents, ordered round the colour wheel.
static const uint32_t SPECTRUM[] = {0xD56199, 0x9141AC, 0x6F7FE0, 0xB9DCFA, 0x2EC27E, 0xE5A50A, 0xFF7800};
#define NSPEC ((int)(sizeof(SPECTRUM) / sizeof(SPECTRUM[0])))
static const uint8_t BAYER4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

// A dot's colour at `t` (0..1) along the spectrum. No blend: each dot takes
// one palette colour, picked by an ordered dither on its grid position.
static col spectrum(float t, int gx, int gy, bool dark) {
	t = clampf(t, 0.0f, 0.9999f) * (float)(NSPEC - 1);
	int i = (int)t;
	float f = t - (float)i;
	col c = rgbf(SPECTRUM[f * 16.0f > (float)BAYER4[gy & 3][gx & 3] + 0.5f ? i + 1 : i]);
	// On the light paper the pale stops would vanish: take them down a little.
	return dark ? c : cmix(c, rgbf(0x20243B), 0.22f);
}

// 5x7 capitals, drawn for this mark.
static const char *const GLYPH_R[7] = {"1110", "1001", "1001", "1110", "1010", "1001", "1001"};
static const char *const GLYPH_I[7] = {"111", "010", "010", "010", "010", "010", "111"};
static const char *const GLYPH_B[7] = {"1110", "1001", "1001", "1110", "1001", "1001", "1110"};
static const char *const GLYPH_O[7] = {"0110", "1001", "1001", "1001", "1001", "1001", "0110"};
static const char *const GLYPH_N[7] = {"1001", "1101", "1101", "1011", "1011", "1001", "1001"};
static const char *const *const WORD[] = {GLYPH_R, GLYPH_I, GLYPH_B, GLYPH_B, GLYPH_O, GLYPH_N};
#define NLETTERS 6

typedef struct {
	float x, y;	   // centre, screen pixels
	float r_lit;   // radius once lit
	float r_ghost; // radius before; 0 for none
	uint16_t thr;  // progress at which it lights, 0..65534
	col lit;
} dot_t;

// The ribbon's spine at `t` (0..1) and its half-width there, in units of the
// screen width: a rising and falling sweep, narrowing where it twists.
static void ribbon_at(float t, float *x, float *y, float *hw) {
	*x = 0.15f + t * 0.70f;
	*y = -0.115f * sinf(t * 3.14159f * 1.6f - 0.5f);
	*hw = 0.071f * (0.18f + 0.82f * fabsf(cosf(t * 3.14159f * 1.5f)));
}

bootmark_t *bootmark_create(int w, int h, bool dark, int accent) {
	(void)accent; // the spectrum is every accent at once
	if (w <= 0 || h <= 0) return NULL;
	bootmark_t *m = calloc(1, sizeof(*m));
	if (!m) return NULL;

	col bg = rgbf(dark ? 0x0E0F16 : 0xF4F3FA);
	col off = rgbf(dark ? 0x23263A : 0xDCDAE6);
	col label_col = rgbf(dark ? 0x7A7E90 : 0x6E7080);
	m->bg_r = (uint8_t)lroundf(bg.r * 255.0f);
	m->bg_g = (uint8_t)lroundf(bg.g * 255.0f);
	m->bg_b = (uint8_t)lroundf(bg.b * 255.0f);

	// --- The dots -----------------------------------------------------------
	float unit = (float)w;
	float pitch = roundf(unit / 60.0f);		   // 8 px on a 480-wide screen
	float ribbon_cy = (float)h * 0.40f;
	float word_pitch = roundf(unit * 0.019f);  // 9 px
	int word_cols = 0;
	for (int l = 0; l < NLETTERS; l++) word_cols += (int)strlen(WORD[l][0]) + 1;
	word_cols -= 1;
	float word_w = (float)(word_cols - 1) * word_pitch;
	float word_x0 = ((float)w - word_w) * 0.5f;
	float word_y0 = ribbon_cy + unit * 0.20f;

	int grid_w = (int)((float)w / pitch), grid_h = (int)(unit * 0.36f / pitch);
	int cap = grid_w * grid_h + 7 * word_cols;
	dot_t *dots = malloc(sizeof(dot_t) * (size_t)cap);
	if (!dots) {
		free(m);
		return NULL;
	}
	int n = 0;

	// Ribbon: every grid point inside the band, lit in order along it. Dots
	// shrink towards the band's edges, so it reads as rounded cloth.
	enum { SAMPLES = 240 };
	float sx[SAMPLES + 1], sy[SAMPLES + 1], shw[SAMPLES + 1];
	for (int i = 0; i <= SAMPLES; i++) {
		ribbon_at((float)i / SAMPLES, &sx[i], &sy[i], &shw[i]);
		sx[i] *= unit;
		sy[i] = ribbon_cy + sy[i] * unit;
		shw[i] *= unit;
	}
	float top = ribbon_cy - unit * 0.18f;
	for (int gy = 0; gy < grid_h; gy++) {
		for (int gx = 0; gx < grid_w; gx++) {
			float X = ((float)gx + 0.5f) * pitch, Y = top + ((float)gy + 0.5f) * pitch;
			float best_e = 2.0f, best_t = 0;
			for (int i = 0; i <= SAMPLES; i++) {
				float e = hypotf(X - sx[i], Y - sy[i]) / shw[i];
				// The first pass of the band that covers the point owns it.
				if (e < 1.0f) {
					best_e = e;
					best_t = (float)i / SAMPLES;
					break;
				}
			}
			if (best_e >= 1.0f) continue;
			dots[n++] = (dot_t){X, Y, pitch * (0.40f - 0.17f * best_e), pitch * 0.15f,
								(uint16_t)lroundf(best_t * RIBBON_END * 65534.0f), spectrum(best_t, gx, gy, dark)};
		}
	}

	// Word: column by column, left to right, once the ribbon is done. No
	// ghost: it appears, it is not traced.
	int col0 = 0;
	for (int l = 0; l < NLETTERS; l++) {
		int lw = (int)strlen(WORD[l][0]);
		for (int r = 0; r < 7; r++) {
			for (int c = 0; c < lw; c++) {
				if (WORD[l][r][c] != '1') continue;
				int gc = col0 + c;
				float k = (float)gc / (float)(word_cols - 1);
				float u = RIBBON_END + (1.0f - RIBBON_END) * k;
				dots[n++] = (dot_t){word_x0 + (float)gc * word_pitch, word_y0 + (float)r * word_pitch,
									word_pitch * 0.36f, 0.0f, (uint16_t)lroundf(u * 65534.0f),
									spectrum(k, gc, r, dark)};
			}
		}
		col0 += lw + 1;
	}

	// --- Layout of the rectangle -------------------------------------------
	const bootmark_label_t *label = h == 800   ? &BOOTMARK_LABELS[BOOTMARK_LABEL_R1]
									: h == 720 ? &BOOTMARK_LABELS[BOOTMARK_LABEL_R3PII]
											   : NULL;
	float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
	for (int i = 0; i < n; i++) {
		minx = fminf(minx, dots[i].x - dots[i].r_lit);
		maxx = fmaxf(maxx, dots[i].x + dots[i].r_lit);
		miny = fminf(miny, dots[i].y - dots[i].r_lit);
		maxy = fmaxf(maxy, dots[i].y + dots[i].r_lit);
	}
	int label_x = label ? (w - label->w) / 2 : 0;
	int label_y = (int)ceilf(word_y0 + 6.0f * word_pitch + word_pitch * 0.36f) + 20;
	int x0 = (int)floorf(minx) - 3, x1 = (int)ceilf(maxx) + 3;
	int y0 = (int)floorf(miny) - 3, y1 = (int)ceilf(maxy) + 3;
	if (label) {
		if (label_x - 2 < x0) x0 = label_x - 2;
		if (label_x + label->w + 2 > x1) x1 = label_x + label->w + 2;
		if (label_y + label->h + 2 > y1) y1 = label_y + label->h + 2;
	}
	m->x = x0 < 0 ? 0 : x0;
	m->y = y0 < 0 ? 0 : y0;
	m->w = (x1 > w ? w : x1) - m->x;
	m->h = (y1 > h ? h : y1) - m->y;

	size_t npx = (size_t)m->w * (size_t)m->h;
	m->ghost = malloc(npx * 3);
	m->lit = malloc(npx * 3);
	m->lit565 = malloc(npx * 2);
	m->thr = malloc(npx * 2);
	if (!m->ghost || !m->lit || !m->lit565 || !m->thr) {
		free(dots);
		bootmark_destroy(m);
		return NULL;
	}

	// --- Down to pixels -----------------------------------------------------
	// Dots never overlap (radius < half the pitch), so each pixel belongs to
	// at most one: the nearest. Its coverage is measured on a 3x3 grid.
	float *cov_lit = calloc(npx, sizeof(float));
	float *cov_ghost = calloc(npx, sizeof(float));
	int *owner = malloc(npx * sizeof(int));
	if (!cov_lit || !cov_ghost || !owner) {
		free(cov_lit);
		free(cov_ghost);
		free(owner);
		free(dots);
		bootmark_destroy(m);
		return NULL;
	}
	for (size_t i = 0; i < npx; i++) owner[i] = -1;
	for (int d = 0; d < n; d++) {
		const dot_t *dt = &dots[d];
		int px0 = (int)floorf(dt->x - dt->r_lit) - m->x, px1 = (int)ceilf(dt->x + dt->r_lit) - m->x;
		int py0 = (int)floorf(dt->y - dt->r_lit) - m->y, py1 = (int)ceilf(dt->y + dt->r_lit) - m->y;
		for (int py = py0; py <= py1; py++) {
			if (py < 0 || py >= m->h) continue;
			for (int px = px0; px <= px1; px++) {
				if (px < 0 || px >= m->w) continue;
				int lit = 0, gh = 0;
				for (int sy = 0; sy < SS; sy++) {
					for (int sx = 0; sx < SS; sx++) {
						float X = (float)(px + m->x) + ((float)sx + 0.5f) / SS;
						float Y = (float)(py + m->y) + ((float)sy + 0.5f) / SS;
						float dd = hypotf(X - dt->x, Y - dt->y);
						lit += dd <= dt->r_lit;
						gh += dd <= dt->r_ghost;
					}
				}
				if (!lit) continue;
				size_t i = (size_t)py * m->w + px;
				owner[i] = d;
				cov_lit[i] = (float)lit / (SS * SS);
				cov_ghost[i] = (float)gh / (SS * SS);
			}
		}
	}
	for (int py = 0; py < m->h; py++) {
		for (int px = 0; px < m->w; px++) {
			size_t i = (size_t)py * m->w + px;
			int d = owner[i];
			col gc = bg, lc = bg;
			if (d >= 0) {
				gc = cmix(bg, off, cov_ghost[i]);
				lc = cmix(bg, dots[d].lit, cov_lit[i]);
			}
			if (label) {
				int lx = px + m->x - label_x, ly = py + m->y - label_y;
				if (lx >= 0 && lx < label->w && ly >= 0 && ly < label->h) {
					float a = (float)label->alpha[ly * label->w + lx] / 255.0f;
					gc = cmix(gc, label_col, a);
					lc = cmix(lc, label_col, a);
				}
			}
			store(m->ghost + i * 3, gc);
			store(m->lit + i * 3, lc);
			m->lit565[i] = pack565(m->lit + i * 3);
			m->thr[i] = d >= 0 ? dots[d].thr : NONE;
		}
	}
	free(cov_lit);
	free(cov_ghost);
	free(owner);
	free(dots);
	return m;
}

void bootmark_destroy(bootmark_t *m) {
	if (!m) return;
	free(m->ghost);
	free(m->lit);
	free(m->lit565);
	free(m->thr);
	free(m);
}

uint16_t bootmark_background565(const bootmark_t *m) {
	return (uint16_t)(((m->bg_r & 0xF8) << 8) | ((m->bg_g & 0xFC) << 3) | (m->bg_b >> 3));
}

uint32_t bootmark_background_rgb(const bootmark_t *m) {
	return ((uint32_t)m->bg_r << 16) | ((uint32_t)m->bg_g << 8) | m->bg_b;
}

void bootmark_rect(const bootmark_t *m, int *x, int *y, int *w, int *h) {
	if (x) *x = m->x;
	if (y) *y = m->y;
	if (w) *w = m->w;
	if (h) *h = m->h;
}

const uint8_t *bootmark_still_rgb(const bootmark_t *m) { return m->ghost; }

// `glow` 0..256 scales how far a lit pixel stands from its ghost; 256 is fully
// lit. Only the finished mark blinks, so below 256 every dot counts as lit.
static void render(const bootmark_t *m, float progress, int glow, uint16_t *dst, int stride, bool turned) {
	int p = progress <= 0.0f ? -1 : (progress >= 1.0f ? 65534 : (int)(progress * 65534.0f));
	for (int y = 0; y < m->h; y++) {
		uint16_t *row = turned ? dst + (size_t)(m->h - 1 - y) * stride + (m->w - 1) : dst + (size_t)y * stride;
		int step = turned ? -1 : 1;
		size_t i = (size_t)y * m->w;
		for (int x = 0; x < m->w; x++, i++, row += step) {
			uint16_t t = m->thr[i];
			const uint8_t *g = m->ghost + i * 3;
			if (t == NONE || p < t) {
				*row = pack565(g);
			} else if (glow >= 256) {
				*row = m->lit565[i];
			} else {
				const uint8_t *l = m->lit + i * 3;
				uint8_t c[3];
				for (int k = 0; k < 3; k++) c[k] = (uint8_t)(g[k] + (((int)l[k] - g[k]) * glow >> 8));
				*row = pack565(c);
			}
		}
	}
}

void bootmark_render(const bootmark_t *m, float progress, uint16_t *dst, int stride) {
	render(m, progress, 256, dst, stride, false);
}

void bootmark_render_rotated(const bootmark_t *m, float progress, uint16_t *dst, int stride) {
	render(m, progress, 256, dst, stride, true);
}

void bootmark_render_blink(const bootmark_t *m, float level, uint16_t *dst, int stride) {
	int glow = (int)lroundf(clampf(level, 0.0f, 1.0f) * 256.0f);
	render(m, 1.0f, glow, dst, stride, false);
}
