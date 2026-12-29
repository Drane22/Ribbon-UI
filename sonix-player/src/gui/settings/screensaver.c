#include "screensaver.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "lvgl/lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/coverloader.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/clocklabel.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/quickpanel.h"
#include "src/gui/shell/scrolltext.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/clock.h"
#include "src/system/device/power.h"
#include "src/system/device/screensaverpics.h"
#include "src/system/device/system.h"
#include "src/system/playback/device_state.h"

// Movement that turns a press into a drag, fast-flick thresholds matching the
// control centre, and how long the slide that follows the release lasts.
#define DRAG_ENGAGE_PX 8
#define FLICK_MIN_PX 36
#define FLICK_SPEED_PX_S 320
#define DISMISS_ANIM_MS 170

static lv_obj_t *saver;				// full screen on the top layer
static lv_obj_t *bg_img;			// blurred album cover (or dark wallpaper fallback)
static lv_obj_t *cover_box;			// full-screen photo frame for SCREENSAVER_SOURCE_IMAGES
static lv_obj_t *cover_img;			// folder photo inside cover_box
static lv_obj_t *cover_placeholder; // wallpaper fallback for an empty Screensaver folder
static lv_obj_t *sleeve_frame;		// rounded album sleeve frame in Album mode
static lv_obj_t *sleeve_img;		// crisp borrowed sleeve inside sleeve_frame
static lv_obj_t *sleeve_fallback;	// record glyph when playing a track without cover art
static lv_obj_t *info_strip;		// bottom track-credits block
static lv_obj_t *album_rule;
static lv_obj_t *title_label;
static lv_obj_t *artist_label;
static lv_obj_t *clock_label;
static lv_obj_t *chevron_box;
static lv_timer_t *clock_timer;

static bool enabled;
static bool desk_clock;
static int screen_w, screen_h;

// Cached darkened + blurred album cover backdrop for Album lockscreen and Desk
// Clock. Rebuilt only when the playing cover changes, and freed as soon as the
// lockscreen is dismissed.
static cover_image_t blur_bg;
static uint64_t blur_bg_id;
static const void *blur_bg_src;

// Desk clock layout (shown on external power when desk_clock is enabled).
static bool desk_mode;
static lv_obj_t *desk_col;
static lv_obj_t *desk_status_icon, *desk_status_label;
static lv_obj_t *desk_frame, *desk_img, *desk_img_fallback;
static lv_obj_t *desk_title, *desk_artist;
static lv_obj_t *desk_bar;
static lv_obj_t *desk_play_icon;

// Folder photo strip height.
#define DEFAULT_STRIP_H 250
#define DESK_PAD_HOR 24 // the Desk Clock column's side margins

// ---------------------------------------------------------------------------
// Pictures from the card
// ---------------------------------------------------------------------------

static screensaver_source_t source;
static cover_image_t image_pic, image_strip;
static char image_file[512];

static cover_image_t next_pic, next_strip;
static char next_file[512];
static bool next_ready;
static bool next_pending;

// Both sleeves are a fifth larger than their original fit, never closer to
// the panel's sides than `side`. The clock and the credits are placed from
// the sleeve's edges, so they move with it.
static int grown_sleeve(int base, int side) { return LV_MIN(base * 6 / 5, screen_w - 2 * side) & ~1; }

static int album_size(void) {
	int by_w = screen_w - 144;
	int by_h = (screen_h * 42) / 100;
	return grown_sleeve(LV_MIN(by_w, by_h), 36);
}

bool screensaver_is_visible(void) { return saver && !lv_obj_is_hidden(saver); }
bool screensaver_get_enabled(void) { return enabled; }
bool screensaver_desk_clock_enabled(void) { return desk_clock; }

void screensaver_keep_in_front(void) {
	if (screensaver_is_visible()) {
		lv_obj_move_foreground(saver);
	}
}

void screensaver_set_desk_clock_enabled(bool on) {
	if (on == desk_clock) {
		return;
	}
	desk_clock = on;
	config_set_bool("screen", "desk_clock", on);
	config_save();
}

screensaver_source_t screensaver_source(void) { return source; }

static void request_next(void);
static void drop_next(void);

void screensaver_set_source(screensaver_source_t chosen) {
	source = chosen == SCREENSAVER_SOURCE_IMAGES ? SCREENSAVER_SOURCE_IMAGES : SCREENSAVER_SOURCE_ALBUM;
	config_set_int("screen", "screensaver_source", (int)source);
	config_save();
	if (source == SCREENSAVER_SOURCE_IMAGES) {
		request_next();
	} else {
		drop_next();
	}
}

void screensaver_set_card_root(const char *root) { screensaverpics_set_root(root); }

bool screensaver_has_images(void) { return screensaverpics_any(screen_w, screen_h); }

static void request_next(void) {
	if (source != SCREENSAVER_SOURCE_IMAGES || next_ready || next_pending) {
		return;
	}
	char chosen[sizeof(next_file)];
	if (!screensaverpics_pick(image_file, screen_w, screen_h, chosen, sizeof(chosen))) {
		return;
	}
	snprintf(next_file, sizeof(next_file), "%s", chosen);
	next_pending = true;
	coverloader_request_screensaver(next_file, screen_w, screen_h, screen_w, DEFAULT_STRIP_H);
}

