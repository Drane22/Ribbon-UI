#include <math.h>
#include "icons.h"
#include "theme.h"

#include "src/system/device/bootlogo.h"
#include "src/system/device/clock.h"
#include "src/system/core/config.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

lv_style_t theme_style_screen;
lv_style_t theme_style_panel;
lv_style_t theme_style_card;
lv_style_t theme_style_card_pressed;
lv_style_t theme_style_card_elevated;
lv_style_t theme_style_border;
lv_style_t theme_style_text;
lv_style_t theme_style_text_dim;
lv_style_t theme_style_icon;
lv_style_t theme_style_switch;		   // switch track, off state
lv_style_t theme_style_switch_checked; // switch indicator, on state
lv_style_t theme_style_accent_bg;	   // anything that must follow the accent
lv_style_t theme_style_accent_ink;	   // text/icons drawn over `theme_style_accent_bg`
lv_style_t theme_style_slider_track;   // a slider's unfilled part

// Ribbon surfaces. Each appearance has its own text and border contrast.
static theme_palette_t palette_dark = {
	.screen_bg = LV_COLOR_MAKE(16, 18, 30),
	.surface = LV_COLOR_MAKE(34, 38, 66),
	.surface_pressed = LV_COLOR_MAKE(45, 51, 80),
	.elevated = LV_COLOR_MAKE(37, 42, 66),
	.border = LV_COLOR_MAKE(69, 75, 105),
	.panel = LV_COLOR_MAKE(23, 26, 41),
	.cover_bg = LV_COLOR_MAKE(27, 31, 51),
	.text_primary = LV_COLOR_MAKE(239, 244, 252),
	.text_secondary = LV_COLOR_MAKE(165, 174, 197),
	.accent = LV_COLOR_MAKE(185, 220, 250),
	.accent_pressed = LV_COLOR_MAKE(138, 174, 219),
	.highlight = LV_COLOR_MAKE(220, 238, 255),
	.accent_ink = LV_COLOR_MAKE(16, 18, 30),
	.dark = true,
};

static theme_palette_t palette_light = {
	.screen_bg = LV_COLOR_MAKE(242, 243, 251),
	.surface = LV_COLOR_MAKE(253, 253, 255),
	.surface_pressed = LV_COLOR_MAKE(225, 228, 244),
	.elevated = LV_COLOR_MAKE(235, 237, 248),
	.border = LV_COLOR_MAKE(198, 203, 223),
	.panel = LV_COLOR_MAKE(248, 248, 253),
	.cover_bg = LV_COLOR_MAKE(228, 231, 244),
	.text_primary = LV_COLOR_MAKE(26, 30, 52),
	.text_secondary = LV_COLOR_MAKE(82, 92, 119),
	.accent = LV_COLOR_MAKE(185, 220, 250),
	.accent_pressed = LV_COLOR_MAKE(138, 174, 219),
	.highlight = LV_COLOR_MAKE(220, 238, 255),
	.accent_ink = LV_COLOR_MAKE(16, 18, 30),
	.dark = false,
};

// Whether the dark preset is the chosen one, kept apart from `active` because
// with the dynamic tint on `active` points at a derived copy rather than at
// either preset.
static bool dark_selected = true;

// The dynamic tint: the neutral colours -- backgrounds, cards, the status bar
// -- borrow the accent's hue, the way Material You colours a system from one
// seed. Off by default, remembered in the config.
static bool dynamic_tint;
static bool reduced_motion;

// The tinted copy of whichever preset is chosen. Rebuilt on every theme,
// accent or tint change; `active` points here while the tint is on.
static theme_palette_t tinted;

static theme_palette_t *active = &palette_dark;

