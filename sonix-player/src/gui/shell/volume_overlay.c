#include "volume_overlay.h"

#include "lvgl/lvgl.h"

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/settings/screensaver.h"
#include "src/gui/shell/theme.h"
#include "src/system/audio/alsa-controls.h"

// A tall capsule down the right edge, beside the volume keys: the number at the
// top, a thick fill that rises with the level in the middle, the speaker at the
// bottom. The fill is a real slider, so the thumb that has just pressed a key
// can slide straight onto it and drag the level up or down.
//
// The capsule follows the theme rather than being dark in both: it sits over
// the controls block as well as over artwork, and a fixed dark capsule would be
// the only black thing on a light screen.
#define OVERLAY_WIDTH 72
#define OVERLAY_HEIGHT_PCT 50 // of the panel's height, so both panels get a tall scale
#define OVERLAY_MARGIN 12	  // from the right edge
#define OVERLAY_RADIUS (OVERLAY_WIDTH / 2)
#define OVERLAY_PAD_VER 16
#define OVERLAY_GAP 12
#define SCALE_WIDTH 40
#define OVERLAY_SLIDE 24 // how far in from the edge it slides as it fades in
#define OVERLAY_HIDE_MS 1600
#define OVERLAY_FADE_MS 150

// Where the icon changes: silent, quiet, loud.
#define VOLUME_LOW_PERCENT 1
#define VOLUME_HIGH_PERCENT 55

static lv_obj_t *overlay;
// Invisible and full-screen, and it takes no input: a tap or a drag anywhere
// but the capsule goes through to the page underneath.
static lv_obj_t *veil;
static lv_obj_t *overlay_icon;
static lv_obj_t *overlay_slider;
static lv_obj_t *overlay_label;
static lv_timer_t *hide_timer;

// What the capsule is currently showing, so a theme switch can recolour the
// number without having to be told the level again.
static int shown_percent;

// The number: the ordinary text colour, or the warning red past the point where
// every further step is loud. The colour is always set, never cleared: clearing
// it drops the label back to LVGL's default black as soon as the level falls
// below the warning, which is unreadable on a dark capsule.
static void apply_label_color(int percent) {
	bool dark_capsule = player_sheet_is_open() || theme()->dark;
	lv_color_t ink = dark_capsule ? lv_color_hex(0xF1F5F9) : theme()->text_primary;
	lv_color_t colour = percent > VOLUME_WARN_PERCENT ? VOLUME_WARN_COLOR : ink;
	lv_obj_set_style_text_color(overlay_label, colour, 0);
}