static void collect_next(void) {
	if (!next_pending) {
		return;
	}
	bool finished = false;
	cover_image_t pic = {0}, strip = {0};
	bool found = coverloader_take_screensaver(&pic, &strip, &finished);
	if (!finished) {
		return;
	}
	next_pending = false;
	if (!found) {
		next_file[0] = '\0';
		return;
	}
	cover_free(&next_pic);
	cover_free(&next_strip);
	next_pic = pic;
	next_strip = strip;
	next_ready = true;
}

static void drop_next(void) {
	if (next_pending) {
		coverloader_release_screensaver();
		next_pending = false;
	}
	cover_free(&next_pic);
	cover_free(&next_strip);
	next_ready = false;
	next_file[0] = '\0';
}

static void drop_image(void) {
	if (image_pic.pixels) {
		lv_image_cache_drop(&image_pic.dsc);
	}
	if (image_strip.pixels) {
		lv_image_cache_drop(&image_strip.dsc);
	}
	cover_free(&image_pic);
	cover_free(&image_strip);
	image_file[0] = '\0';
}

void screensaver_set_enabled(bool on) {
	enabled = on;
	config_set_bool("screen", "screensaver", on);
	config_save();
	if (!on) {
		if (screensaver_is_visible()) {
			screensaver_hide();
		} else {
			drop_next();
		}
	}
}

static bool on_external_power(void) { return read_battery_charging() || power_charging_held(); }

static bool want_desk(void) { return desk_clock && on_external_power(); }

// ---------------------------------------------------------------------------
// Blurred album backdrop & presentation
// ---------------------------------------------------------------------------

static void refresh_clock(void) { clocklabel_refresh(clock_label); }

static int desk_sleeve_size(void) { return grown_sleeve(LV_MIN(screen_w - 120, screen_h - 430), DESK_PAD_HOR); }

static void drop_blur_bg(void) {
	if (bg_img) {
		lv_image_set_src(bg_img, NULL);
		lv_obj_set_hidden(bg_img, true);
	}
	if (blur_bg.pixels) {
		lv_image_cache_drop(&blur_bg.dsc);
		cover_free(&blur_bg);
	}
	blur_bg_src = NULL;
	blur_bg_id = 0;
}

static void paint_fallback_backdrop(void) {
	if (blur_bg.pixels) {
		lv_image_set_src(bg_img, NULL);
		lv_image_cache_drop(&blur_bg.dsc);
		cover_free(&blur_bg);
	}
	blur_bg_src = NULL;
	blur_bg_id = 0;
	lv_obj_set_style_bg_color(saver, lv_color_hex(0x090C18), 0);
	lv_image_set_src(bg_img, &ribbon_midnight);
	lv_image_set_inner_align(bg_img, LV_IMAGE_ALIGN_COVER);
	lv_obj_set_style_image_opa(bg_img, LV_OPA_50, 0);
	lv_obj_set_hidden(bg_img, false);
}

static void paint_album_backdrop(const cover_image_t *entry) {
	lv_obj_set_style_bg_color(saver, lv_color_hex(0x090C18), 0);
	if (!entry || !entry->pixels) {
		paint_fallback_backdrop();
		return;
	}

	bool same_id = (entry->source_id != 0 && blur_bg_id == entry->source_id);
	bool same_ptr = (blur_bg_src != NULL && blur_bg_src == entry->pixels);
	if (blur_bg.pixels && (same_id || same_ptr)) {
		if (lv_image_get_src(bg_img) != &blur_bg.dsc) {
			lv_image_set_src(bg_img, &blur_bg.dsc);
		}
		lv_image_set_inner_align(bg_img, LV_IMAGE_ALIGN_CENTER);
		lv_obj_set_style_image_opa(bg_img, LV_OPA_COVER, 0);
		lv_obj_set_hidden(bg_img, false);
		return;
	}

	lv_image_set_src(bg_img, NULL);
	if (blur_bg.pixels) {
		lv_image_cache_drop(&blur_bg.dsc);
		cover_free(&blur_bg);
	}
	if (!cover_blur_fill_dark(entry, screen_w, screen_h, &blur_bg)) {
		paint_fallback_backdrop();
		return;
	}
	blur_bg_src = entry->pixels;
	blur_bg_id = entry->source_id;
	lv_image_cache_drop(&blur_bg.dsc);
	lv_image_set_src(bg_img, &blur_bg.dsc);
	lv_image_set_inner_align(bg_img, LV_IMAGE_ALIGN_CENTER);
	lv_obj_set_style_image_opa(bg_img, LV_OPA_COVER, 0);
	lv_obj_set_hidden(bg_img, false);
	lv_obj_invalidate(bg_img);
}