// The accent presets, ordered with Ice Blue (#B9DCFA) as the default, then
// warm to cool -- orange, yellow, green, purple, pink.
static const lv_color_t ACCENT_COLORS[THEME_ACCENT_COUNT] = {
	LV_COLOR_MAKE(185, 220, 250), // ice blue (#B9DCFA, the default)
	LV_COLOR_MAKE(255, 120, 0),	  // orange (#ff7800)
	LV_COLOR_MAKE(229, 165, 10),  // yellow (#e5a50a)
	LV_COLOR_MAKE(46, 194, 126),  // green (#2ec27e)
	LV_COLOR_MAKE(145, 65, 172),  // purple (#9141ac)
	LV_COLOR_MAKE(213, 97, 153),  // pink (#d56199)
};
static int accent_index;

static lv_color_t mix_color(lv_color_t a, lv_color_t b, float t) {
	return lv_color_make(
		(uint8_t)((float)a.red + ((float)b.red - (float)a.red) * t + 0.5f),
		(uint8_t)((float)a.green + ((float)b.green - (float)a.green) * t + 0.5f),
		(uint8_t)((float)a.blue + ((float)b.blue - (float)a.blue) * t + 0.5f));
}

static lv_color_t contrast_ink_for(lv_color_t bg) {
	int luma = (299 * bg.red + 587 * bg.green + 114 * bg.blue) / 1000;
	return luma >= 155 ? lv_color_make(11, 14, 18) : lv_color_white();
}

// WCAG relative luminance, for the contrast of an accent against a light card.
static float luminance(lv_color_t c) {
	const uint8_t rgb[3] = {c.red, c.green, c.blue};
	float lin[3];
	for (int i = 0; i < 3; i++) {
		float v = (float)rgb[i] / 255.0f;
		lin[i] = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
	}
	return 0.2126f * lin[0] + 0.7152f * lin[1] + 0.0722f * lin[2];
}

// The presets are chosen for dark surfaces, and on Porcelain they are used as
// text, check marks and slider fills too. Light takes the same hue, darkened
// until it reads at 4.5:1 on a card.
static lv_color_t accent_for_light(lv_color_t acc, lv_color_t surface) {
	float card = luminance(surface) + 0.05f;
	lv_color_t out = acc;
	for (int i = 1; i <= 20 && card / (luminance(out) + 0.05f) < 4.5f; i++) {
		out = mix_color(acc, lv_color_black(), (float)i * 0.05f);
	}
	return out;
}

static void set_palette_accent(int index) {
	lv_color_t acc = ACCENT_COLORS[index];
	lv_color_t pressed = (index == 0) ? lv_color_make(138, 174, 219) : mix_color(acc, lv_color_black(), 0.18f);
	lv_color_t hl = (index == 0) ? lv_color_make(220, 238, 255) : mix_color(acc, lv_color_white(), 0.45f);
	lv_color_t ink = contrast_ink_for(acc);

	palette_dark.accent = acc;
	palette_dark.accent_pressed = pressed;
	palette_dark.highlight = hl;
	palette_dark.accent_ink = ink;

	// Ice Blue is too pale to survive darkening as a blue, so it has a deep
	// shade of its own.
	lv_color_t deep = (index == 0) ? lv_color_make(38, 98, 160) : accent_for_light(acc, palette_light.surface);
	palette_light.accent = deep;
	palette_light.accent_pressed = mix_color(deep, lv_color_black(), 0.18f);
	palette_light.highlight = hl;
	palette_light.accent_ink = contrast_ink_for(deep);
}

lv_color_t theme_accent_preset(int index) {
	if (index < 0 || index >= THEME_ACCENT_COUNT) {
		index = 0;
	}
	return ACCENT_COLORS[index];
}

int theme_get_accent(void) { return accent_index; }

// Callers asking to be called back after a theme or accent change. The list
// grows on demand and has no fixed limit: a dropped registration shows up only
// as a page that keeps the colours it was built with, which is invisible until
// somebody changes the accent. A failed allocation is logged for the same
// reason.
static theme_refresh_cb_t *refresh_cbs;
static int refresh_cb_count;
static int refresh_cb_capacity;

