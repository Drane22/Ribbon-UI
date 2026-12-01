#include "bootmark.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bootmark_labels.h"

// See bootmark.h. The word is laid out in "word units": baseline at y = 0,
// caps about 106 high, the descender about 56 below, y up.

#define SS 3			 // subsamples per pixel, per axis, for the coverage
#define SEG_PER_SPAN 40	 // samples of the stroke between two of its points
#define HALF_WIDTH 9.0f	 // the ribbon's half-width at its widest, word units
#define NIB 0.62f		 // the angle the flat ribbon is held at, radians
#define NONE 0xFFFF		 // no stroke

typedef struct {
	float x, y;
} pt;

// The stroke, through these points (a centripetal Catmull-Rom passes through
// each). One connected line from the hook on the H to the tail of the y.
static const pt PATH[] = {
	// a small hook at the top of the H, then down its left stem
	{-2, 86}, {8, 102}, {22, 106}, {18, 74}, {12, 36}, {8, 4},
	// back up the stem to mid-height, then flat across the crossbar
	{12, 28}, {20, 52}, {40, 60}, {62, 61}, {80, 58},
	// right stem: up to the cap line, down to the baseline
	{84, 84}, {90, 106}, {86, 76}, {80, 36}, {78, 6},
	// join to i
	{90, 2}, {104, 18}, {114, 48},
	// down the i
	{110, 20}, {114, 2}, {128, 6},
	// B: up the stem
	{140, 36}, {148, 72}, {154, 106},
	// top bowl
	{180, 108}, {192, 90}, {182, 70}, {158, 58},
	// bottom bowl
	{186, 54}, {198, 30}, {186, 6}, {162, 0}, {148, 8},
	// under the bowl and up into y
	{168, -4}, {194, 4}, {210, 30}, {212, 50},
	// y: first arm down and up
	{210, 22}, {220, 6}, {234, 14}, {244, 50},
	// descender, loop, and the tail with its twist
	{240, 10}, {232, -26}, {218, -54}, {200, -56}, {198, -38}, {222, -22}, {258, -8}, {290, 8},
};
#define NP ((int)(sizeof(PATH) / sizeof(PATH[0])))
#define AFTER_I 21				 // PATH index where the i is finished: its dot is written then
static const pt DOT = {119, 80}; // the i's dot, a small square of ribbon on its corner

struct bootmark {
	int x, y, w, h;
	uint8_t bg_r, bg_g, bg_b;
	// Per pixel of the rectangle.
	uint8_t *ghost;	   // 3 bytes: nothing written yet (and the boot logo)
	uint16_t *written; // RGB565: the stroke written through here
	uint16_t *mid;	   // RGB565: at a crossing, the lower stroke written, the upper not
	uint16_t *top;	   // progress (0..65534) from which the upper stroke here is written; NONE
	uint16_t *under;   // the same for the stroke it crosses; NONE
};

