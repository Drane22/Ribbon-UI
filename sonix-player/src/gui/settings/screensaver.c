#include "screensaver.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "lvgl/lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/ambient_field.h"
#include "src/gui/nowplaying/ambient_palette.h"
#include "src/gui/nowplaying/coverloader.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/clocklabel.h"
#include "src/gui/shell/icons.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/scrolltext.h"
#include "src/gui/shell/theme.h"
#include "src/system/device/clock.h"
#include "src/system/core/config.h"
#include "src/system/playback/device_state.h"
#include "src/system/device/power.h"
#include "src/system/device/screensaverpics.h"
#include "src/system/device/system.h"
#include "src/system/core/lang.h"

#include <stdlib.h>

// Movement that turns a press into a drag, and how long the slide that follows
// the release lasts. The dismiss threshold itself is a quarter of the screen,
// applied in drag_cb; short of it the panel slides back down, like the control
// centre.
#define DRAG_ENGAGE_PX 8
#define DISMISS_ANIM_MS 180

static lv_obj_t *saver;		 // the whole thing, full screen on the top layer
static lv_obj_t *cover_img;	 // the artwork, filling what is above the strip
static lv_obj_t *cover_placeholder; // static wallpaper while artwork is unavailable
static lv_obj_t *info_strip; // the blurred block along the bottom
static lv_obj_t *cover_box;	 // the artwork's frame, everything above the strip
static lv_obj_t *title_label;
static lv_obj_t *artist_label;
static lv_obj_t *clock_label;
static lv_timer_t *clock_timer;

static bool enabled;
static bool desk_clock;
static int screen_w, screen_h;

// The album colours behind the saver, drawn by hand and dithered (see
// ambient_field.h): a native gradient this tall steps visibly on the 16-bit
// panel. Allocated while the saver is up, freed when it goes.
static lv_obj_t *wash_img;
static uint16_t *wash_px;
static lv_image_dsc_t wash_dsc;
static lv_obj_t *album_rule;

// The desk clock (screensaver_desk_clock_enabled): a layout of its own, built
// once and shown instead of the strip while the player is on external power.
// Its sleeve is the player's artwork, borrowed exactly like the album source's.
static bool desk_mode; // the layout up now, or the one the next show will use
static lv_obj_t *desk_col;
static lv_obj_t *desk_status_icon, *desk_status_label;
static lv_obj_t *desk_img, *desk_img_placeholder;
static lv_obj_t *desk_title, *desk_artist;
static lv_obj_t *desk_bar;
static lv_obj_t *desk_play_icon;
static lv_obj_t *chevron_box; // the album layout's swipe sign; the desk one has text

// What the strip falls back to when there is no artwork to size it from, and
// the height it always has over a picture from the folder -- there the block
// is built to order rather than borrowed, so there is nothing to measure.
#define DEFAULT_STRIP_H 250

// ---------------------------------------------------------------------------
// Pictures from the card
//
// The other thing the screensaver can show: one of the JPEGs in the card's
// Screensaver folder, a different one each time the screen lights up. Which
// files qualify and which one comes up is screensaverpics.h; what is left here
// is the drawing and the pixels it owns.
//
// Nothing is decoded on this thread. The picture for the next wake is asked of
// the cover loader as the panel goes dark and is waiting, decoded, by the time
// the screen comes back -- so a wake costs a pointer swap rather than a card
// read, a JPEG and a blur with the interface thread standing still and the
// audio decoder sharing the one core with it.
// ---------------------------------------------------------------------------

static screensaver_source_t source;
// The picture on screen and the blurred block over its lower part. Owned here,
// not by the player: freed here whenever a different one is chosen or the
// screensaver goes away.
static cover_image_t image_pic, image_strip;
static char image_file[512]; // what image_pic was built from

// The one being prepared for the next wake: `next_file` while it is out with
// the loader, and the pixels once they have been collected.
static cover_image_t next_pic, next_strip;
static char next_file[512];
static bool next_ready;	  // next_pic/next_strip hold a collected picture
static bool next_pending; // a request is out with the loader

static int album_size(void) {
	return LV_MIN(screen_w - 72, screen_h / 2);
}

