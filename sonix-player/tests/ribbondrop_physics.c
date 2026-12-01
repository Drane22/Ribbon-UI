// Run with make test-ribbondrop_physics: Ribbon Drop's world, without LVGL.
#include <assert.h>
#include <stdio.h>
#include <time.h>

#include "src/gui/arcade/game_ribbondrop.c"

// The renderer, driven without the shell: it only asks for these three.
static arcade_fb_t test_fb;
arcade_fb_t *arcade_shell_fb(arcade_shell_t *s) {
	(void)s;
	return &test_fb;
}
float arcade_shell_music_pulse(const arcade_shell_t *s) {
	(void)s;
	return 0.0f;
}
arcade_state_t arcade_shell_state(const arcade_shell_t *s) {
	(void)s;
	return ARCADE_ST_PLAYING;
}

static void settle(rd_world_t *w, float secs) {
	for (int i = 0; i < (int)(secs * 30.0f) && !w->asleep && !w->over; i++) rd_step(w, 1.0f / 30.0f, NULL);
}

static void assert_sane(const rd_world_t *w) {
	for (int i = 0; i < w->count; i++) {
		float r = rd_r(w->tier[i]);
		assert(isfinite(w->x[i]) && isfinite(w->y[i]) && isfinite(w->vx[i]) && isfinite(w->vy[i]));
		assert(w->x[i] >= RD_LEFT + r - 0.5f && w->x[i] <= RD_RIGHT - r + 0.5f);
		assert(w->y[i] <= RD_FLOOR_Y - r + 0.5f);
		assert(w->tier[i] < RD_TIERS);
	}
}

static void test_merge(void) {
	rd_world_t w;
	rd_new(&w, 1);
	w.cur = 2;
	w.next = 2;
	assert(rd_drop(&w, 120));
	settle(&w, 3);
	w.cooldown = 0;
	assert(w.cur == 2 && rd_drop(&w, 121));
	settle(&w, 4);
	assert(w.count == 1 && w.tier[0] == 3 && w.score == rd_merge_points(3) && w.meter == 1);
	assert(w.asleep && w.y[0] > RD_FLOOR_Y - rd_r(3) - 1.0f);
	assert_sane(&w);
}

static void test_bounce(void) {
	// Dropped from rest into an empty jar, a jelly lands, springs back up a
	// visible distance, wobbles, and is asleep within a few seconds.
	rd_world_t w;
	rd_new(&w, 9);
	w.cur = 3;
	assert(rd_drop(&w, 120) && w.vy[0] == 0.0f);
	float floor_y = RD_FLOOR_Y - rd_r(3), peak = floor_y, max_sq = 0.0f;
	bool landed = false;
	for (int f = 0; f < 90 && !w.asleep; f++) {
		rd_step(&w, 1.0f / 30.0f, NULL);
		if (w.vy[0] < 0.0f) landed = true; // on its way back up
		if (landed && w.y[0] < peak) peak = w.y[0];
		if (w.sq[0] > max_sq) max_sq = w.sq[0];
	}
	assert(landed && floor_y - peak > 30.0f); // a real rebound, not a thud
	assert(max_sq > 0.08f);					  // and a squash on impact
	assert(w.asleep && w.calm[0] >= RD_CALM_SECS);
}

static void test_cooldown_and_bounds(void) {
	rd_world_t w;
	rd_new(&w, 2);
	assert(rd_drop(&w, -50));		// clamped against the left wall
	assert(!rd_drop(&w, 120));		// too soon
	assert(w.x[0] == RD_LEFT + rd_r(w.tier[0]));
	settle(&w, 3);
	assert(w.asleep && !w.over);
}

static void test_long_run_and_overflow(void) {
	// Random drops until the vessel overflows: nothing escapes, nothing goes
	// NaN, and the run ends by the overflow rule, not by running out of slots.
	rd_world_t w;
	rd_new(&w, 77);
	uint32_t r = 12345;
	int drops = 0;
	double worst_ms = 0.0;
	int attempts = 0;
	while (!w.over && attempts++ < 3000) {
		r = r * 1103515245u + 12345u;
		float x = RD_LEFT + (float)(r % 200u);
		w.cooldown = 0;
		if (rd_drop(&w, x)) drops++;
		for (int f = 0; f < 12 && !w.over; f++) {
			struct timespec a, b;
			clock_gettime(CLOCK_MONOTONIC, &a);
			rd_step(&w, 1.0f / 30.0f, NULL);
			clock_gettime(CLOCK_MONOTONIC, &b);
			double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
			if (ms > worst_ms) worst_ms = ms;
			assert_sane(&w);
		}
		assert(w.count <= RD_MAX_ORBS);
	}
	assert(w.over); // always ends: by overflow, or a full vessel -- never stuck
	printf("Ribbon Drop: %d drops to overflow, score %d, top tier %d, worst host frame %.3f ms\n", drops, w.score,
		   w.best_tier, worst_ms);
}