static void refresh_desk_live(const device_state_t *state) {
	const char *pct = read_battery_percent();
	int level = pct ? atoi(pct) : 0;
	char text[64];
	if (level >= 100 || power_charging_held()) {
		snprintf(text, sizeof(text), "%s", tr("deskclock_charged"));
	} else {
		snprintf(text, sizeof(text), tr("deskclock_charging"), level);
	}
	lv_label_set_text(desk_status_label, text);

	int32_t value = 0;
	if (!state->live && state->progress_total_secs > 0) {
		value = (int32_t)(state->progress_current_secs * 1000.0 / state->progress_total_secs);
	}
	lv_bar_set_value(desk_bar, LV_CLAMP(0, value, 1000), LV_ANIM_OFF);
	lv_obj_set_hidden(desk_bar, state->live || !state->current_file[0]);

	const lv_image_dsc_t *glyph = state->status == AUDIO_STATUS_PLAYING ? &icon_pause : &icon_play;
	if (lv_image_get_src(desk_play_icon) != glyph) lv_image_set_src(desk_play_icon, glyph);
}

static int fit_sleeve_frame(lv_obj_t *frame, lv_obj_t *img, const lv_image_dsc_t *cover, int max_box) {
	int cw = (int)cover->header.w;
	int ch = (int)cover->header.h;
	int longest = LV_MAX(cw, ch);
	if (longest < 1) longest = 1;
	int disp_w = LV_MAX(1, (cw * max_box + longest / 2) / longest);
	int disp_h = LV_MAX(1, (ch * max_box + longest / 2) / longest);
	int zoom = LV_MAX(1, (256 * max_box + longest / 2) / longest);

	lv_obj_set_size(frame, disp_w, disp_h);
	lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
	lv_image_set_src(img, cover);
	lv_image_set_scale(img, zoom);
	lv_obj_set_hidden(img, false);
	return disp_h;
}

static void refresh_desk(const device_state_t *state, const cover_image_t *entry) {
	paint_album_backdrop(entry);

	lv_obj_set_hidden(cover_box, true);
	lv_obj_set_hidden(sleeve_frame, true);
	lv_obj_set_hidden(info_strip, true);
	lv_obj_set_hidden(chevron_box, true);
	lv_obj_set_hidden(desk_col, false);
	if (lv_obj_get_parent(clock_label) != desk_col) {
		lv_obj_set_parent(clock_label, desk_col);
		lv_obj_move_to_index(clock_label, 0);
	}
	lv_obj_set_style_pad_top(clock_label, 0, 0);

	int size = desk_sleeve_size();
	const lv_image_dsc_t *cover = entry ? &entry->dsc : NULL;
	if (cover) {
		fit_sleeve_frame(desk_frame, desk_img, cover, size);
		lv_obj_set_hidden(desk_img_fallback, true);
	} else {
		lv_image_set_src(desk_img, NULL);
		lv_obj_set_hidden(desk_img, true);
		lv_obj_set_size(desk_frame, size, size);
		lv_obj_set_style_bg_color(desk_frame, lv_color_hex(0x121524), 0);
		lv_obj_set_style_bg_opa(desk_frame, LV_OPA_70, 0);
		lv_obj_set_hidden(desk_img_fallback, false);
		lv_obj_center(desk_img_fallback);
	}

	if (state->live) {
		scrolltext_set(desk_title, state->metadata.title);
		scrolltext_set(desk_artist, state->metadata.artist);
	} else if (state->current_file[0]) {
		const char *slash = strrchr(state->current_file, '/');
		scrolltext_set(desk_title, state->metadata.title[0] ? state->metadata.title
															: (slash ? slash + 1 : state->current_file));
		scrolltext_set(desk_artist, metadata_shown_artist(&state->metadata));
	} else {
		scrolltext_set(desk_title, "");
		scrolltext_set(desk_artist, "");
	}
	refresh_desk_live(state);
	refresh_clock();
}

static void leave_desk_layout(void) {
	lv_image_set_src(desk_img, NULL);
	lv_obj_set_hidden(desk_col, true);
	lv_obj_set_hidden(info_strip, false);
	lv_obj_set_hidden(chevron_box, false);
}

static char shown_file[512];
static const void *shown_cover;

static void refresh_content(void);

static void sync_if_changed(bool tick_clock) {
	if (!screensaver_is_visible()) {
		if (tick_clock) refresh_clock();
		return;
	}

	device_state_t state;
	device_state_get(&state);
	const char *art_key = state.live ? state.live_cover : state.current_file;
	const void *cover = player_cover_image(art_key);
	const char *now = state.live ? state.metadata.title : state.current_file;

	if (strcmp(now, shown_file) != 0 || cover != shown_cover) {
		refresh_content();
		return;
	}

	if (desk_mode) refresh_desk_live(&state);
	if (tick_clock) refresh_clock();
}

static void on_player_state_changed(void) {
	sync_if_changed(false);
}

static void clock_timer_cb(lv_timer_t *timer) {
	(void)timer;
	collect_next();
	// The cable was pulled with the desk clock up.
	if (desk_mode && !want_desk()) {
		if (!enabled) {
			screensaver_hide();
			return;
		}
		desk_mode = false;
		refresh_content();
	}
	sync_if_changed(true);
}

static void promote_next(void) {
	if (!next_ready) {
		return;
	}
	lv_image_set_src(cover_img, NULL);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	drop_image();
	image_pic = next_pic;
	image_strip = next_strip;
	snprintf(image_file, sizeof(image_file), "%s", next_file);

	memset(&next_pic, 0, sizeof(next_pic));
	memset(&next_strip, 0, sizeof(next_strip));
	next_ready = false;
	next_file[0] = '\0';
}