// How much of the accent's own saturation a neutral borrows. Dark surfaces
// take more before the hue stops reading as a shade and starts reading as a
// colour; the light ones are nearly white, where the same amount would turn
// the page pastel.
#define TINT_STRENGTH_DARK 0.30f
#define TINT_STRENGTH_LIGHT 0.15f

// Gives a neutral the accent's hue while keeping exactly how light it is: the
// brightest channel of the result is the brightest channel of the input. The
// colour is never pulled towards the accent's own brightness, which is what
// would turn a dark background light under a pale accent; the two channels
// below the brightest do come down, so a tinted surface is fractionally darker
// than the plain one, and that is what the two strengths above are set from.
static lv_color_t tint_with(lv_color_t c, lv_color_t accent, float strength) {
	uint8_t amax = accent.red > accent.green ? accent.red : accent.green;
	if (accent.blue > amax) {
		amax = accent.blue;
	}
	uint8_t amin = accent.red < accent.green ? accent.red : accent.green;
	if (accent.blue < amin) {
		amin = accent.blue;
	}
	uint8_t cmax = c.red > c.green ? c.red : c.green;
	if (c.blue > cmax) {
		cmax = c.blue;
	}
	if (amax == amin || cmax == 0) {
		return c; // a grey accent has no hue to lend, and black takes none
	}

	// The accent's shape: 1 on its brightest channel, 0 on its darkest. Applied
	// to the neutral's own brightness it reproduces that hue at the neutral's
	// level, at a fraction of the accent's saturation.
	float span = (float)(amax - amin);
	float sat = span / (float)amax * strength;
	float shape[3] = {
		((float)accent.red - (float)amin) / span,
		((float)accent.green - (float)amin) / span,
		((float)accent.blue - (float)amin) / span,
	};

	uint8_t out[3];
	for (int i = 0; i < 3; i++) {
		out[i] = (uint8_t)((float)cmax * (1.0f - sat * (1.0f - shape[i])) + 0.5f);
	}
	return lv_color_make(out[0], out[1], out[2]);
}

// Points `active` at the chosen preset, or at a tinted copy of it.
static void rebuild_active(void) {
	theme_palette_t *base = dark_selected ? &palette_dark : &palette_light;

	if (!dynamic_tint) {
		active = base;
		return;
	}

	float strength = base->dark ? TINT_STRENGTH_DARK : TINT_STRENGTH_LIGHT;
	tinted = *base;
	tinted.screen_bg = tint_with(base->screen_bg, base->accent, strength);
	tinted.surface = tint_with(base->surface, base->accent, strength);
	tinted.surface_pressed = tint_with(base->surface_pressed, base->accent, strength);
	tinted.elevated = tint_with(base->elevated, base->accent, strength);
	tinted.border = tint_with(base->border, base->accent, strength);
	tinted.panel = tint_with(base->panel, base->accent, strength);
	tinted.cover_bg = tint_with(base->cover_bg, base->accent, strength);
	// Text keeps the plain colours: the monochrome icons are recoloured with
	// text_primary, and they are meant to come through the tint untouched.
	active = &tinted;
}

// Pushes the active palette into the shared styles.
static void apply_palette(void) {
	lv_style_set_bg_color(&theme_style_screen, active->screen_bg);

	lv_style_set_bg_color(&theme_style_panel, active->panel);

	lv_style_set_bg_color(&theme_style_card, active->surface);
	lv_style_set_text_color(&theme_style_card, active->text_primary);

	lv_style_set_bg_color(&theme_style_card_pressed, active->surface_pressed);

	lv_style_set_bg_color(&theme_style_card_elevated, active->elevated);
	lv_style_set_text_color(&theme_style_card_elevated, active->text_primary);
	lv_style_set_border_color(&theme_style_card_elevated, active->border);

	lv_style_set_border_color(&theme_style_border, active->border);

	lv_style_set_text_color(&theme_style_text, active->text_primary);
	lv_style_set_text_color(&theme_style_text_dim, active->text_secondary);

	lv_style_set_image_recolor(&theme_style_icon, active->text_primary);

	// On a white card surface_pressed all but disappears as an "off" track.
	lv_style_set_bg_color(&theme_style_switch,
						  active->dark ? active->surface_pressed : lv_color_mix(active->text_secondary, active->surface, 100));
	lv_style_set_bg_color(&theme_style_switch_checked, active->accent);

	lv_style_set_bg_color(&theme_style_accent_bg, active->accent);
	lv_style_set_text_color(&theme_style_accent_ink, active->accent_ink);
	lv_style_set_image_recolor(&theme_style_accent_ink, active->accent_ink);
	lv_style_set_bg_color(&theme_style_slider_track, active->text_secondary);
}