bool screensaver_is_visible(void) { return saver && !lv_obj_is_hidden(saver); }
bool screensaver_get_enabled(void) { return enabled; }
bool screensaver_desk_clock_enabled(void) { return desk_clock; }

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
		// Asked for now rather than at the first screen-off, so the first wake
		// after the option is chosen already has a picture to show.
		request_next();
	} else {
		drop_next();
	}
}

void screensaver_set_card_root(const char *root) { screensaverpics_set_root(root); }

bool screensaver_has_images(void) { return screensaverpics_any(screen_w, screen_h); }

// Picks the next picture and puts it out to decode. Called as the panel goes
// dark, which is the whole point: the card read and the JPEG happen on the
// loader thread at background priority over a screen nobody is looking at.
//
// A no-op while one is already in hand or in flight, so the repeated wake-hook
// calls cost nothing.
static void request_next(void) {
	if (source != SCREENSAVER_SOURCE_IMAGES || next_ready || next_pending) {
		return;
	}
	char chosen[sizeof(next_file)];
	if (!screensaverpics_pick(image_file, screen_w, screen_h, chosen, sizeof(chosen))) {
		// The folder gave nothing at all -- emptied, or the card taken out.
		// What is already up stays up: it is still a picture, and black is not.
		return;
	}
	snprintf(next_file, sizeof(next_file), "%s", chosen);
	next_pending = true;
	coverloader_request_screensaver(next_file, screen_w, screen_h, screen_w, DEFAULT_STRIP_H);
}

// Takes delivery of a finished decode, if there is one. Cheap and non-blocking:
// called at every wake and on the tick while the screensaver is up.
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
		// It passed the header check and still would not decode. Forgotten, so
		// the next request picks another rather than retrying this one.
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
			screensaver_hide(); // frees what is held on its way out
		} else {
			drop_next();
		}
	}
}

// External power: charging, or plugged in with the charger held off at a
// limit. Either way the player is on a desk or a nightstand, not in a pocket.
static bool on_external_power(void) { return read_battery_charging() || power_charging_held(); }

static bool want_desk(void) { return desk_clock && on_external_power(); }

// ---------------------------------------------------------------------------
// what it shows
// ---------------------------------------------------------------------------

static void refresh_clock(void) { clocklabel_refresh(clock_label); }

static int desk_sleeve_size(void) { return LV_MIN(screen_w - 120, screen_h - 430); }

// The parts that move while it is up: charge, position, play state. Cheap
// enough for the one-second tick.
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

static void paint_wash(ambient_wash_t wash) {
	lv_obj_set_style_bg_color(saver, lv_color_mix(wash.right, lv_color_hex(0x090C18), 55), 0);
	lv_obj_set_style_bg_grad_dir(saver, LV_GRAD_DIR_NONE, 0);
	if (!wash_px) wash_px = malloc((size_t)screen_w * (size_t)screen_h * sizeof(uint16_t));
	if (!wash_px) {
		lv_obj_set_hidden(wash_img, true); // the flat colour above stands in
		return;
	}
	lv_color_t bottom = lv_color_mix(wash.right, lv_color_hex(0x090C18), 55);
	ambient_field_spec_t spec = {
		.left = lv_color_to_u32(wash.left) & 0xFFFFFF,
		.right = lv_color_to_u32(lv_color_mix(wash.left, wash.right, 160)) & 0xFFFFFF,
		.glow = lv_color_to_u32(lv_color_lighten(wash.left, 40)) & 0xFFFFFF,
		.glow_strength = 90,
		.glow_cx = screen_w / 2,
		.glow_cy = screen_h * 2 / 5,
		.glow_r = screen_w,
		.floor = lv_color_to_u32(bottom) & 0xFFFFFF,
		.fade_from = 150,
		.fade_to = 1000,
	};
	ambient_field_render(wash_px, screen_w, screen_h, screen_w, &spec);
	wash_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	wash_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
	wash_dsc.header.w = (uint32_t)screen_w;
	wash_dsc.header.h = (uint32_t)screen_h;
	wash_dsc.header.stride = (uint32_t)screen_w * 2u;
	wash_dsc.data_size = (uint32_t)screen_w * (uint32_t)screen_h * 2u;
	wash_dsc.data = (const uint8_t *)wash_px;
	lv_image_cache_drop(&wash_dsc);
	lv_image_set_src(wash_img, &wash_dsc);
	lv_obj_set_hidden(wash_img, false);
	lv_obj_invalidate(wash_img);
}

