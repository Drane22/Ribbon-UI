#include "powermenu.h"

#include <stdint.h>
#include <stdlib.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/bootmark.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"

// ---------------------------------------------------------------------------
// The menu
//
// On the system layer, not the top one: it has to come up over whatever is
// there, and the wake raises the screensaver to the front of the top layer.
// ---------------------------------------------------------------------------

#define CARD_W 380
#define DISC 104
#define SLIDE_PX 28
#define SLIDE_MS 180

#define COLOR_OFF lv_color_make(224, 27, 36)

static gui_config_t *config;
static lv_obj_t *veil;
static lv_obj_t *card;
static lv_obj_t *restart_disc;

bool powermenu_visible(void) { return veil && !lv_obj_is_hidden(veil); }

static void slide_cb(void *var, int32_t v) { lv_obj_set_style_translate_y(var, v, 0); }

void powermenu_close(void) {
	if (!powermenu_visible()) {
		return;
	}
	lv_anim_delete(card, slide_cb);
	lv_obj_set_hidden(veil, true);
}

static void veil_clicked_cb(lv_event_t *e) {
	(void)e;
	powermenu_close();
}

static void choice_cb(lv_event_t *e) { powermenu_goodbye(lv_event_get_user_data(e) != NULL); }

// A round button with its name underneath. The whole column takes the tap.
static lv_obj_t *add_choice(const lv_image_dsc_t *glyph, const char *key, bool restart) {
	lv_obj_t *column = lv_obj_create(card);
	lv_obj_set_height(column, LV_SIZE_CONTENT);
	lv_obj_set_flex_grow(column, 1);
	lv_obj_set_style_bg_opa(column, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(column, 0, 0);
	lv_obj_set_style_pad_all(column, 0, 0);
	lv_obj_set_style_pad_row(column, 14, 0);
	lv_obj_set_scrollable(column, false);
	lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_clickable(column, true);
	lv_obj_add_event_cb(column, choice_cb, LV_EVENT_CLICKED, restart ? (void *)1 : NULL);

	lv_obj_t *disc = lv_obj_create(column);
	lv_obj_set_size(disc, DISC, DISC);
	lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(disc, 0, 0);
	lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(disc, false);
	lv_obj_set_clickable(disc, false);

	lv_obj_t *icon = lv_image_create(disc);
	lv_image_set_src(icon, glyph);
	lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
	if (restart) {
		lv_obj_add_style(icon, &theme_style_accent_ink, 0);
	} else {
		lv_obj_set_style_image_recolor(icon, lv_color_white(), 0);
	}
	lv_obj_center(icon);

	lv_obj_t *label = lv_label_create(column);
	lv_label_set_text(label, tr(key));
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(label, &theme_style_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_22, 0);
	return disc;
}

static void refresh_theme(void) {
	if (restart_disc) {
		lv_obj_set_style_bg_color(restart_disc, theme()->accent, 0);
	}
}

void powermenu_init(gui_config_t *cfg) {
	if (veil) {
		return;
	}
	config = cfg;

	veil = lv_obj_create(lv_layer_sys());
	lv_obj_set_size(veil, lv_pct(100), lv_pct(100));
	lv_obj_set_pos(veil, 0, 0);
	lv_obj_set_style_bg_color(veil, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(veil, LV_OPA_60, 0);
	lv_obj_set_style_border_width(veil, 0, 0);
	lv_obj_set_style_radius(veil, 0, 0);
	lv_obj_set_style_pad_all(veil, 0, 0);
	lv_obj_set_scrollable(veil, false);
	lv_obj_set_hidden(veil, true);
	lv_obj_add_event_cb(veil, veil_clicked_cb, LV_EVENT_CLICKED, NULL);

	card = lv_obj_create(veil);
	lv_obj_set_width(card, LV_MIN(CARD_W, cfg->screen_width - 40));
	lv_obj_set_height(card, LV_SIZE_CONTENT);
	lv_obj_center(card);
	lv_obj_add_style(card, &theme_style_card, 0);
	lv_obj_set_style_radius(card, 28, 0);
	lv_obj_set_style_border_width(card, 0, 0);
	lv_obj_set_style_shadow_width(card, 0, 0);
	lv_obj_set_style_pad_hor(card, 20, 0);
	lv_obj_set_style_pad_ver(card, 32, 0);
	lv_obj_set_style_pad_column(card, 12, 0);
	lv_obj_set_scrollable(card, false);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);

	lv_obj_set_style_bg_color(add_choice(&icon_power_off, "system_power_off", false), COLOR_OFF, 0);
	restart_disc = add_choice(&icon_reboot, "system_restart", true);

	refresh_theme();
	theme_register_refresh(refresh_theme);
}

// ---------------------------------------------------------------------------
// The goodbye
// ---------------------------------------------------------------------------

#define FRAME_MS 33
#define FADE_IN_S 0.25f
#define HOLD_S 0.20f
#define REWIND_S 0.90f
#define REST_S 0.15f
#define STILL_S 0.60f // reduced motion: the unlit mark and the words, no movement

static bool leaving;
static bool leaving_restart;
static bool still;
static lv_obj_t *cover;
static lv_obj_t *words;
static bootmark_t *mark;
static uint16_t *pixels;
static lv_image_dsc_t dsc;
static int mark_x, mark_y, mark_w, mark_h;
static uint32_t started;
static float drawn = -1.0f;

static void draw_mark(float progress) {
	if (progress == drawn) {
		return;
	}
	drawn = progress;
	bootmark_render(mark, progress, pixels + (size_t)mark_y * dsc.header.w + mark_x, (int)dsc.header.w);
	lv_area_t a;
	lv_obj_get_coords(cover, &a);
	a.x1 += mark_x;
	a.y1 += mark_y;
	a.x2 = a.x1 + mark_w - 1;
	a.y2 = a.y1 + mark_h - 1;
	lv_obj_invalidate_area(cover, &a);
}

static void leave(void) {
	if (leaving_restart) {
		power_restart();
	} else {
		power_shutdown();
	}
}

static void goodbye_tick_cb(lv_timer_t *timer) {
	float t = (float)lv_tick_elaps(started) / 1000.0f;
	if (still) {
		if (t < STILL_S) {
			return;
		}
	} else if (t < FADE_IN_S) {
		lv_obj_set_style_image_opa(cover, (lv_opa_t)(255.0f * t / FADE_IN_S), 0);
		return;
	} else if (t < FADE_IN_S + HOLD_S + REWIND_S + REST_S) {
		if (lv_obj_get_style_image_opa(cover, 0) != LV_OPA_COVER) {
			lv_obj_set_style_image_opa(cover, LV_OPA_COVER, 0);
			lv_obj_set_hidden(words, false);
		}
		float k = (t - FADE_IN_S - HOLD_S) / REWIND_S;
		k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
		draw_mark(1.0f - k * k * (3.0f - 2.0f * k));
		return;
	} else if (drawn != 0.0f) {
		// A slow frame can jump over the last of the rewind: the unlit mark is
		// drawn, and is on the panel before the next tick.
		draw_mark(0.0f);
		return;
	}
	lv_timer_delete(timer);
	leave();
}

static bool goodbye_build(void) {
	const int32_t w = config->screen_width, h = config->screen_height;
	mark = bootmark_create(w, h, theme_is_dark(), theme_get_accent());
	pixels = malloc(sizeof(*pixels) * (size_t)w * (size_t)h);
	if (!mark || !pixels) {
		bootmark_destroy(mark);
		free(pixels);
		mark = NULL;
		pixels = NULL;
		return false;
	}
	bootmark_rect(mark, &mark_x, &mark_y, &mark_w, &mark_h);
	uint16_t bg = bootmark_background565(mark);
	for (size_t i = 0; i < (size_t)w * (size_t)h; i++) {
		pixels[i] = bg;
	}

	dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	dsc.header.cf = LV_COLOR_FORMAT_RGB565;
	dsc.header.w = (uint32_t)w;
	dsc.header.h = (uint32_t)h;
	dsc.header.stride = (uint32_t)w * 2u;
	dsc.data_size = (uint32_t)w * (uint32_t)h * 2u;
	dsc.data = (const uint8_t *)pixels;

	// Clickable, so that nothing underneath can be pressed on the way out.
	cover = lv_image_create(lv_layer_sys());
	lv_image_set_src(cover, &dsc);
	lv_obj_set_pos(cover, 0, 0);
	lv_obj_set_clickable(cover, true);

	words = lv_label_create(cover);
	lv_label_set_text(words, tr(leaving_restart ? "system_restarting" : "system_powering_off"));
	lv_obj_set_style_text_font(words, &font_ui_24, 0);
	lv_obj_set_style_text_color(words, theme()->text_secondary, 0);
	lv_obj_align(words, LV_ALIGN_TOP_MID, 0, h * 3 / 4);
	return true;
}

void powermenu_goodbye(bool restart) {
	if (leaving) {
		return;
	}
	leaving = true;
	leaving_restart = restart;
	powermenu_close();

	// With the panel dark there is nobody to say it to, and without the memory
	// for the picture (750 KB) the power still has to go.
	if (!config || !power_screen_is_on() || !goodbye_build()) {
		leave();
		return;
	}

	power_hold_screen_on(true);
	still = theme_reduced_motion();
	draw_mark(still ? 0.0f : 1.0f);
	if (!still) {
		lv_obj_set_style_image_opa(cover, LV_OPA_TRANSP, 0);
		lv_obj_set_hidden(words, true);
	}
	started = lv_tick_get();
	lv_timer_create(goodbye_tick_cb, FRAME_MS, NULL);
}

void powermenu_show(void) {
	if (!veil || leaving || powermenu_visible()) {
		return;
	}
	lv_obj_set_hidden(veil, false);
	lv_obj_move_foreground(veil);

	// The veil is there at once and only the card moves: a full-screen fade is
	// more than this CPU can draw smoothly.
	if (theme_reduced_motion()) {
		lv_obj_set_style_translate_y(card, 0, 0);
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, card);
	lv_anim_set_exec_cb(&a, slide_cb);
	lv_anim_set_values(&a, SLIDE_PX, 0);
	lv_anim_set_duration(&a, SLIDE_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);
}
