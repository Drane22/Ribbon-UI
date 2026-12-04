#include "ambient_field.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// Classic 8x8 Bayer matrix, 0..63.
static const uint8_t bayer8[8][8] = {
	{0, 32, 8, 40, 2, 34, 10, 42},	{48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
	{60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},	{51, 19, 59, 27, 49, 17, 57, 25},
	{15, 47, 7, 39, 13, 45, 5, 37},	{63, 31, 55, 23, 61, 29, 53, 21},
};

#define GLOW_LUT 1024
#define STACK_MAX_W 512
#define STACK_MAX_H 1024

// Smoothstep of t (0..65536) scaled to 0..256.
static int smooth256(int64_t t) {
	if (t <= 0) return 0;
	if (t >= 65536) return 256;
	// 3t^2 - 2t^3 in 16.16
	int64_t t2 = (t * t) >> 16;
	int64_t t3 = (t2 * t) >> 16;
	return (int)((3 * t2 - 2 * t3) >> 8);
}

// A channel in 0..65535 for a 0xRRGGBB colour.
static void split16(uint32_t rgb, int32_t out[3]) {
	out[0] = (int32_t)((rgb >> 16) & 0xFF) * 257;
	out[1] = (int32_t)((rgb >> 8) & 0xFF) * 257;
	out[2] = (int32_t)(rgb & 0xFF) * 257;
}

void ambient_field_render(uint16_t *dst, int w, int h, int stride_px, const ambient_field_spec_t *s) {
	if (!dst || !s || w <= 0 || h <= 0) return;

	int32_t L[3], R[3], G[3], F[3];
	split16(s->left, L);
	split16(s->right, R);
	split16(s->glow, G);
	split16(s->floor, F);

	// Per-column wash position and glow distance, per-row fade and glow distance.
	// Stack-allocated for all device panel sizes (<= 512 x 1024) to avoid five
	// heap allocations on every palette transition frame.
	uint16_t hx_buf[STACK_MAX_W];
	uint32_t gx_buf[STACK_MAX_W];
	uint16_t vy_buf[STACK_MAX_H];
	uint32_t gy_buf[STACK_MAX_H];
	int32_t base_buf[3 * STACK_MAX_W];

	bool heap = (w > STACK_MAX_W || h > STACK_MAX_H);
	uint16_t *hx = heap ? malloc(sizeof(uint16_t) * (size_t)w) : hx_buf;
	uint32_t *gx = heap ? malloc(sizeof(uint32_t) * (size_t)w) : gx_buf;
	uint16_t *vy = heap ? malloc(sizeof(uint16_t) * (size_t)h) : vy_buf;
	uint32_t *gy = heap ? malloc(sizeof(uint32_t) * (size_t)h) : gy_buf;
	int32_t *base = heap ? malloc(sizeof(int32_t) * 3 * (size_t)w) : base_buf;
	uint16_t glow_w[GLOW_LUT + 1];
	if (!hx || !gx || !vy || !gy || !base) {
		if (heap) {
			free(base), free(hx), free(gx), free(vy), free(gy);
		}
		return;
	}

	bool glow_on = s->glow_strength && s->glow_r > 0;
	int64_t r2 = (int64_t)s->glow_r * s->glow_r;
	if (!r2) r2 = 1;
	for (int x = 0; x < w; x++) {
		hx[x] = (uint16_t)(w > 1 ? smooth256((int64_t)x * 65536 / (w - 1)) : 0);
		int64_t dx = x - s->glow_cx;
		int64_t q = dx * dx * GLOW_LUT / r2;
		gx[x] = q > GLOW_LUT ? GLOW_LUT + 1 : (uint32_t)q;
	}
	int from = (int)((int64_t)s->fade_from * h / 1000);
	int to = (int)((int64_t)s->fade_to * h / 1000);
	if (to <= from) to = from + 1;
	for (int y = 0; y < h; y++) {
		vy[y] = (uint16_t)smooth256((int64_t)(y - from) * 65536 / (to - from));
		int64_t dy = y - s->glow_cy;
		int64_t q = dy * dy * GLOW_LUT / r2;
		gy[y] = q > GLOW_LUT ? GLOW_LUT + 1 : (uint32_t)q;
	}
	for (int i = 0; i <= GLOW_LUT; i++) {
		// (1 - u)^2 with u = d^2 / r^2: soft shoulder, no edge.
		int32_t inv = GLOW_LUT - i;
		glow_w[i] = (uint16_t)((int64_t)inv * inv * s->glow_strength / ((int64_t)GLOW_LUT * GLOW_LUT));
	}

	// Threshold for each Bayer cell, in 16.16 units of one quantisation step.
	int32_t dith[64];
	for (int i = 0; i < 64; i++) dith[i] = (2 * i + 1) * 512;

	// The wash depends only on the column.
	for (int x = 0; x < w; x++) {
		for (int k = 0; k < 3; k++) base[3 * x + k] = L[k] + (((R[k] - L[k]) * (int32_t)hx[x]) >> 8);
	}

	// Every mix below moves a channel towards another in-range value by at most
	// the whole distance, so no channel leaves 0..65535 and none needs a clamp.
	for (int y = 0; y < h; y++) {
		uint16_t *row = dst + (size_t)y * stride_px;
		const uint8_t *bay = bayer8[y & 7];
		const int32_t v = vy[y];
		const uint32_t gyy = gy[y];
		const bool row_glow = glow_on && gyy < GLOW_LUT;
		const int32_t *b = base;
		for (int x = 0; x < w; x++, b += 3) {
			int32_t r = b[0], g = b[1], bl = b[2];
			if (row_glow) {
				uint32_t idx = gx[x] + gyy;
				if (idx < GLOW_LUT) {
					int32_t gw = glow_w[idx];
					r += ((G[0] - r) * gw) >> 8;
					g += ((G[1] - g) * gw) >> 8;
					bl += ((G[2] - bl) * gw) >> 8;
				}
			}
			if (v) {
				r += ((F[0] - r) * v) >> 8;
				g += ((F[1] - g) * v) >> 8;
				bl += ((F[2] - bl) * v) >> 8;
			}
			uint32_t d = (uint32_t)dith[bay[x & 7]];
			uint32_t r5 = ((uint32_t)r * 31 + d) >> 16;
			uint32_t g6 = ((uint32_t)g * 63 + d) >> 16;
			uint32_t b5 = ((uint32_t)bl * 31 + d) >> 16;
			row[x] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);
		}
	}

	if (heap) {
		free(base);
		free(hx);
		free(gx);
		free(vy);
		free(gy);
	}
}