static void draw_from_folder(void) {
	drop_blur_bg();
	lv_image_set_src(sleeve_img, NULL);
	lv_obj_set_hidden(sleeve_frame, true);
	lv_obj_set_hidden(cover_box, false);

	lv_image_set_src(cover_placeholder, theme_is_dark() ? &ribbon_midnight : &ribbon_porcelain);
	lv_obj_set_style_image_opa(cover_placeholder, LV_OPA_COVER, 0);
	lv_obj_set_height(info_strip, DEFAULT_STRIP_H);
	lv_obj_align(info_strip, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_style_pad_ver(info_strip, 22, 0);
	lv_obj_set_flex_align(info_strip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_align(artist_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_hidden(album_rule, true);
	if (lv_obj_get_parent(clock_label) != info_strip) lv_obj_set_parent(clock_label, info_strip);
	lv_obj_set_style_pad_top(clock_label, 6, 0);

	if (image_pic.pixels) {
		lv_image_set_src(cover_img, &image_pic.dsc);
		lv_image_set_scale(cover_img, 256);
		lv_obj_set_hidden(cover_img, false);
		lv_obj_set_hidden(cover_placeholder, true);
	} else {
		lv_image_set_src(cover_img, NULL);
		lv_obj_set_hidden(cover_img, true);
		lv_obj_set_hidden(cover_placeholder, false);
	}

	if (image_strip.pixels) {
		lv_obj_set_style_bg_image_src(info_strip, &image_strip.dsc, 0);
		lv_obj_set_style_bg_opa(info_strip, LV_OPA_TRANSP, 0);
	} else {
		lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
		lv_obj_set_style_bg_color(info_strip, lv_color_black(), 0);
		lv_obj_set_style_bg_opa(info_strip, LV_OPA_60, 0);
	}
}

static void refresh_content(void) {
	device_state_t state;
	device_state_get(&state);

	snprintf(shown_file, sizeof(shown_file), "%s",
			 state.live ? state.metadata.title : state.current_file);

	bool has_media = state.live || state.current_file[0] != '\0';
	if (state.live) {
		scrolltext_set(title_label, state.metadata.title);
		scrolltext_set(artist_label, state.metadata.artist);
	} else if (state.current_file[0]) {
		const char *slash = strrchr(state.current_file, '/');
		scrolltext_set(title_label, state.metadata.title[0] ? state.metadata.title
															: (slash ? slash + 1 : state.current_file));
		scrolltext_set(artist_label, metadata_shown_artist(&state.metadata));
	} else {
		scrolltext_set(title_label, "");
		scrolltext_set(artist_label, "");
	}

	const char *art_key = state.live ? state.live_cover : state.current_file;
	const cover_image_t *entry = player_cover_entry(art_key);
	shown_cover = entry ? &entry->dsc : NULL;

	if (desk_mode) {
		refresh_desk(&state, entry);
		return;
	}
	leave_desk_layout();

	if (source == SCREENSAVER_SOURCE_IMAGES) {
		draw_from_folder();
		refresh_clock();
		return;
	}

	// Album lockscreen: full-screen darkened blurred album cover behind a crisp
	// rounded sleeve, with the clock centred above and track credits below.
	lv_image_set_src(cover_img, NULL);
	lv_obj_set_hidden(cover_box, true);
	paint_album_backdrop(entry);

	int max_box = album_size();
	int sleeve_cy = screen_h / 2 - 6;
	int sleeve_top = sleeve_cy - max_box / 2;
	int sleeve_bottom = sleeve_cy + max_box / 2;

	if (entry) {
		int actual_h = fit_sleeve_frame(sleeve_frame, sleeve_img, &entry->dsc, max_box);
		lv_obj_set_hidden(sleeve_fallback, true);
		lv_obj_set_hidden(sleeve_frame, false);
		lv_obj_align(sleeve_frame, LV_ALIGN_CENTER, 0, -6);
		sleeve_top = sleeve_cy - actual_h / 2;
		sleeve_bottom = sleeve_cy + actual_h / 2;
	} else if (has_media) {
		int fallback_box = LV_MIN(220, max_box);
		lv_image_set_src(sleeve_img, NULL);
		lv_obj_set_hidden(sleeve_img, true);
		lv_obj_set_size(sleeve_frame, fallback_box, fallback_box);
		lv_obj_set_style_bg_color(sleeve_frame, lv_color_hex(0x121524), 0);
		lv_obj_set_style_bg_opa(sleeve_frame, LV_OPA_70, 0);
		lv_obj_set_hidden(sleeve_fallback, false);
		lv_obj_center(sleeve_fallback);
		lv_obj_set_hidden(sleeve_frame, false);
		lv_obj_align(sleeve_frame, LV_ALIGN_CENTER, 0, -6);
		sleeve_top = sleeve_cy - fallback_box / 2;
		sleeve_bottom = sleeve_cy + fallback_box / 2;
	} else {
		lv_image_set_src(sleeve_img, NULL);
		lv_obj_set_hidden(sleeve_frame, true);
	}

	if (lv_obj_get_parent(clock_label) != saver) {
		lv_obj_set_parent(clock_label, saver);
	}
	lv_obj_set_style_pad_top(clock_label, 0, 0);
	if (has_media || entry) {
		int clock_y = LV_MAX(28, (sleeve_top - 78) / 2);
		lv_obj_align(clock_label, LV_ALIGN_TOP_MID, 0, clock_y);
	} else {
		lv_obj_align(clock_label, LV_ALIGN_TOP_MID, 0, (screen_h * 28) / 100);
	}

	int strip_bottom_pad = 50;
	int strip_h = LV_MAX(120, screen_h - sleeve_bottom - strip_bottom_pad);
	lv_obj_set_height(info_strip, strip_h);
	lv_obj_align(info_strip, LV_ALIGN_BOTTOM_MID, 0, -strip_bottom_pad);
	lv_obj_set_style_pad_ver(info_strip, 12, 0);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	lv_obj_set_style_bg_opa(info_strip, LV_OPA_TRANSP, 0);
	lv_obj_set_flex_align(info_strip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_align(artist_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_bg_color(album_rule, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(album_rule, LV_OPA_40, 0);
	lv_obj_set_hidden(album_rule, !has_media);

	refresh_clock();
}

// ---------------------------------------------------------------------------
// Raising and dismissing
// ---------------------------------------------------------------------------

static void anim_y_cb(void *obj, int32_t v);

void screensaver_show(void) {
	if (!saver || screensaver_is_visible()) {
		return;
	}
	desk_mode = want_desk();
	if (!enabled && !desk_mode) {
		return;
	}

	if (quickpanel_is_open()) {
		quickpanel_close();
	}

	collect_next();
	promote_next();
	refresh_content();
	lv_anim_delete(saver, anim_y_cb);
	lv_obj_set_y(saver, 0);
	lv_obj_set_hidden(saver, false);
	lv_obj_move_foreground(saver);
	lv_timer_resume(clock_timer);
}

static void finish_hide(void) {
	lv_obj_set_hidden(saver, true);
	drop_blur_bg();
	lv_obj_set_y(saver, 0);
	lv_timer_pause(clock_timer);
	lv_image_set_src(cover_img, NULL);
	lv_image_set_src(sleeve_img, NULL);
	lv_image_set_src(desk_img, NULL);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	shown_cover = NULL;
	shown_file[0] = '\0';
	drop_image();
	drop_next();
	power_notify_activity();
}

static void anim_y_cb(void *obj, int32_t v) { lv_obj_set_y((lv_obj_t *)obj, v); }

static bool sliding_out;

static void slide_done_cb(lv_anim_t *a) {
	(void)a;
	if (sliding_out) {
		finish_hide();
	} else {
		lv_obj_set_y(saver, 0);
	}
}

static void slide_to(int y) {
	lv_anim_delete(saver, anim_y_cb);
	sliding_out = (y != 0);
	if (theme_reduced_motion()) {
		if (sliding_out) {
			finish_hide();
		} else {
			lv_obj_set_y(saver, 0);
		}
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, saver);
	lv_anim_set_exec_cb(&a, anim_y_cb);
	lv_anim_set_values(&a, lv_obj_get_y(saver), y);
	lv_anim_set_duration(&a, DISMISS_ANIM_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, slide_done_cb);
	lv_anim_start(&a);
}

bool screensaver_prepare(void) {
	if (!saver || (!enabled && !want_desk())) {
		if (saver && screensaver_is_visible() && desk_mode) {
			finish_hide();
		}
		return false;
	}
	bool waking = power_screen_is_on();

	if (screensaver_is_visible()) {
		desk_mode = want_desk();
		collect_next();
		if (waking) {
			promote_next();
		}
		refresh_content();
		lv_obj_move_foreground(saver);
	} else {
		screensaver_show();
	}

	if (!waking && !desk_mode) {
		request_next();
	}
	return screensaver_is_visible();
}

void screensaver_release_artwork(void) {
	if (!sleeve_img) {
		return;
	}
	// Clear borrowed pointer cache so a subsequent malloc at the same address
	// cannot masquerade as the previous cover, while keeping blur_bg's owned
	// buffer intact until the next track's cover arrives (preventing a flash).
	blur_bg_src = NULL;

	if (desk_img) {
		lv_image_set_src(desk_img, NULL);
		if (desk_mode) {
			shown_cover = NULL;
			shown_file[0] = '\0';
			lv_obj_set_hidden(desk_img, true);
			lv_obj_set_hidden(desk_img_fallback, false);
		}
	}
	if (source == SCREENSAVER_SOURCE_IMAGES) {
		return;
	}

	shown_cover = NULL;
	shown_file[0] = '\0';
	lv_image_set_src(sleeve_img, NULL);
	lv_obj_set_hidden(sleeve_img, true);
}

void screensaver_hide(void) {
	if (!saver || !screensaver_is_visible()) {
		return;
	}
	slide_to(-screen_h);
}

static void drag_cb(lv_event_t *e) {
	static lv_point_t start;
	static uint32_t press_ms;
	static uint32_t engage_ms;
	static int engage_y;
	static bool tracking;
	static bool engaged;

	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}

	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_PRESSED) {
		lv_indev_get_point(indev, &start);
		press_ms = lv_tick_get();
		engage_ms = press_ms;
		engage_y = start.y;
		lv_anim_delete(saver, anim_y_cb);
		tracking = true;
		engaged = false;
		return;
	}
	if (!tracking) {
		return;
	}

	lv_point_t point;
	lv_indev_get_point(indev, &point);
	int dy = point.y - start.y;

	if (code == LV_EVENT_PRESSING) {
		if (!engaged) {
			if (dy > -DRAG_ENGAGE_PX) {
				return;
			}
			engaged = true;
			engage_ms = lv_tick_get();
			engage_y = point.y;
		}
		lv_obj_set_y(saver, dy < 0 ? dy : 0);
		return;
	}

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		tracking = false;
		uint32_t elapsed = lv_tick_elaps(engaged ? engage_ms : press_ms);
		int flick_dist = engaged ? (engage_y - point.y) : -dy;
		if (flick_dist < -dy) flick_dist = -dy;
		bool flick = (dy <= -FLICK_MIN_PX) &&
					 (elapsed == 0 || ((flick_dist * 1000) / (int)elapsed >= FLICK_SPEED_PX_S));
		if (!engaged && !flick) {
			// A tap while it was sliding stopped it part way (PRESSED above).
			if (lv_obj_get_y(saver) != 0) {
				slide_to(sliding_out ? -screen_h : 0);
			}
			return;
		}
		engaged = false;
		bool dismiss = flick || (dy < -screen_h / 5);
		slide_to(dismiss ? -screen_h : 0);
	}
}

static void desk_prev_cb(lv_event_t *e) {
	(void)e;
	player_key_prev();
}

static void desk_play_cb(lv_event_t *e) {
	(void)e;
	player_key_play_pause();
	device_state_t state;
	device_state_get(&state);
	refresh_desk_live(&state);
}

static void desk_next_cb(lv_event_t *e) {
	(void)e;
	player_key_next();
}

static lv_obj_t *desk_button(lv_obj_t *row, const lv_image_dsc_t *glyph, int size, lv_event_cb_t cb, bool filled) {
	lv_obj_t *btn = lv_button_create(row);
	lv_obj_set_size(btn, size, size);
	lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(btn, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(btn, filled ? LV_OPA_90 : LV_OPA_TRANSP, 0);
	lv_obj_set_style_bg_opa(btn, filled ? LV_OPA_70 : LV_OPA_20, LV_STATE_PRESSED);
	lv_obj_set_style_border_width(btn, 0, 0);
	lv_obj_set_style_shadow_width(btn, 0, 0);
	lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *icon = lv_image_create(btn);
	lv_image_set_src(icon, glyph);
	lv_obj_set_style_image_recolor(icon, filled ? lv_color_hex(0x151829) : lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
	lv_obj_center(icon);
	return icon;
}

static void style_sleeve_card(lv_obj_t *frame) {
	lv_obj_remove_style_all(frame);
	lv_obj_set_style_radius(frame, THEME_RADIUS_CARD, 0);
	lv_obj_set_style_clip_corner(frame, true, 0);
	lv_obj_set_style_border_width(frame, 1, 0);
	lv_obj_set_style_border_color(frame, lv_color_white(), 0);
	lv_obj_set_style_border_opa(frame, LV_OPA_20, 0);
	lv_obj_set_scrollable(frame, false);
	lv_obj_set_event_bubble(frame, true);
	lv_obj_set_clickable(frame, false);
}

static void build_desk(gui_config_t *cfg) {
	(void)cfg;
	desk_col = lv_obj_create(saver);
	lv_obj_remove_style_all(desk_col);
	lv_obj_set_size(desk_col, screen_w, screen_h);
	lv_obj_set_style_pad_hor(desk_col, DESK_PAD_HOR, 0);
	lv_obj_set_style_pad_top(desk_col, 18, 0);
	lv_obj_set_style_pad_bottom(desk_col, 14, 0);
	lv_obj_set_flex_flow(desk_col, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(desk_col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(desk_col, false);
	lv_obj_set_event_bubble(desk_col, true);
	lv_obj_set_hidden(desk_col, true);

	lv_obj_t *status = lv_obj_create(desk_col);
	lv_obj_remove_style_all(status);
	lv_obj_set_size(status, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(status, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(status, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(status, 6, 0);
	lv_obj_set_style_margin_bottom(status, 12, 0);
	lv_obj_set_event_bubble(status, true);
	desk_status_icon = lv_image_create(status);
	lv_image_set_src(desk_status_icon, &icon_battery_charging_bolt);
	lv_obj_set_style_image_recolor(desk_status_icon, lv_color_hex(0x7BE0A8), 0);
	lv_obj_set_style_image_recolor_opa(desk_status_icon, LV_OPA_COVER, 0);
	desk_status_label = lv_label_create(status);
	lv_obj_set_style_text_font(desk_status_label, &font_ui_22, 0);
	lv_obj_set_style_text_color(desk_status_label, lv_color_hex(0xD8DAE8), 0);

	int size = desk_sleeve_size();
	desk_frame = lv_obj_create(desk_col);
	style_sleeve_card(desk_frame);
	lv_obj_set_size(desk_frame, size, size);

	desk_img_fallback = lv_image_create(desk_frame);
	lv_image_set_src(desk_img_fallback, &icon_atelier_record);
	lv_obj_set_clickable(desk_img_fallback, false);
	lv_obj_center(desk_img_fallback);

	desk_img = lv_image_create(desk_frame);
	lv_obj_set_size(desk_img, lv_pct(100), lv_pct(100));
	lv_obj_set_clickable(desk_img, false);
	lv_image_set_inner_align(desk_img, LV_IMAGE_ALIGN_CENTER);

	desk_title = lv_label_create(desk_col);
	lv_obj_set_width(desk_title, lv_pct(100));
	lv_obj_set_style_margin_top(desk_title, 12, 0);
	lv_obj_set_style_text_font(desk_title, &font_ui_32, 0);
	lv_obj_set_style_text_color(desk_title, lv_color_white(), 0);
	lv_obj_set_style_text_align(desk_title, LV_TEXT_ALIGN_CENTER, 0);
	scrolltext_apply(desk_title);

	desk_artist = lv_label_create(desk_col);
	lv_obj_set_width(desk_artist, lv_pct(100));
	lv_obj_set_style_text_font(desk_artist, &font_ui_22, 0);
	lv_obj_set_style_text_color(desk_artist, lv_color_hex(0xD4D7E5), 0);
	lv_obj_set_style_text_align(desk_artist, LV_TEXT_ALIGN_CENTER, 0);
	scrolltext_apply(desk_artist);

	desk_bar = lv_bar_create(desk_col);
	lv_obj_set_size(desk_bar, lv_pct(100), 5);
	lv_obj_set_style_margin_top(desk_bar, 12, 0);
	lv_bar_set_range(desk_bar, 0, 1000);
	lv_obj_set_style_radius(desk_bar, 3, 0);
	lv_obj_set_style_radius(desk_bar, 3, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(desk_bar, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(desk_bar, LV_OPA_20, 0);
	lv_obj_set_style_bg_color(desk_bar, lv_color_white(), LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(desk_bar, LV_OPA_80, LV_PART_INDICATOR);
	lv_obj_set_event_bubble(desk_bar, true);

	lv_obj_t *row = lv_obj_create(desk_col);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), 76);
	lv_obj_set_style_margin_top(row, 10, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_event_bubble(row, true);
	desk_button(row, &icon_skip_back, 64, desk_prev_cb, false);
	desk_play_icon = desk_button(row, &icon_play, 76, desk_play_cb, true);
	desk_button(row, &icon_skip_forward, 64, desk_next_cb, false);

	lv_obj_t *hint = lv_label_create(desk_col);
	lv_label_set_text(hint, tr("deskclock_dismiss"));
	lv_obj_set_style_margin_top(hint, 6, 0);
	lv_obj_set_style_text_font(hint, &font_ui_16, 0);
	lv_obj_set_style_text_color(hint, lv_color_white(), 0);
	lv_obj_set_style_text_opa(hint, LV_OPA_60, 0);
}

void screensaver_init(gui_config_t *cfg) {
	screen_w = cfg->screen_width;
	screen_h = cfg->screen_height;

	screensaver_set_card_root(cfg->sd_root_path);
	enabled = config_get_bool("screen", "screensaver", false);
	desk_clock = config_get_bool("screen", "desk_clock", false);
	source = config_get_int("screen", "screensaver_source", SCREENSAVER_SOURCE_ALBUM) == SCREENSAVER_SOURCE_IMAGES
				 ? SCREENSAVER_SOURCE_IMAGES
				 : SCREENSAVER_SOURCE_ALBUM;

	saver = lv_obj_create(lv_layer_top());
	lv_obj_set_size(saver, screen_w, screen_h);
	lv_obj_set_pos(saver, 0, 0);
	lv_obj_set_style_bg_color(saver, lv_color_hex(0x090C18), 0);
	lv_obj_set_style_bg_opa(saver, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(saver, 0, 0);
	lv_obj_set_style_radius(saver, 0, 0);
	lv_obj_set_style_pad_all(saver, 0, 0);
	lv_obj_set_scrollable(saver, false);
	lv_obj_set_clickable(saver, true);
	lv_obj_set_hidden(saver, true);
	lv_obj_add_event_cb(saver, drag_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(saver, drag_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(saver, drag_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(saver, drag_cb, LV_EVENT_PRESS_LOST, NULL);

	bg_img = lv_image_create(saver);
	lv_obj_set_size(bg_img, screen_w, screen_h);
	lv_obj_set_pos(bg_img, 0, 0);
	lv_image_set_inner_align(bg_img, LV_IMAGE_ALIGN_CENTER);
	lv_obj_set_clickable(bg_img, false);
	lv_obj_set_hidden(bg_img, true);

	// Folder-photo full-height frame (used only in SCREENSAVER_SOURCE_IMAGES).
	cover_box = lv_obj_create(saver);
	lv_obj_set_size(cover_box, screen_w, screen_h);
	lv_obj_set_pos(cover_box, 0, 0);
	lv_obj_set_style_bg_color(cover_box, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(cover_box, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(cover_box, 0, 0);
	lv_obj_set_style_radius(cover_box, 0, 0);
	lv_obj_set_style_pad_all(cover_box, 0, 0);
	lv_obj_set_style_clip_corner(cover_box, true, 0);
	lv_obj_set_scrollable(cover_box, false);
	lv_obj_set_event_bubble(cover_box, true);
	lv_obj_set_clickable(cover_box, false);
	lv_obj_set_hidden(cover_box, true);

	cover_placeholder = lv_image_create(cover_box);
	lv_image_set_src(cover_placeholder, theme_is_dark() ? &ribbon_midnight : &ribbon_porcelain);
	lv_obj_set_size(cover_placeholder, lv_pct(100), lv_pct(100));
	lv_image_set_inner_align(cover_placeholder, LV_IMAGE_ALIGN_COVER);
	lv_obj_set_clickable(cover_placeholder, false);
	lv_obj_center(cover_placeholder);

	cover_img = lv_image_create(cover_box);
	lv_obj_center(cover_img);
	lv_image_set_inner_align(cover_img, LV_IMAGE_ALIGN_CENTER);
	lv_obj_set_clickable(cover_img, false);

	// Album mode's rounded sleeve card, floating over the blurred album cover.
	int box = album_size();
	sleeve_frame = lv_obj_create(saver);
	style_sleeve_card(sleeve_frame);
	lv_obj_set_size(sleeve_frame, box, box);
	lv_obj_align(sleeve_frame, LV_ALIGN_CENTER, 0, -6);

	sleeve_fallback = lv_image_create(sleeve_frame);
	lv_image_set_src(sleeve_fallback, &icon_atelier_record);
	lv_obj_set_clickable(sleeve_fallback, false);
	lv_obj_center(sleeve_fallback);
	lv_obj_set_hidden(sleeve_fallback, true);

	sleeve_img = lv_image_create(sleeve_frame);
	lv_obj_set_size(sleeve_img, lv_pct(100), lv_pct(100));
	lv_image_set_inner_align(sleeve_img, LV_IMAGE_ALIGN_CENTER);
	lv_obj_set_clickable(sleeve_img, false);

	info_strip = lv_obj_create(saver);
	lv_obj_set_size(info_strip, screen_w, DEFAULT_STRIP_H);
	lv_obj_align(info_strip, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_style_bg_opa(info_strip, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(info_strip, 0, 0);
	lv_obj_set_style_radius(info_strip, 0, 0);
	lv_obj_set_style_pad_hor(info_strip, 36, 0);
	lv_obj_set_style_pad_ver(info_strip, 22, 0);
	lv_obj_set_style_pad_gap(info_strip, 5, 0);
	lv_obj_set_scrollable(info_strip, false);
	lv_obj_set_event_bubble(info_strip, true);
	lv_obj_set_clickable(info_strip, false);
	lv_obj_set_flex_flow(info_strip, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(info_strip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	album_rule = lv_obj_create(info_strip);
	lv_obj_remove_style_all(album_rule);
	lv_obj_set_size(album_rule, 36, 3);
	lv_obj_set_style_radius(album_rule, 2, 0);
	lv_obj_set_style_bg_opa(album_rule, LV_OPA_40, 0);
	lv_obj_set_style_margin_bottom(album_rule, 8, 0);
	lv_obj_set_clickable(album_rule, false);

	title_label = lv_label_create(info_strip);
	lv_obj_set_width(title_label, lv_pct(100));
	lv_obj_set_style_text_font(title_label, &font_ui_32, 0);
	lv_obj_set_style_text_color(title_label, lv_color_white(), 0);
	lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
	scrolltext_apply(title_label);

	artist_label = lv_label_create(info_strip);
	lv_obj_set_width(artist_label, lv_pct(100));
	lv_obj_set_style_text_font(artist_label, &font_ui_22, 0);
	lv_obj_set_style_text_color(artist_label, lv_color_hex(0xD4D7E5), 0);
	lv_obj_set_style_text_align(artist_label, LV_TEXT_ALIGN_CENTER, 0);
	scrolltext_apply(artist_label);

	clock_label = clocklabel_create(info_strip, &font_ui_72, 72, &font_ui_32, 32);
	lv_obj_set_style_text_color(clock_label, lv_color_white(), 0);
	lv_obj_set_style_pad_top(clock_label, 6, 0);

	chevron_box = lv_obj_create(saver);
	lv_obj_set_size(chevron_box, 80, 50);
	lv_obj_align(chevron_box, LV_ALIGN_BOTTOM_MID, 0, -6);
	lv_obj_set_style_bg_opa(chevron_box, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(chevron_box, 0, 0);
	lv_obj_set_style_shadow_width(chevron_box, 0, 0);
	lv_obj_set_style_pad_all(chevron_box, 0, 0);
	lv_obj_set_clickable(chevron_box, false);
	lv_obj_set_scrollable(chevron_box, false);

	lv_obj_t *chevron = lv_image_create(chevron_box);
	lv_image_set_src(chevron, &icon_chevron_up);
	lv_obj_set_style_image_recolor(chevron, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(chevron, LV_OPA_COVER, 0);
	lv_obj_set_style_image_opa(chevron, LV_OPA_70, 0);
	lv_obj_center(chevron);

	build_desk(cfg);

	clock_timer = lv_timer_create(clock_timer_cb, 1000, NULL);
	lv_timer_pause(clock_timer);
	power_pause_in_standby(clock_timer);

	player_register_state_cb(on_player_state_changed);
}