typedef struct {
	float r, g, b;
} col;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static col rgbf(uint32_t c) {
	return (col){(float)((c >> 16) & 0xFF) / 255.0f, (float)((c >> 8) & 0xFF) / 255.0f, (float)(c & 0xFF) / 255.0f};
}
static col cmix(col a, col b, float t) {
	return (col){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
static uint16_t to565(col c) {
	int r = (int)lroundf(clampf(c.r, 0, 1) * 255.0f), g = (int)lroundf(clampf(c.g, 0, 1) * 255.0f),
		b = (int)lroundf(clampf(c.b, 0, 1) * 255.0f);
	return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// theme.c's accents, in its order.
static const uint32_t ACCENTS[6] = {0xB9DCFA, 0xFF7800, 0xE5A50A, 0x2EC27E, 0x9141AC, 0xD56199};

static pt catmull(pt p0, pt p1, pt p2, pt p3, float t) {
	float d01 = sqrtf(hypotf(p1.x - p0.x, p1.y - p0.y)) + 1e-4f;
	float d12 = sqrtf(hypotf(p2.x - p1.x, p2.y - p1.y)) + 1e-4f;
	float d23 = sqrtf(hypotf(p3.x - p2.x, p3.y - p2.y)) + 1e-4f;
	float t0 = 0, t1 = d01, t2 = t1 + d12, t3 = t2 + d23;
	float u = t1 + (t2 - t1) * t;
#define LERP(a, b, ta, tb) \
	(pt) { ((tb - u) * a.x + (u - ta) * b.x) / (tb - ta), ((tb - u) * a.y + (u - ta) * b.y) / (tb - ta) }
	pt a1 = LERP(p0, p1, t0, t1), a2 = LERP(p1, p2, t1, t2), a3 = LERP(p2, p3, t2, t3);
	pt b1 = LERP(a1, a2, t0, t2), b2 = LERP(a2, a3, t1, t3);
	return LERP(b1, b2, t1, t2);
#undef LERP
}

// One subsample of the grid: which part of the stroke covers it, and how lit.
typedef struct {
	uint16_t top, under; // progress values, NONE when nothing
	int8_t shade;		 // -127..127: the light on the ribbon there; negative = its reverse face
} cell_t;

static col cloth_colour(float sh, col deep, col base, col hi) {
	if (sh >= 0) return cmix(cmix(deep, base, clampf(sh * 1.6f, 0, 1)), hi, clampf((sh - 0.6f) * 2.2f, 0, 1));
	return cmix(deep, base, 0.35f * -sh);
}

bootmark_t *bootmark_create(int w, int h, bool dark, int accent) {
	if (w <= 0 || h <= 0) return NULL;
	if (accent < 0 || accent > 5) accent = 0;
	bootmark_t *m = calloc(1, sizeof(*m));
	if (!m) return NULL;

	col bg = rgbf(dark ? 0x10121D : 0xF4F3FA);
	col ink = rgbf(dark ? 0xEDEDF2 : 0x20243B);
	col acc = rgbf(ACCENTS[accent]);
	float lum = 0.2126f * acc.r + 0.7152f * acc.g + 0.0722f * acc.b;
	// On the light theme a pale accent would vanish into the paper: deepen it.
	col base = dark ? acc : cmix(acc, rgbf(0x20243B), 0.18f + 0.55f * clampf(lum - 0.45f, 0.0f, 1.0f));
	col hi = cmix(base, rgbf(0xFFFFFF), dark ? 0.5f : 0.38f);
	col deep = cmix(base, dark ? rgbf(0x0B0C18) : rgbf(0x20243B), 0.5f);
	col ghost = cmix(bg, ink, dark ? 0.10f : 0.09f);
	col label_col = rgbf(dark ? 0x85858B : 0x6E7080);
	m->bg_r = (uint8_t)lroundf(bg.r * 255.0f);
	m->bg_g = (uint8_t)lroundf(bg.g * 255.0f);
	m->bg_b = (uint8_t)lroundf(bg.b * 255.0f);

	// The stroke, sampled densely and measured, so progress is pen distance.
	int ns = (NP - 1) * SEG_PER_SPAN + 1;
	pt *s = malloc(sizeof(pt) * (size_t)ns);
	float *len = malloc(sizeof(float) * (size_t)ns);
	if (!s || !len) {
		free(s);
		free(len);
		free(m);
		return NULL;
	}
	int n = 0;
	for (int i = 0; i < NP - 1; i++) {
		pt p0 = PATH[i > 0 ? i - 1 : 0], p1 = PATH[i], p2 = PATH[i + 1], p3 = PATH[i + 2 < NP ? i + 2 : NP - 1];
		for (int k = 0; k < SEG_PER_SPAN; k++) s[n++] = catmull(p0, p1, p2, p3, (float)k / SEG_PER_SPAN);
	}
	s[n++] = PATH[NP - 1];
	len[0] = 0;
	for (int i = 1; i < n; i++) len[i] = len[i - 1] + hypotf(s[i].x - s[i - 1].x, s[i].y - s[i - 1].y);
	float total = len[n - 1];
	float dot_u = len[AFTER_I * SEG_PER_SPAN] / total;

	// Layout: the word about 62% of the screen's width, its cap height
	// centred a little above the middle, the model name 24 px under the
	// descender.
	float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
	for (int i = 0; i < n; i++) {
		minx = fminf(minx, s[i].x);
		maxx = fmaxf(maxx, s[i].x);
		miny = fminf(miny, s[i].y);
		maxy = fmaxf(maxy, s[i].y);
	}
	float k = (float)w * 0.62f / (maxx - minx);
	float ox = (float)w * 0.5f - (minx + maxx) * 0.5f * k; // screen x of word x = 0
	float oy = (float)h * 0.44f + 53.0f * k;			   // screen y of the baseline
	const bootmark_label_t *label = h == 800   ? &BOOTMARK_LABELS[BOOTMARK_LABEL_R1]
									: h == 720 ? &BOOTMARK_LABELS[BOOTMARK_LABEL_R3PII]
											   : NULL;
	float pad = HALF_WIDTH * k + 4.0f;
	int x0 = (int)floorf(ox + minx * k - pad), x1 = (int)ceilf(ox + maxx * k + pad);
	int y0 = (int)floorf(oy - maxy * k - pad), y1 = (int)ceilf(oy - miny * k + pad);
	int label_x = label ? (w - label->w) / 2 : 0;
	int label_y = (int)ceilf(oy - miny * k) + 24;
	if (label) {
		if (label_x < x0) x0 = label_x;
		if (label_x + label->w > x1) x1 = label_x + label->w;
		if (label_y + label->h > y1) y1 = label_y + label->h;
	}
	x1 += 2; // a plain-background border all round
	y1 += 2;
	x0 -= 2;
	y0 -= 2;
	m->x = x0 < 0 ? 0 : x0;
	m->y = y0 < 0 ? 0 : y0;
	m->w = (x1 > w ? w : x1) - m->x;
	m->h = (y1 > h ? h : y1) - m->y;

	size_t npx = (size_t)m->w * (size_t)m->h;
	int gw = m->w * SS, gh = m->h * SS;
	cell_t *grid = malloc(sizeof(cell_t) * (size_t)gw * (size_t)gh);
	m->ghost = malloc(npx * 3);
	m->written = malloc(npx * 2);
	m->mid = malloc(npx * 2);
	m->top = malloc(npx * 2);
	m->under = malloc(npx * 2);
	if (!grid || !m->ghost || !m->written || !m->mid || !m->top || !m->under) {
		free(grid);
		free(s);
		free(len);
		bootmark_destroy(m);
		return NULL;
	}
	for (size_t i = 0; i < (size_t)gw * gh; i++) grid[i] = (cell_t){NONE, NONE, 0};

	// Draw the ribbon onto the subsample grid in writing order: later parts of
	// the stroke lie over earlier ones, and remember what they cross.
	float nx = cosf(NIB + 1.5708f), ny = sinf(NIB + 1.5708f);
	for (int i = 0; i < n - 1; i++) {
		float u = len[i] / total;
		float ang = atan2f(s[i + 1].y - s[i].y, s[i + 1].x - s[i].x);
		// A flat ribbon held at the nib angle: wide across it, thin along it.
		float wfac = 0.28f + 0.72f * fabsf(sinf(ang - NIB));
		float face = 1.0f;
		float tail = (u - 0.9f) / 0.1f;
		if (tail > 0) {
			// The signature: the tail turns over and shows its reverse.
			float tw = cosf(tail * 3.14159f);
			wfac *= fabsf(tw) * 0.9f + 0.1f;
			if (tw < 0) face = -1.0f;
		}
		float hw = HALF_WIDTH * wfac * (0.35f + 0.65f * clampf(u / 0.025f, 0, 1));
		float shade = (0.5f + 0.5f * sinf(ang * 2.0f + 0.8f)) * face; // light catching the turns
		pt q[4] = {{s[i].x - nx * hw, s[i].y - ny * hw}, {s[i + 1].x - nx * hw, s[i + 1].y - ny * hw},
				   {s[i + 1].x + nx * hw, s[i + 1].y + ny * hw}, {s[i].x + nx * hw, s[i].y + ny * hw}};
		float qx[4], qy[4], ymin = 1e9f, ymax = -1e9f;
		for (int c = 0; c < 4; c++) {
			qx[c] = (ox + q[c].x * k - (float)m->x) * SS;
			qy[c] = (oy - q[c].y * k - (float)m->y) * SS;
			ymin = fminf(ymin, qy[c]);
			ymax = fmaxf(ymax, qy[c]);
		}
		uint16_t uq = (uint16_t)lroundf(u * 65534.0f);
		for (int y = (int)fmaxf(0, floorf(ymin)); y <= (int)fminf((float)(gh - 1), ceilf(ymax)); y++) {
			float yc = (float)y + 0.5f, xl = 1e9f, xr = -1e9f;
			for (int c = 0; c < 4; c++) {
				int d = (c + 1) & 3;
				if ((yc < qy[c]) == (yc < qy[d])) continue;
				float x = qx[c] + (yc - qy[c]) * (qx[d] - qx[c]) / (qy[d] - qy[c]);
				xl = fminf(xl, x);
				xr = fmaxf(xr, x);
			}
			if (xl > xr) continue;
			for (int x = (int)fmaxf(0, floorf(xl - 0.4f)); x <= (int)fminf((float)(gw - 1), ceilf(xr + 0.4f) - 1);
				 x++) {
				cell_t *c = &grid[(size_t)y * gw + x];
				if (c->top != NONE && uq - c->top > 1300) c->under = c->top; // a crossing, not a neighbour
				c->top = uq;
				c->shade = (int8_t)lroundf(shade * 127.0f);
			}
		}
	}
	// The i's dot, written the moment the i is.
	uint16_t dq = (uint16_t)lroundf(dot_u * 65534.0f);
	for (int y = 0; y < gh; y++) {
		for (int x = 0; x < gw; x++) {
			float px = ((float)x + 0.5f) / SS + (float)m->x, py = ((float)y + 0.5f) / SS + (float)m->y;
			float ddx = (px - (ox + DOT.x * k)) / k, ddy = (py - (oy - DOT.y * k)) / k;
			float r = fabsf(ddx * 0.8f + ddy * 0.6f) + fabsf(-ddx * 0.6f + ddy * 0.8f);
			if (r < 7.0f) grid[(size_t)y * gw + x] = (cell_t){dq, NONE, 90};
		}
	}

	// Down to pixels: three finished colours each, and the two thresholds.
	for (int py = 0; py < m->h; py++) {
		for (int px = 0; px < m->w; px++) {
			col g = {0, 0, 0}, wr = {0, 0, 0}, md = {0, 0, 0};
			int top = -1, under = -1;
			for (int sy = 0; sy < SS; sy++) {
				for (int sx = 0; sx < SS; sx++) {
					const cell_t *c = &grid[(size_t)(py * SS + sy) * gw + px * SS + sx];
					if (c->top != NONE && c->top > top) top = c->top;
					if (c->under != NONE && c->under > under) under = c->under;
				}
			}
			for (int sy = 0; sy < SS; sy++) {
				for (int sx = 0; sx < SS; sx++) {
					const cell_t *c = &grid[(size_t)(py * SS + sy) * gw + px * SS + sx];
					col cloth = c->top != NONE ? cloth_colour((float)c->shade / 127.0f, deep, base, hi) : bg;
					col gc = c->top != NONE ? ghost : bg;
					// At "mid" the pixel's upper stroke is still a ghost and the
					// stroke it crosses is written.
					col mc = c->top == NONE ? bg : (c->under != NONE ? cmix(deep, base, 0.85f) : ghost);
					g.r += gc.r, g.g += gc.g, g.b += gc.b;
					wr.r += cloth.r, wr.g += cloth.g, wr.b += cloth.b;
					md.r += mc.r, md.g += mc.g, md.b += mc.b;
				}
			}
			float inv = 1.0f / (SS * SS);
			g = (col){g.r * inv, g.g * inv, g.b * inv};
			wr = (col){wr.r * inv, wr.g * inv, wr.b * inv};
			md = (col){md.r * inv, md.g * inv, md.b * inv};
			// The model name, the same in every state.
			if (label) {
				int lx = px + m->x - label_x, ly = py + m->y - label_y;
				if (lx >= 0 && lx < label->w && ly >= 0 && ly < label->h) {
					float a = (float)label->alpha[ly * label->w + lx] / 255.0f;
					g = cmix(g, label_col, a);
					wr = cmix(wr, label_col, a);
					md = cmix(md, label_col, a);
				}
			}
			size_t i = (size_t)py * m->w + px;
			m->ghost[i * 3] = (uint8_t)lroundf(clampf(g.r, 0, 1) * 255.0f);
			m->ghost[i * 3 + 1] = (uint8_t)lroundf(clampf(g.g, 0, 1) * 255.0f);
			m->ghost[i * 3 + 2] = (uint8_t)lroundf(clampf(g.b, 0, 1) * 255.0f);
			m->written[i] = to565(wr);
			m->mid[i] = to565(md);
			m->top[i] = top < 0 ? NONE : (uint16_t)top;
			m->under[i] = under < 0 ? NONE : (uint16_t)under;
		}
	}
	free(grid);
	free(s);
	free(len);
	return m;
}

void bootmark_destroy(bootmark_t *m) {
	if (!m) return;
	free(m->ghost);
	free(m->written);
	free(m->mid);
	free(m->top);
	free(m->under);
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

// Straight truncation to RGB565, as LVGL and the splash fill the rest of the
// screen, so the rectangle's edge never shows.
static inline uint16_t ghost565(const uint8_t *g) {
	return (uint16_t)(((g[0] & 0xF8) << 8) | ((g[1] & 0xFC) << 3) | (g[2] >> 3));
}

static void render(const bootmark_t *m, float progress, uint16_t *dst, int stride, bool turned) {
	int p = progress <= 0.0f ? -1 : (progress >= 1.0f ? 65534 : (int)(progress * 65534.0f));
	for (int y = 0; y < m->h; y++) {
		uint16_t *row = turned ? dst + (size_t)(m->h - 1 - y) * stride + (m->w - 1) : dst + (size_t)y * stride;
		int step = turned ? -1 : 1;
		size_t i = (size_t)y * m->w;
		for (int x = 0; x < m->w; x++, i++, row += step) {
			uint16_t t = m->top[i];
			if (t != NONE && p >= t) {
				*row = m->written[i];
			} else if (t != NONE && m->under[i] != NONE && p >= m->under[i]) {
				*row = m->mid[i];
			} else {
				*row = ghost565(m->ghost + i * 3);
			}
		}
	}
}

void bootmark_render(const bootmark_t *m, float progress, uint16_t *dst, int stride) {
	render(m, progress, dst, stride, false);
}

void bootmark_render_rotated(const bootmark_t *m, float progress, uint16_t *dst, int stride) {
	render(m, progress, dst, stride, true);
}
