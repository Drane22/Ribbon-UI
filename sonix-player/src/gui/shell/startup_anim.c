#include "startup_anim.h"

#include <stdlib.h>

#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#include "src/gui/shell/bootmark.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/device/bootlogo.h"
#include "src/system/device/bootsplash.h"

// The last stretch of the start-up mark (bootmark.h), in LVGL.
//
// On the device the boot splash has been lighting the dots into the
// framebuffer in step with the real start-up, and hands over how far it got;
// on the host, where start-up takes a moment, this starts from the ghost --
// the boot logo. Either way the rest of the dots light at an even pace, the
// finished mark blinks twice, holds for a beat, and the overlay dissolves
// into Home, which is already built underneath it.

#define FRAME_MS 33
#define WRITE_S 1.6f // the whole word, at the pen's pace
#define BLINK_S 0.48f // two blinks: off, on, off, on
#define HOLD_S 0.35f  // the finished mark, still, after the blinks
#define FADE_S 0.45f

static lv_obj_t *image; // the whole screen: background and mark, one picture
static lv_timer_t *timer;
static bootmark_t *mark;
static lv_image_dsc_t dsc;
static uint16_t *pixels;
static int mark_x, mark_y, mark_w, mark_h;
static uint32_t start_tick;
static float p_start, write_s;
static bool complete;
static bool motion_ok; // no blinking with reduced motion
static float last_level;
static bool played_this_boot;

bool startup_anim_enabled(void) { return config_get_int("ui", "startup_animation", 1) != 0; }

void startup_anim_set_enabled(bool enabled) {
	config_set_int("ui", "startup_animation", enabled);
	config_save();
}

static void finish(void) {
	if (timer) lv_timer_delete(timer);
	timer = NULL;
	if (image) lv_obj_delete(image);
	image = NULL;
	if (pixels) {
		lv_image_cache_drop(&dsc);
		free(pixels);
	}
	pixels = NULL;
	bootmark_destroy(mark);
	mark = NULL;
}

static float ease_in_out(float x) { return x < 0.5f ? 2.0f * x * x : 1.0f - 2.0f * (1.0f - x) * (1.0f - x); }

// Draws the mark at `progress` into the screen-sized picture, and has LVGL
// redraw only the mark's rectangle.
static void draw(float progress) {
	bootmark_render(mark, progress, pixels + (size_t)mark_y * dsc.header.w + mark_x, (int)dsc.header.w);
	lv_area_t a;
	lv_obj_get_coords(image, &a);
	a.x1 += mark_x;
	a.y1 += mark_y;
	a.x2 = a.x1 + mark_w - 1;
	a.y2 = a.y1 + mark_h - 1;
	lv_obj_invalidate_area(image, &a);
}

static void draw_blink(float level) {
	bootmark_render_blink(mark, level, pixels + (size_t)mark_y * dsc.header.w + mark_x, (int)dsc.header.w);
	lv_area_t a;
	lv_obj_get_coords(image, &a);
	a.x1 += mark_x;
	a.y1 += mark_y;
	a.x2 = a.x1 + mark_w - 1;
	a.y2 = a.y1 + mark_h - 1;
	lv_obj_invalidate_area(image, &a);
}

// The blink at `s` seconds into it: a quick dip and back, twice.
static float blink_level(float s) {
	const float q = BLINK_S / 4.0f;
	int phase = (int)(s / q);
	return (phase == 0 || phase == 2) ? 0.12f : 1.0f;
}

static void tick_cb(lv_timer_t *t) {
	(void)t;
	float here = (float)lv_tick_elaps(start_tick) / 1000.0f;
	if (here <= write_s) {
		// The last of the word, the pen easing off as it reaches the tail.
		float k = write_s > 0 ? here / write_s : 1.0f;
		float e = 1.0f - (1.0f - k) * (1.0f - k);
		draw(p_start + (1.0f - p_start) * e);
		return;
	}
	if (here < write_s + BLINK_S && motion_ok) {
		float level = blink_level(here - write_s);
		if (level != last_level) {
			draw_blink(level);
			last_level = level;
		}
		return;
	}
	float fade_at = write_s + (motion_ok ? BLINK_S : 0.0f) + HOLD_S;
	if (!complete) {
		// Once, not every frame: the finished mark does not change.
		draw(1.0f);
		complete = true;
	}
	if (here < fade_at) return;
	float k = (here - fade_at) / FADE_S;
	if (k >= 1.0f) {
		finish();
		return;
	}
	// The veil over Home thins out, the mark with it: one picture, so one
	// opacity for all of it and no seam where the mark's rectangle ends.
	lv_obj_set_style_image_opa(image, (lv_opa_t)(255.0f * (1.0f - ease_in_out(k))), 0);
}

void startup_anim_start(const gui_config_t *cfg, float splash_reached) {
	if (played_this_boot || !startup_anim_enabled()) return;
	played_this_boot = true;
	// A custom boot logo is a picture of the user's: no ribbon to continue.
	if (bootlogo_has_custom()) return;

	mark = bootsplash_take_mark();
	if (!mark) mark = bootmark_create(cfg->screen_width, cfg->screen_height, theme_is_dark(), theme_get_accent());
	if (!mark) return;
	bootmark_rect(mark, &mark_x, &mark_y, &mark_w, &mark_h);
	const int32_t sw = cfg->screen_width, sh = cfg->screen_height;
	// The whole screen as one picture -- about 750 KB for a second. Two
	// objects (a background and the mark over it) fade unevenly where they
	// meet, and the mark's rectangle shows through the dissolve.
	pixels = malloc(sizeof(uint16_t) * (size_t)sw * (size_t)sh);
	if (!pixels) {
		finish();
		return;
	}
	uint16_t bg = bootmark_background565(mark);
	for (size_t i = 0; i < (size_t)sw * sh; i++) pixels[i] = bg;

	complete = false;
	motion_ok = !theme_reduced_motion();
	last_level = -1.0f;
	p_start = splash_reached > 0.0f ? (splash_reached < 1.0f ? splash_reached : 1.0f) : 0.0f;
	write_s = WRITE_S * (1.0f - p_start);
	if (write_s < 0.25f) write_s = 0.25f; // even the last letter is written, not snapped in

	dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	dsc.header.cf = LV_COLOR_FORMAT_RGB565;
	dsc.header.w = (uint32_t)sw;
	dsc.header.h = (uint32_t)sh;
	dsc.header.stride = (uint32_t)sw * 2u;
	dsc.data_size = (uint32_t)sw * (uint32_t)sh * 2u;
	dsc.data = (const uint8_t *)pixels;
	image = lv_image_create(lv_layer_sys());
	lv_image_set_src(image, &dsc);
	lv_obj_set_pos(image, 0, 0);
	draw(p_start);

	start_tick = lv_tick_get();
	timer = lv_timer_create(tick_cb, FRAME_MS, NULL);
}
