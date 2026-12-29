#ifndef THEME_H
#define THEME_H

#include <stdbool.h>

#include "lvgl/lvgl.h"

enum {
	THEME_RADIUS_CARD = 16,
	THEME_RADIUS_CONTROL = 12,
	THEME_SPACE_SECTION = 16,
	THEME_HOME_DOCK_ICON = 56,
	THEME_HOME_SHORTCUT_ICON = 76,
};

// The handful of colours the whole UI is built from. Two presets (dark and
// light) live in theme.c; everything on screen pulls from the active one.
typedef struct {
	lv_color_t screen_bg;	   // page background
	lv_color_t surface;		   // list rows, cards
	lv_color_t surface_pressed; // the same, while a finger is on it
	lv_color_t elevated;	   // elevated cards / mini-player surface
	lv_color_t border;		   // hairline borders & dividers
	lv_color_t panel;		   // status bar and the player's control block
	lv_color_t cover_bg;	   // behind the artwork, when a track has none
	lv_color_t text_primary;
	lv_color_t text_secondary;
	lv_color_t accent;		   // the accent used for active things
	lv_color_t accent_pressed; // pressed state of the active accent
	lv_color_t highlight;	   // subtle highlight tint derived from the accent
	lv_color_t accent_ink;	   // contrasting text/icon ink drawn on `accent`
	bool dark;
} theme_palette_t;

// Shared styles. Widgets add these instead of setting colours themselves,
// which is what makes switching themes a one-liner: update the style, LVGL
// repaints everything using it.
extern lv_style_t theme_style_screen;
extern lv_style_t theme_style_panel;
extern lv_style_t theme_style_card;
extern lv_style_t theme_style_card_pressed;
extern lv_style_t theme_style_card_elevated;
extern lv_style_t theme_style_border;
extern lv_style_t theme_style_text;
extern lv_style_t theme_style_text_dim;
extern lv_style_t theme_style_icon;
extern lv_style_t theme_style_switch;
extern lv_style_t theme_style_switch_checked; // image_recolor for monochrome icons

// A plain accent-coloured fill. Anything that has to follow the accent colour
// without the page repainting it adds this instead of setting the colour by
// hand: the sliders' filled part, the pill buttons. A hand-set colour is a
// snapshot -- it keeps whichever accent was live when the page was built, and
// does not follow a later change.
extern lv_style_t theme_style_accent_bg;
// The height to stretch a 400-row wallpaper over a panel `h` tall. The scale is
// whole 1/256ths rounded down, which on 720 rows stops three short of the edge.
static inline int32_t theme_wallpaper_height(int32_t h) { return h % 400 ? h + 2 : h; }

extern lv_style_t theme_style_accent_ink;

// The unfilled part of a slider's track: the secondary text colour at low
// opacity, which reads as a quiet groove on both palettes.
extern lv_style_t theme_style_slider_track;

// Anything that can't be expressed as a style -- an icon recoloured at runtime,
// the blurred artwork behind the controls -- registers a callback here and gets
// called after every switch.
typedef void (*theme_refresh_cb_t)(void);
void theme_register_refresh(theme_refresh_cb_t cb);

// The ring that tells a slider's knob from what is behind it. In the dark
// theme a hairline of black is plenty; in the light one the cards are nearly
// white too, so a white knob needs a real grey outline not to vanish into
// them. Call it when the slider is built and from the page's theme-refresh
// callback -- the colour depends on the theme in force.
void theme_bind_artwork(lv_obj_t *image, const lv_image_dsc_t *src);

void theme_apply_slider_knob(lv_obj_t *slider);

// Builds the shared styles. Call once, before any screen is created.
void theme_init(void);

// Call with the page about to be put on screen. A theme, accent or tint change
// walks only the page the user is looking at; this is what walks a page that
// was hidden when the palette moved, and does nothing when it was not.
void theme_notify_screen_shown(lv_obj_t *screen);

const theme_palette_t *theme(void);
bool theme_is_dark(void);

// Switches between the two presets and repaints the UI.
void theme_toggle(void);

// The accent colour, chosen from a fixed set of presets (Appearance > Accent
// colour): 0 blue (default), 1 orange, 2 yellow, 3 green, 4 purple, 5 pink.
// Applies to both dark and light palettes, persists in the config.
#define THEME_ACCENT_COUNT 6
lv_color_t theme_accent_preset(int index);
int theme_get_accent(void);
void theme_set_accent(int index);

// Picks a specific theme rather than flipping; no-op when already active.
// This is somebody choosing, so it also ends the automatic mode below.
void theme_set_dark(bool dark);

// Automatic: light by day and dark by night, on the clock's local time, from
// `[ui] theme_light_from` to `[ui] theme_light_to` (hours, 7 and 19 unless
// set). Until the clock has been set the theme stays as it is.
bool theme_auto(void);
void theme_set_auto(bool on);

// Applies the hour. Cheap when there is nothing to change.
void theme_auto_tick(void);

// The dynamic tint (Appearance > Dynamic tint): the neutral colours --
// backgrounds, cards, the status bar -- borrow the accent's hue, the way
// Material You colours a system from one seed. Each colour keeps its brightest
// channel, so a tinted surface stays at the level the preset put it at instead
// of drifting towards the accent's own; text and the monochrome icons are left
// alone entirely. Off by default, persists in the config.
bool theme_dynamic_tint(void);
void theme_set_dynamic_tint(bool on);

// Animation intensity (Appearance / Now Playing > Animation intensity):
// false = Expressive (default), true = Reduced motion (preserves all features
// while skipping continuous/interpolated visual transitions to save CPU/redraws).
bool theme_reduced_motion(void);
void theme_set_reduced_motion(bool reduced);

#endif // THEME_H