static bool auto_mode;

static int config_hour(const char *key, int fallback) {
	int hour = (int)config_get_int("ui", key, fallback);
	return hour < 0 || hour > 23 ? fallback : hour;
}

// What the hour asks for, or `otherwise` while there is no telling.
static bool dark_by_clock(bool otherwise) {
	time_t now = time(NULL);
	struct tm local;
	if (!clock_is_set() || !localtime_r(&now, &local)) {
		return otherwise;
	}
	int from = config_hour("theme_light_from", 7);
	int to = config_hour("theme_light_to", 19);
	bool light = from <= to ? local.tm_hour >= from && local.tm_hour < to
							: local.tm_hour >= from || local.tm_hour < to;
	return !light;
}

void theme_init(void) {
	lv_style_init(&theme_style_screen);
	lv_style_set_bg_opa(&theme_style_screen, LV_OPA_COVER);

	lv_style_init(&theme_style_panel);
	lv_style_set_bg_opa(&theme_style_panel, LV_OPA_COVER);

	lv_style_init(&theme_style_card);
	lv_style_set_bg_opa(&theme_style_card, LV_OPA_COVER);

	lv_style_init(&theme_style_card_pressed);
	lv_style_set_bg_opa(&theme_style_card_pressed, LV_OPA_COVER);
	// The default theme grows a pressed button by a few pixels; on a list of
	// cards that reads as the row jumping out of the list, so pin it flat.
	lv_style_set_transform_width(&theme_style_card_pressed, 0);
	lv_style_set_transform_height(&theme_style_card_pressed, 0);

	lv_style_init(&theme_style_card_elevated);
	lv_style_set_bg_opa(&theme_style_card_elevated, LV_OPA_COVER);
	lv_style_set_border_width(&theme_style_card_elevated, 1);
	lv_style_set_border_opa(&theme_style_card_elevated, LV_OPA_COVER);

	lv_style_init(&theme_style_border);
	lv_style_set_border_width(&theme_style_border, 1);
	lv_style_set_border_opa(&theme_style_border, LV_OPA_COVER);

	lv_style_init(&theme_style_text);
	lv_style_init(&theme_style_text_dim);

	lv_style_init(&theme_style_icon);
	lv_style_set_image_recolor_opa(&theme_style_icon, LV_OPA_COVER);

	lv_style_init(&theme_style_switch);
	lv_style_set_bg_opa(&theme_style_switch, LV_OPA_COVER);
	lv_style_init(&theme_style_switch_checked);
	lv_style_set_bg_opa(&theme_style_switch_checked, LV_OPA_COVER);

	lv_style_init(&theme_style_accent_bg);
	lv_style_set_bg_opa(&theme_style_accent_bg, LV_OPA_COVER);
	lv_style_init(&theme_style_accent_ink);
	lv_style_set_image_recolor_opa(&theme_style_accent_ink, LV_OPA_COVER);
	lv_style_init(&theme_style_slider_track);
	lv_style_set_bg_opa(&theme_style_slider_track, LV_OPA_40);
	lv_style_set_radius(&theme_style_slider_track, LV_RADIUS_CIRCLE);

	// Whatever was chosen last time. Dark is the default for a first boot.
	dark_selected = config_get_bool("ui", "dark_theme", true);
	auto_mode = config_get_bool("ui", "theme_auto", false);
	if (auto_mode) {
		dark_selected = dark_by_clock(dark_selected);
		config_set_bool("ui", "dark_theme", dark_selected); // what the boot splash reads
	}

	// The accent as it was left; both palettes carry the same one.
	accent_index = (int)config_get_int("ui", "accent", 0);
	if (accent_index < 0 || accent_index >= THEME_ACCENT_COUNT) {
		accent_index = 0;
	}
	set_palette_accent(accent_index);

	dynamic_tint = config_get_bool("ui", "dynamic_tint", false);
	reduced_motion = config_get_bool("ui", "reduced_motion", false);

	rebuild_active();
	apply_palette();

	// The marker on the flash may be missing or older than these settings.
	bootlogo_follow(active->dark, accent_index);
}