static void test_nudge(void) {
	rd_world_t w;
	rd_new(&w, 3);
	rd_drop(&w, 100);
	settle(&w, 3);
	assert(!rd_nudge(&w)); // meter empty
	w.meter = RD_NUDGE_FULL;
	assert(rd_nudge(&w) && w.meter == 0 && !w.asleep && w.vy[0] < 0);
	settle(&w, 4);
	assert(w.asleep);
}

static void test_checkpoint(void) {
	rd_world_t w, back;
	rd_new(&w, 0xABCDEF);
	for (int i = 0; i < RD_MAX_ORBS; i++) {
		w.x[i] = 20.0f + (float)(i * 5 % 200);
		w.y[i] = 100.0f + (float)(i * 7 % 260);
		w.tier[i] = (uint8_t)(i % RD_TIERS);
	}
	w.count = RD_MAX_ORBS;
	w.score = 98765;
	w.meter = 7;
	char meta[64], b0[128], b1[128];
	assert(rd_format(&w, meta, sizeof(meta), b0, sizeof(b0), b1, sizeof(b1)));
	assert(strlen(meta) < 120 && strlen(b0) < 120 && strlen(b1) < 120);
	assert(rd_parse(&back, meta, b0, b1));
	assert(back.count == RD_MAX_ORBS && back.score == 98765 && back.meter == 7 && back.rng == w.rng);
	for (int i = 0; i < RD_MAX_ORBS; i++) {
		assert(fabsf(back.x[i] - w.x[i]) <= 1.01f && fabsf(back.y[i] - w.y[i]) <= 1.01f && back.tier[i] == w.tier[i]);
	}
	char bad[128];
	snprintf(bad, sizeof(bad), "%s", b0);
	bad[5] = '*';
	assert(!rd_parse(&back, meta, bad, b1));
	assert(!rd_parse(&back, meta, b0, "v1:"));	 // too few orbs
	assert(!rd_parse(&back, "v1:1,0,0,0,0,0", "v1:", "v1:")); // rng 0
	assert(rd_parse(&back, "v1:0,9,1,2,0,0", "v1:", "v1:") && back.count == 0);
}

static void test_partial_redraw_matches_full(int height) {
	// Only the rows that changed are recomposed each frame. Whatever that
	// leaves on screen must be exactly what a full redraw would draw: no
	// ghosts, no seams where a band meets the rows it skipped.
	test_fb.w = 480;
	test_fb.h = height;
	test_fb.pixels = calloc((size_t)480 * height, sizeof(uint16_t));
	uint16_t *partial = malloc((size_t)480 * height * sizeof(uint16_t));
	assert(test_fb.pixels && partial);
	rd_ctx_t *ctx = &g_rd;
	ensure_caches(ctx);
	assert(ctx->bg && ctx->sprite_mem);
	rd_new(&ctx->w, 4321);
	reset_ui_state(ctx);
	uint32_t r = 7;
	int checks = 0;
	for (int f = 0; f < 1500 && !ctx->w.over; f++) {
		r = r * 1103515245u + 12345u;
		if (f % 14 == 0) {
			ctx->w.cooldown = 0;
			rd_drop(&ctx->w, RD_LEFT + (float)(r % 200u));
		}
		ctx->dragging = f % 14 > 7;
		if (ctx->dragging) ctx->cursor_x += (float)((int)(r >> 8) % 21 - 10);
		rd_events_t ev;
		rd_step(&ctx->w, 1.0f / 30.0f, &ev);
		if (ev.merges) arcade_particles_spawn_burst(&ctx->sparks, ctx->ox + ev.mx * ctx->k, ctx->oy + ev.my * ctx->k,
													 8, 60, 300, 400, 5, 0.5f, 0xFFFF, (uint8_t)(f & 1));
		arcade_particles_update(&ctx->sparks, 1.0f / 30.0f);
		rd_on_render(NULL, ctx, false);
		if (f % 20 == 0) {
			memcpy(partial, test_fb.pixels, (size_t)480 * height * sizeof(uint16_t));
			rd_on_render(NULL, ctx, true);
			assert(memcmp(partial, test_fb.pixels, (size_t)480 * height * sizeof(uint16_t)) == 0);
			checks++;
		}
	}
	assert(checks > 20);
	free_caches(ctx);
	free(partial);
	free(test_fb.pixels);
	test_fb.pixels = NULL;
}

int main(void) {
	test_merge();
	test_bounce();
	test_cooldown_and_bounds();
	test_nudge();
	test_checkpoint();
	test_long_run_and_overflow();
	test_partial_redraw_matches_full(800);
	test_partial_redraw_matches_full(720);
	puts("Ribbon Drop merges, bounce, bounds, nudge, overflow, checkpoints and partial redraws passed.");
	return 0;
}