// Everything on the capsule whose colour comes from the palette. Called when it is
// built, every time it is shown, and after a theme switch.
static void apply_theme(void) {
	if (!overlay) {
		return;
	}

	bool in_player = player_sheet_is_open();
	lv_color_t bg = in_player ? lv_color_hex(0x18202B) : theme()->panel;
	lv_color_t ink = in_player ? lv_color_hex(0xF1F5F9) : theme()->text_primary;
	lv_color_t acc = in_player ? player_active_accent() : theme()->accent;

	lv_obj_set_style_bg_color(overlay, bg, 0);
	lv_obj_set_style_bg_opa(overlay, 238, 0);
	lv_obj_set_style_border_width(overlay, in_player ? 1 : 0, 0);
	lv_obj_set_style_border_color(overlay, lv_color_hex(0x2B3646), 0);
	lv_obj_set_style_border_opa(overlay, LV_OPA_80, 0);

	lv_obj_set_style_image_recolor(overlay_icon, ink, 0);
	lv_obj_set_style_image_recolor_opa(overlay_icon, LV_OPA_COVER, 0);

	apply_label_color(shown_percent);

	// The unfilled part of the scale: the text colour at low opacity reads as
	// a quiet groove against either background, where a fixed white would read
	// as nothing at all on the light one.
	lv_obj_set_style_bg_color(overlay_slider, ink, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(overlay_slider, LV_OPA_20, LV_PART_MAIN);

	lv_obj_set_style_bg_color(overlay_slider, acc, LV_PART_INDICATOR);
}

// One animation drives both the fade and the slide in from the edge, so the
// capsule comes from the side the keys are on and goes back there.
static void overlay_opa_exec_cb(void *var, int32_t v) {
	lv_obj_t *obj = (lv_obj_t *)var;
	lv_obj_set_style_opa(obj, (lv_opa_t)v, 0);
	lv_obj_set_style_translate_x(obj, (int32_t)((LV_OPA_COVER - v) * OVERLAY_SLIDE / LV_OPA_COVER), 0);
}

static void overlay_fade_out_done_cb(lv_anim_t *a) {
	(void)a;
	if (veil) {
		lv_obj_set_hidden(veil, true);
	}
}

static void hide_cb(lv_timer_t *timer) {
	(void)timer;
	// Not while a finger is on the slider: the capsule must never vanish
	// mid-drag.
	if (overlay_slider && lv_obj_has_state(overlay_slider, LV_STATE_PRESSED)) {
		lv_timer_reset(hide_timer);
		return;
	}
	lv_timer_pause(hide_timer);
	lv_anim_delete(overlay, overlay_opa_exec_cb);
	if (theme_reduced_motion()) {
		overlay_opa_exec_cb(overlay, LV_OPA_COVER);
		lv_obj_set_hidden(veil, true);
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, overlay);
	lv_anim_set_exec_cb(&a, overlay_opa_exec_cb);
	lv_anim_set_values(&a, lv_obj_get_style_opa(overlay, 0), LV_OPA_TRANSP);
	lv_anim_set_duration(&a, OVERLAY_FADE_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, overlay_fade_out_done_cb);
	lv_anim_start(&a);
}

static void set_icon_for(int percent) {
	const lv_image_dsc_t *icon = &icon_volume_high;
	if (percent < VOLUME_LOW_PERCENT) {
		icon = &icon_volume_mute;
	} else if (percent < VOLUME_HIGH_PERCENT) {
		icon = &icon_volume_low;
	}
	lv_image_set_src(overlay_icon, icon);
}

// The finger moved the slider: apply it and keep the capsule up.
static void slider_changed_cb(lv_event_t *e) {
	(void)e;
	int percent = (int)lv_slider_get_value(overlay_slider);

	set_volume_percent(percent);

	// What the output is really at, which is not always what was asked for:
	// line out holds a fixed level, and a capsule showing a number the hardware
	// ignored would be the one thing on screen saying otherwise.
	percent = get_volume_percent();
	lv_slider_set_value(overlay_slider, percent, LV_ANIM_OFF);
	set_icon_for(percent);
	shown_percent = percent;
	lv_label_set_text_fmt(overlay_label, "%d", percent);
	apply_label_color(percent);

	lv_timer_reset(hide_timer);
	lv_timer_resume(hide_timer);
}

// See volume_overlay.h.
static bool allowed_outside_player;

void volume_overlay_allow_outside_player(bool allow) { allowed_outside_player = allow; }

void volume_overlay_show(int percent) {
	// The screensaver is the third place with no status bar, and the one where
	// the level is most likely to be moved: the screen has just lit up, the
	// music is playing, and the keys are the only thing being touched.
	bool over_saver = screensaver_is_visible();
	if (!overlay || !(player_sheet_is_open() || allowed_outside_player || over_saver)) {
		return;
	}

	if (percent < 0) {
		percent = 0;
	}
	if (percent > 100) {
		percent = 100;
	}

	set_icon_for(percent);
	shown_percent = percent;

	// Re-read the palette each time, so a theme or accent change shows up
	// without a restart.
	apply_theme();

	// Never yank the knob out from under a finger.
	if (!lv_obj_has_state(overlay_slider, LV_STATE_PRESSED)) {
		lv_slider_set_value(overlay_slider, percent, LV_ANIM_OFF);
	}
	lv_label_set_text_fmt(overlay_label, "%d", percent);
	apply_label_color(percent);

	bool was_hidden = lv_obj_is_hidden(veil);
	lv_anim_delete(overlay, overlay_opa_exec_cb);
	lv_obj_set_hidden(veil, false);
	lv_obj_move_foreground(veil);
	if (theme_reduced_motion()) {
		overlay_opa_exec_cb(overlay, LV_OPA_COVER);
	} else if (was_hidden || lv_obj_get_style_opa(overlay, 0) < LV_OPA_COVER) {
		lv_opa_t from = was_hidden ? LV_OPA_TRANSP : lv_obj_get_style_opa(overlay, 0);
		overlay_opa_exec_cb(overlay, from);
		lv_anim_t a;
		lv_anim_init(&a);
		lv_anim_set_var(&a, overlay);
		lv_anim_set_exec_cb(&a, overlay_opa_exec_cb);
		lv_anim_set_values(&a, from, LV_OPA_COVER);
		lv_anim_set_duration(&a, OVERLAY_FADE_MS);
		lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
		lv_anim_start(&a);
	}

	// Every key press pushes the dismissal back, so holding the key keeps the
	// bar up for as long as the level is moving.
	lv_timer_reset(hide_timer);
	lv_timer_resume(hide_timer);
}

void volume_overlay_init(gui_config_t *cfg) {
	int screen_h = cfg ? cfg->screen_height : 800;
	int height = screen_h * OVERLAY_HEIGHT_PCT / 100;

	// The veil under the capsule. A parent that takes no input does not stop
	// its children from taking theirs: the capsule and its slider still get the
	// finger.
	veil = lv_obj_create(lv_layer_top());
	lv_obj_set_size(veil, lv_pct(100), lv_pct(100));
	lv_obj_set_pos(veil, 0, 0);
	lv_obj_set_style_bg_opa(veil, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(veil, 0, 0);
	lv_obj_set_style_pad_all(veil, 0, 0);
	lv_obj_set_scrollable(veil, false);
	lv_obj_set_clickable(veil, false);
	lv_obj_set_hidden(veil, true);

	// Level with the keys: a little above the middle of the right edge, where
	// the thumb pressing them already is.
	overlay = lv_obj_create(veil);
	lv_obj_set_size(overlay, OVERLAY_WIDTH, height);
	lv_obj_align(overlay, LV_ALIGN_RIGHT_MID, -OVERLAY_MARGIN, -screen_h / 16);
	lv_obj_set_style_radius(overlay, OVERLAY_RADIUS, 0);
	lv_obj_set_style_border_width(overlay, 0, 0);
	lv_obj_set_style_shadow_width(overlay, 18, 0);
	lv_obj_set_style_shadow_opa(overlay, LV_OPA_30, 0);
	lv_obj_set_style_shadow_color(overlay, lv_color_black(), 0);
	lv_obj_set_style_pad_hor(overlay, 0, 0);
	lv_obj_set_style_pad_ver(overlay, OVERLAY_PAD_VER, 0);
	lv_obj_set_style_pad_gap(overlay, OVERLAY_GAP, 0);
	lv_obj_set_scrollable(overlay, false);
	lv_obj_set_event_bubble(overlay, false);

	lv_obj_set_flex_flow(overlay, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(overlay, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	// The number on top, where the eye goes first.
	overlay_label = lv_label_create(overlay);
	lv_label_set_text(overlay_label, "0");
	lv_obj_set_style_text_font(overlay_label, &font_ui_20_bold, 0);
	lv_obj_set_width(overlay_label, OVERLAY_WIDTH);
	lv_obj_set_style_text_align(overlay_label, LV_TEXT_ALIGN_CENTER, 0);

	// The scale: taller than it is wide, so LVGL runs it bottom to top. A thick
	// rounded groove that fills with the accent, and no knob: the fill's edge
	// is the handle, the way a phone's volume slider reads.
	overlay_slider = lv_slider_create(overlay);
	lv_obj_set_width(overlay_slider, SCALE_WIDTH);
	lv_obj_set_flex_grow(overlay_slider, 1);
	lv_slider_set_range(overlay_slider, 0, 100);

	lv_obj_set_style_radius(overlay_slider, SCALE_WIDTH / 2, LV_PART_MAIN);
	lv_obj_set_style_radius(overlay_slider, SCALE_WIDTH / 2, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(overlay_slider, LV_OPA_COVER, LV_PART_INDICATOR);
	lv_obj_set_style_pad_all(overlay_slider, 0, LV_PART_MAIN);

	lv_obj_set_style_bg_opa(overlay_slider, LV_OPA_TRANSP, LV_PART_KNOB);
	lv_obj_set_style_pad_all(overlay_slider, 0, LV_PART_KNOB);
	lv_obj_set_style_border_width(overlay_slider, 0, LV_PART_KNOB);
	lv_obj_set_style_shadow_width(overlay_slider, 0, LV_PART_KNOB);

	// The groove is narrower than the capsule; give the finger the capsule's
	// whole width to land on.
	lv_obj_set_ext_click_area(overlay_slider, (OVERLAY_WIDTH - SCALE_WIDTH) / 2);
	lv_obj_add_event_cb(overlay_slider, slider_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

	// The speaker at the bottom: silent, quiet or loud.
	overlay_icon = lv_image_create(overlay);
	lv_image_set_src(overlay_icon, &icon_volume_high);

	hide_timer = lv_timer_create(hide_cb, OVERLAY_HIDE_MS, NULL);
	lv_timer_pause(hide_timer);

	apply_theme();
	theme_register_refresh(apply_theme);
}