void theme_apply_slider_knob(lv_obj_t *slider) {
	if (!slider) {
		return;
	}
	bool dark = theme()->dark;
	lv_obj_set_style_border_color(slider, dark ? lv_color_black() : lv_color_make(120, 120, 120), LV_PART_KNOB);
	lv_obj_set_style_border_opa(slider, dark ? LV_OPA_10 : LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_border_width(slider, dark ? 1 : 2, LV_PART_KNOB);
}

void theme_register_refresh(theme_refresh_cb_t cb) {
	if (!cb) {
		return;
	}

	if (refresh_cb_count == refresh_cb_capacity) {
		int wanted = refresh_cb_capacity ? refresh_cb_capacity * 2 : 16;
		theme_refresh_cb_t *grown = realloc(refresh_cbs, (size_t)wanted * sizeof(*grown));
		if (!grown) {
			// A device that cannot find a few dozen bytes has bigger problems,
			// but a registration must never be lost unnoticed.
			fprintf(stderr, "theme: out of memory for refresh callback number %d\n",
					refresh_cb_count + 1);
			return;
		}
		refresh_cbs = grown;
		refresh_cb_capacity = wanted;
	}

	refresh_cbs[refresh_cb_count++] = cb;
}

const theme_palette_t *theme(void) { return active; }

bool theme_is_dark(void) { return active->dark; }

static void refresh_artwork(lv_event_t *event) {
	lv_obj_t *image = lv_event_get_target_obj(event);
	const lv_image_dsc_t *src = lv_image_get_src(image);
	const lv_image_dsc_t *wanted = ribbon_icon_variant(src, theme_is_dark());
	if (wanted != src) lv_image_set_src(image, wanted);
}

void theme_bind_artwork(lv_obj_t *image, const lv_image_dsc_t *src) {
	lv_image_set_src(image, ribbon_icon_variant(src, theme_is_dark()));
	lv_obj_add_event_cb(image, refresh_artwork, LV_EVENT_STYLE_CHANGED, NULL);
}

bool theme_auto(void) { return auto_mode; }

void theme_auto_tick(void) {
	if (auto_mode && dark_by_clock(active->dark) != active->dark) {
		theme_toggle();
	}
}

static void auto_mode_save(bool on) {
	if (auto_mode != on) {
		auto_mode = on;
		config_set_bool("ui", "theme_auto", on);
		config_save();
	}
}

void theme_set_auto(bool on) {
	auto_mode_save(on);
	theme_auto_tick();
}

void theme_set_dark(bool dark) {
	auto_mode_save(false);
	if (active->dark == dark) {
		return;
	}
	theme_toggle();
}

// Which palette the pages on screen were last walked for.
//
// lv_obj_report_style_change(NULL) walks every object of every screen and
// refreshes each one against its whole subtree. The pages here are built at
// startup and stay built, so that is the entire interface -- thousands of
// objects -- for a change that moves nothing but colours, and it takes far
// longer than a frame: the finger is still on the switch when it starts.
//
// A colour is read out of the style at draw time, so the page in front of the
// user is the only one that has to be walked at the moment of the change. The
// pages behind it are walked the first time they are shown again, which is
// where a redraw was going to happen anyway.
static unsigned palette_generation = 1;

static struct screen_generation {
	lv_obj_t *screen;
	unsigned generation;
} *screen_gens;
static int screen_gen_count;
static int screen_gen_capacity;

// True when `screen` still carries an older palette than the one in force, and
// records it as walked for this one. A prebuilt screen may first be shown
// after the user has already changed appearance.
//
// An allocation that fails costs a walk per page change rather than a page
// with the wrong colours, which is why the failure is silent here.
static bool screen_is_stale(lv_obj_t *screen) {
	for (int i = 0; i < screen_gen_count; i++) {
		if (screen_gens[i].screen != screen) {
			continue;
		}
		if (screen_gens[i].generation == palette_generation) {
			return false;
		}
		screen_gens[i].generation = palette_generation;
		return true;
	}

	if (screen_gen_count == screen_gen_capacity) {
		int wanted = screen_gen_capacity ? screen_gen_capacity * 2 : 32;
		struct screen_generation *grown = realloc(screen_gens, (size_t)wanted * sizeof(*grown));
		if (!grown) {
			return true;
		}
		screen_gens = grown;
		screen_gen_capacity = wanted;
	}

	screen_gens[screen_gen_count].screen = screen;
	screen_gens[screen_gen_count].generation = palette_generation;
	screen_gen_count++;
	return true; // A prebuilt page may first open after a palette change.
}

// One tree, refreshed against the styles it carries. LV_STYLE_PROP_ANY takes
// the object's own properties and recurses into its children.
static void refresh_tree(lv_obj_t *obj) {
	if (obj) {
		lv_obj_refresh_style(obj, LV_PART_ANY, LV_STYLE_PROP_ANY);
	}
}

void theme_notify_screen_shown(lv_obj_t *screen) {
	if (screen && screen_is_stale(screen)) {
		refresh_tree(screen);
	}
}

// Repaints after a palette change: the page on screen and the three layers the
// status bar, the player sheet and the popups live on, then the callbacks,
// which catch what cannot be expressed as a shared style -- an icon recoloured
// at runtime, the blurred artwork behind the controls. Those run for every
// page, on screen or not, and cost about as much as one frame in total.
static void refresh_all(void) {
	palette_generation++;

	lv_obj_t *screen = lv_screen_active();
	screen_is_stale(screen);
	refresh_tree(screen);
	refresh_tree(lv_layer_top());
	refresh_tree(lv_layer_sys());
	refresh_tree(lv_layer_bottom());

	for (int i = 0; i < refresh_cb_count; i++) {
		refresh_cbs[i]();
	}
}

void theme_toggle(void) {
	dark_selected = !dark_selected;
	rebuild_active();
	apply_palette();

	config_set_bool("ui", "dark_theme", active->dark);
	config_save();

	// The boot logo follows the theme and the accent; see bootlogo.h.
	bootlogo_follow(active->dark, accent_index);

	refresh_all();
}

void theme_set_accent(int index) {
	if (index < 0 || index >= THEME_ACCENT_COUNT) {
		index = 0;
	}
	accent_index = index;
	set_palette_accent(index);
	rebuild_active(); // the tint is drawn from the accent, so it moves with it
	apply_palette();

	config_set_int("ui", "accent", index);
	config_save();

	bootlogo_follow(active->dark, accent_index);

	refresh_all();
}

bool theme_dynamic_tint(void) { return dynamic_tint; }

void theme_set_dynamic_tint(bool on) {
	if (dynamic_tint == on) {
		return;
	}
	dynamic_tint = on;
	rebuild_active();
	apply_palette();

	config_set_bool("ui", "dynamic_tint", on);
	config_save();

	refresh_all();
}

bool theme_reduced_motion(void) { return reduced_motion; }

void theme_set_reduced_motion(bool reduced) {
	if (reduced_motion == reduced) {
		return;
	}
	reduced_motion = reduced;
	config_set_bool("ui", "reduced_motion", reduced);
	config_save();
	refresh_all();
}