static void drop_wash(void) {
	if (!wash_px) return;
	lv_obj_set_hidden(wash_img, true);
	lv_image_set_src(wash_img, NULL);
	lv_image_cache_drop(&wash_dsc);
	free(wash_px);
	wash_px = NULL;
}

static void refresh_desk(const device_state_t *state, const lv_image_dsc_t *cover) {
	paint_wash(ambient_cover_wash(cover));

	lv_obj_set_hidden(cover_box, true);
	lv_obj_set_hidden(info_strip, true);
	lv_obj_set_hidden(chevron_box, true);
	lv_obj_set_hidden(desk_col, false);
	if (lv_obj_get_parent(clock_label) != desk_col) {
		lv_obj_set_parent(clock_label, desk_col);
		lv_obj_move_to_index(clock_label, 0);
	}
	lv_obj_set_style_pad_top(clock_label, 0, 0);

	int size = desk_sleeve_size();
	if (cover) {
		int zoom = 256 * size / (int)LV_MAX(cover->header.w, cover->header.h);
		lv_image_set_src(desk_img, cover);
		lv_image_set_scale(desk_img, LV_MAX(1, zoom));
		lv_obj_set_hidden(desk_img_placeholder, true);
	} else {
		lv_image_set_src(desk_img, NULL);
		lv_obj_set_hidden(desk_img_placeholder, false);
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

// Back to the screensaver's own layout, from the desk one.
static void leave_desk_layout(void) {
	lv_image_set_src(desk_img, NULL);
	lv_obj_set_hidden(desk_col, true);
	lv_obj_set_hidden(cover_box, false);
	lv_obj_set_hidden(info_strip, false);
	lv_obj_set_hidden(chevron_box, false);
}

// What refresh_content() last drew, so the tick below can tell an idle moment
// from a track that changed while the screensaver was up.
static char shown_file[512];
static const void *shown_cover;

static void refresh_content(void);

// Runs while the screensaver is up. The clock is the obvious reason, but the
// important one is the track: the player frees its artwork at every track
// change and calls screensaver_release_artwork(), which blanks the picture, so
// this check is what puts the new one back.
static void clock_timer_cb(lv_timer_t *timer) {
	(void)timer;

	// Takes delivery of a decode that landed after the wake had already given
	// up on it -- a short dark spell, or a slow card. It is only stored, never
	// swapped in: the picture must not change while it is being looked at.
	collect_next();

	if (!screensaver_is_visible()) {
		refresh_clock();
		return;
	}

	device_state_t state;
	device_state_get(&state);
	const void *cover = player_cover_image(state.live ? state.live_cover : state.current_file);

	const char *now = state.live ? state.metadata.title : state.current_file;
	if (strcmp(now, shown_file) != 0 || cover != shown_cover) {
		refresh_content(); // refreshes the clock on its way through
		return;
	}

	if (desk_mode) refresh_desk_live(&state);
	refresh_clock();
}

// Puts the prepared picture on screen. Unlike the album source this owns its
// pixels, so the swap is the careful part: LVGL keeps drawing from the buffer
// it was given, and freeing the old one while it is still the widget's source
// is a use-after-free at the next redraw. Off the screen first, then free.
static void promote_next(void) {
	if (!next_ready) {
		return;
	}
	lv_image_set_src(cover_img, NULL);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	cover_free(&image_pic);
	cover_free(&image_strip);
	image_pic = next_pic;
	image_strip = next_strip;
	snprintf(image_file, sizeof(image_file), "%s", next_file);

	memset(&next_pic, 0, sizeof(next_pic));
	memset(&next_strip, 0, sizeof(next_strip));
	next_ready = false;
	next_file[0] = '\0';
}

// Draws whatever is currently held. Nothing is decoded here.
static void draw_from_folder(void) {
	drop_wash(); // the photo fills the screen
	lv_obj_set_style_image_opa(cover_placeholder, LV_OPA_COVER, 0);
	lv_obj_set_height(info_strip, DEFAULT_STRIP_H);
	lv_obj_set_flex_align(info_strip, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_align(artist_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_hidden(album_rule, true);
	if (lv_obj_get_parent(clock_label) != info_strip) lv_obj_set_parent(clock_label, info_strip);
	lv_obj_set_style_pad_top(clock_label, 6, 0);

	if (image_pic.pixels) {
		lv_image_set_src(cover_img, &image_pic.dsc);
		// Already built at screen size by cover_load_screensaver_images: no
		// zoom to apply, and none to leave over from the album source.
		lv_image_set_scale(cover_img, 256);
		lv_obj_set_hidden(cover_img, false);
		lv_obj_set_hidden(cover_placeholder, true);
	} else {
		// An empty or missing card uses the built-in wallpaper.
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

// The artwork is the player's own, already decoded for this track: borrowed
// for as long as the screensaver is up and dropped the moment it goes down,
// so a track change while it is hidden can never leave a stale pointer here.
// A picture from the folder is the other way round -- owned here, decoded here
// and freed here.
static void refresh_content(void) {
	device_state_t state;
	device_state_get(&state);

	// Recorded before anything is drawn from it, so what the tick above
	// compares against is exactly what ended up on screen. A live stream has no
	// file, so the station name stands in; without it every radio would look
	// identical to the tick and a change of station would never redraw.
	snprintf(shown_file, sizeof(shown_file), "%s",
			 state.live ? state.metadata.title : state.current_file);

	lv_image_set_src(cover_placeholder, theme_is_dark() ? &ribbon_midnight : &ribbon_porcelain);

	if (state.live) {
		scrolltext_set(title_label, state.metadata.title);
		scrolltext_set(artist_label, state.metadata.artist);
	} else if (state.current_file[0]) {
		const char *slash = strrchr(state.current_file, '/');
		scrolltext_set(title_label, state.metadata.title[0] ? state.metadata.title
															: (slash ? slash + 1 : state.current_file));
		const char *artist = metadata_shown_artist(&state.metadata);
		scrolltext_set(artist_label, artist);
	} else {
		scrolltext_set(title_label, "");
		scrolltext_set(artist_label, "");
	}

	// Recorded whatever is being drawn: the tick above compares it to notice a
	// track change, and in Images mode a track change still has to redraw the
	// title -- it just must not change the picture.
	shown_cover = player_cover_image(state.live ? state.live_cover : state.current_file);

	if (desk_mode) {
		refresh_desk(&state, shown_cover);
		return;
	}
	leave_desk_layout();

	if (source == SCREENSAVER_SOURCE_IMAGES) {
		draw_from_folder();
		refresh_clock();
		return;
	}

	const lv_image_dsc_t *cover = shown_cover;
	ambient_wash_t wash = ambient_cover_wash(cover);
	paint_wash(wash);
	lv_image_set_src(cover_placeholder, &ribbon_midnight);
	lv_obj_set_style_image_opa(cover_placeholder, cover ? LV_OPA_20 : LV_OPA_60, 0);
	lv_obj_set_hidden(cover_placeholder, false);

	if (cover) {
		// Fit both dimensions: even a wide or tall sleeve keeps its edges.
		int size = album_size();
		int zoom = 256 * size / (int)LV_MAX(cover->header.w, cover->header.h);
		lv_image_set_src(cover_img, cover);
		lv_image_set_scale(cover_img, LV_MAX(1, zoom));
		lv_obj_set_hidden(cover_img, false);
	} else {
		lv_image_set_src(cover_img, NULL);
		lv_obj_set_hidden(cover_img, true);
	}

	if (lv_obj_get_parent(clock_label) != saver) lv_obj_set_parent(clock_label, saver);
	lv_obj_set_style_pad_top(clock_label, 0, 0);
	lv_obj_align(clock_label, LV_ALIGN_TOP_LEFT, 36, (screen_h - album_size()) / 4 - 44);
	lv_obj_set_height(info_strip, (screen_h - album_size()) / 2);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	lv_obj_set_style_bg_opa(info_strip, LV_OPA_TRANSP, 0);
	lv_obj_set_flex_align(info_strip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_text_align(title_label, LV_TEXT_ALIGN_LEFT, 0);
	lv_obj_set_style_text_align(artist_label, LV_TEXT_ALIGN_LEFT, 0);
	lv_obj_set_style_bg_color(album_rule, lv_color_mix(wash.right, lv_color_white(), 120), 0);
	lv_obj_set_hidden(album_rule, !state.current_file[0] && !state.live);

	refresh_clock();
}

// ---------------------------------------------------------------------------
// raising and dismissing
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

	collect_next();
	promote_next();
	refresh_content();
	lv_anim_delete(saver, anim_y_cb);
	lv_obj_set_y(saver, 0);
	lv_obj_set_hidden(saver, false);
	lv_obj_move_foreground(saver);
	lv_timer_resume(clock_timer);
}

// Everything that has to happen once it is really gone, whether it was
// dismissed by a tap, by a finished swipe, or by switching the option off.
static void finish_hide(void) {
	lv_obj_set_hidden(saver, true);
	drop_wash();
	lv_obj_set_y(saver, 0);
	lv_timer_pause(clock_timer);
	// Let go of the player's pixels: it frees them at the next track change,
	// and nothing here may still be pointing at them by then. The picture owned
	// here goes too -- about a megabyte, and the device is in use again, which
	// is exactly when that megabyte is worth having back.
	lv_image_set_src(cover_img, NULL);
	lv_image_set_src(desk_img, NULL);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	drop_image();
	// The one being prepared goes too. It is another megabyte, the device is in
	// use again, and the next screen-off asks for a fresh one anyway.
	drop_next();
	power_notify_activity(); // dismissing it counts as using the device
}

static void anim_y_cb(void *obj, int32_t v) { lv_obj_set_y((lv_obj_t *)obj, v); }

// Where the slide currently running is headed. Held explicitly rather than read
// back from the final coordinate: LVGL can finish an animation a pixel or four
// short of its end value, which would answer "did it leave?" with a no and
// leave the screensaver technically visible off-screen forever.
static bool sliding_out;

static void slide_done_cb(lv_anim_t *a) {
	(void)a;
	if (sliding_out) {
		finish_hide();
	} else {
		lv_obj_set_y(saver, 0); // exactly home, whatever the last frame did
	}
}

// Animates the last stretch after the finger lets go: up and away, or back
// down into place.
static void slide_to(int y) {
	lv_anim_delete(saver, anim_y_cb);
	sliding_out = (y != 0);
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
			// Unplugged with the desk clock up: it is not a desk any more.
			finish_hide();
		}
		return false;
	}
	// Called once as the panel goes dark and again as it lights up, and the two
	// do different work. Going dark is when the next picture is asked for: the
	// screen is about to be off, the loader thread has it to itself, and nobody
	// is waiting. Lighting up is when it is collected and swapped in -- no card,
	// no decode, nothing between the button and the backlight.
	bool waking = power_screen_is_on();

	if (screensaver_is_visible()) {
		desk_mode = want_desk(); // plugged in or out since it went up
		collect_next();
		if (waking) {
			promote_next();
		}
		refresh_content();
	} else {
		screensaver_show(); // collects and promotes on its way through
	}

	// The next folder picture is only worth decoding for the layout that shows it.
	if (!waking && !desk_mode) {
		request_next();
	}
	return screensaver_is_visible();
}

void screensaver_release_artwork(void) {
	if (!cover_img) {
		return;
	}
	// The desk sleeve is always the player's, whatever the source setting.
	if (desk_img) {
		lv_image_set_src(desk_img, NULL);
		if (desk_mode) {
			shown_cover = NULL;
			shown_file[0] = '\0';
			lv_obj_set_hidden(desk_img_placeholder, false);
		}
	}
	if (source == SCREENSAVER_SOURCE_IMAGES) {
		// Nothing here is the player's: it can free its artwork without this
		// screen losing anything, and blanking the picture would put a black
		// screen up for no reason.
		return;
	}

	// Whatever was on screen is gone; the tick above has to see a difference
	// so it puts the new track's picture up rather than leaving black.
	shown_cover = NULL;
	shown_file[0] = '\0';
	// Whatever happens next, nothing here may still be pointing at the
	// player's buffers when it frees them.
	lv_image_set_src(cover_img, NULL);
	lv_obj_set_hidden(cover_img, true);
	lv_obj_set_hidden(cover_placeholder, false);
	lv_obj_set_style_bg_image_src(info_strip, NULL, 0);
	lv_obj_set_style_bg_opa(info_strip, LV_OPA_TRANSP, 0);
}

void screensaver_hide(void) {
	if (!saver || !screensaver_is_visible()) {
		return;
	}
	slide_to(-screen_h);
}

// The swipe up, following the finger the whole way: the screensaver slides
// with it, and the release decides whether it carries on off the top or falls
// back into place. Same feel as the control centre.
static void drag_cb(lv_event_t *e) {
	static lv_point_t start;
	static bool tracking;
	static bool engaged;

	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}

	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_PRESSED) {
		lv_indev_get_point(indev, &start);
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
				return; // not (yet) an upward drag
			}
			engaged = true;
		}
		// Only upward: dragging down does not pull it off the bottom.
		lv_obj_set_y(saver, dy < 0 ? dy : 0);
		return;
	}

	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		tracking = false;
		if (!engaged) {
			return;
		}
		engaged = false;
		// A quarter of the screen of travel and it goes; short of that it
		// falls back.
		slide_to(dy < -screen_h / 4 ? -screen_h : 0);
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

// The desk layout, top to bottom: the time, the charge, the sleeve, the
// credits, the position, the transport and the way out. Everything not a
// button lets a press through to the saver, where the swipe up lives.
static void build_desk(gui_config_t *cfg) {
	(void)cfg;
	desk_col = lv_obj_create(saver);
	lv_obj_remove_style_all(desk_col);
	lv_obj_set_size(desk_col, screen_w, screen_h);
	lv_obj_set_style_pad_hor(desk_col, 36, 0);
	lv_obj_set_style_pad_top(desk_col, 26, 0);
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
	lv_obj_set_style_margin_bottom(status, 18, 0);
	lv_obj_set_event_bubble(status, true);
	desk_status_icon = lv_image_create(status);
	lv_image_set_src(desk_status_icon, &icon_battery_charging_bolt);
	lv_obj_set_style_image_recolor(desk_status_icon, lv_color_hex(0x7BE0A8), 0);
	lv_obj_set_style_image_recolor_opa(desk_status_icon, LV_OPA_COVER, 0);
	desk_status_label = lv_label_create(status);
	lv_obj_set_style_text_font(desk_status_label, &font_ui_22, 0);
	lv_obj_set_style_text_color(desk_status_label, lv_color_hex(0xD8DAE8), 0);

	int size = desk_sleeve_size();
	lv_obj_t *frame = lv_obj_create(desk_col);
	lv_obj_remove_style_all(frame);
	lv_obj_set_size(frame, size, size);
	lv_obj_set_style_radius(frame, 14, 0);
	lv_obj_set_style_clip_corner(frame, true, 0);
	lv_obj_set_event_bubble(frame, true);
	desk_img_placeholder = lv_image_create(frame);
	lv_image_set_src(desk_img_placeholder, &ribbon_midnight);
	lv_obj_set_size(desk_img_placeholder, lv_pct(100), lv_pct(100));
	lv_image_set_inner_align(desk_img_placeholder, LV_IMAGE_ALIGN_COVER);
	lv_obj_set_style_image_opa(desk_img_placeholder, LV_OPA_60, 0);
	desk_img = lv_image_create(frame);
	lv_obj_set_size(desk_img, lv_pct(100), lv_pct(100));
	lv_image_set_inner_align(desk_img, LV_IMAGE_ALIGN_CENTER);

	desk_title = lv_label_create(desk_col);
	lv_obj_set_width(desk_title, lv_pct(100));
	lv_obj_set_style_margin_top(desk_title, 16, 0);
	lv_obj_set_style_text_font(desk_title, &font_ui_32, 0);
	lv_obj_set_style_text_color(desk_title, lv_color_white(), 0);
	lv_obj_set_style_text_align(desk_title, LV_TEXT_ALIGN_CENTER, 0);
	scrolltext_apply(desk_title);

	desk_artist = lv_label_create(desk_col);
	lv_obj_set_width(desk_artist, lv_pct(100));
	lv_obj_set_style_text_font(desk_artist, &font_ui_22, 0);
	lv_obj_set_style_text_color(desk_artist, lv_color_hex(0xC4C5D6), 0);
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
	lv_obj_set_style_bg_color(saver, lv_color_black(), 0);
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

	wash_img = lv_image_create(saver);
	lv_obj_set_pos(wash_img, 0, 0);
	lv_obj_set_clickable(wash_img, false);
	lv_obj_set_hidden(wash_img, true);

	// The full-height frame holds the folder photo or the centred album sleeve.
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

	cover_placeholder = lv_image_create(cover_box);
	lv_image_set_src(cover_placeholder, theme_is_dark() ? &ribbon_midnight : &ribbon_porcelain);
	lv_obj_set_size(cover_placeholder, lv_pct(100), lv_pct(100));
	lv_image_set_inner_align(cover_placeholder, LV_IMAGE_ALIGN_STRETCH);
	lv_obj_set_clickable(cover_placeholder, false);
	lv_obj_center(cover_placeholder);

	cover_img = lv_image_create(cover_box);
	lv_obj_center(cover_img);
	lv_image_set_inner_align(cover_img, LV_IMAGE_ALIGN_CENTER);

	// The blurred block: the same picture the player draws its controls on.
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
	lv_obj_set_size(album_rule, 42, 3);
	lv_obj_set_style_radius(album_rule, 2, 0);
	lv_obj_set_style_bg_opa(album_rule, LV_OPA_COVER, 0);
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
	lv_obj_set_style_text_color(artist_label, lv_color_hex(0xC4C5D6), 0);
	lv_obj_set_style_text_align(artist_label, LV_TEXT_ALIGN_CENTER, 0);
	scrolltext_apply(artist_label);

	// The time, in the largest figures the screen has.
	clock_label = clocklabel_create(info_strip, &font_ui_72, 72, &font_ui_32, 32);
	lv_obj_set_style_text_color(clock_label, lv_color_white(), 0);
	lv_obj_set_style_pad_top(clock_label, 6, 0);

	// The way out, spelled out: swipe up. A sign, not a button -- tapping it
	// does nothing, since the screensaver is only dismissed by dragging -- so it
	// is not clickable and a finger landing on it talks to the saver underneath,
	// where the drag gesture lives.
	lv_obj_t *chevron_btn = chevron_box = lv_obj_create(saver);
	lv_obj_set_size(chevron_btn, 80, 52);
	lv_obj_align(chevron_btn, LV_ALIGN_BOTTOM_MID, 0, -4);
	lv_obj_set_style_bg_opa(chevron_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(chevron_btn, 0, 0);
	lv_obj_set_style_shadow_width(chevron_btn, 0, 0);
	lv_obj_set_style_pad_all(chevron_btn, 0, 0);
	lv_obj_set_clickable(chevron_btn, false);
	lv_obj_set_scrollable(chevron_btn, false);

	lv_obj_t *chevron = lv_image_create(chevron_btn);
	lv_image_set_src(chevron, &icon_chevron_up);
	lv_obj_set_style_image_recolor(chevron, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(chevron, LV_OPA_COVER, 0);
	lv_obj_set_style_image_opa(chevron, LV_OPA_70, 0);
	lv_obj_center(chevron);

	// One second, not ten: the clock only needs a minute's resolution, but the
	// same tick is what notices a track change, and a screensaver that shows
	// the previous song for ten seconds is a screensaver that looks broken.
	build_desk(cfg);

	clock_timer = lv_timer_create(clock_timer_cb, 1000, NULL);
	lv_timer_pause(clock_timer);
	// It is drawn into the framebuffer before the blank so the next wake opens
	// on it -- but with the panel off nothing is scanned out, so ticking it
	// once a second all night buys nothing.
	power_pause_in_standby(clock_timer);
}
