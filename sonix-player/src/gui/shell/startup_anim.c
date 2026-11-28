#include "startup_anim.h"

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"

static lv_obj_t *overlay, *ribbon_clip;
static bool played_this_boot;

bool startup_anim_enabled(void) { return config_get_int("ui", "startup_animation", 1) != 0; }

void startup_anim_set_enabled(bool enabled) {
	config_set_int("ui", "startup_animation", enabled);
	config_save();
}

static void frame(void *obj, int32_t ms) {
	// Unroll from left to right, hold the completed mark, then reveal Home.
	int t = LV_CLAMP(0, ms, 760);
	int left = 760 - t;
	lv_obj_set_width(ribbon_clip, 40 + 88 * (760 * 760 - left * left) / (760 * 760));
	lv_obj_set_style_opa(obj, LV_CLAMP(0, (1400 - ms) * 255 / 220, 255), 0);
}

static void done(lv_anim_t *a) {
	(void)a;
	lv_obj_delete(overlay);
	overlay = NULL;
}

void startup_anim_start(const gui_config_t *cfg) {
	if (played_this_boot || !startup_anim_enabled()) return;
	played_this_boot = true;
	overlay = lv_obj_create(lv_layer_sys());
	lv_obj_remove_style_all(overlay);
	lv_obj_set_size(overlay, cfg->screen_width, cfg->screen_height);
	lv_obj_set_style_bg_color(overlay, lv_color_hex(theme_is_dark() ? 0x151825 : 0xf4f3fa), 0);
	lv_obj_set_scrollable(overlay, false);
	lv_obj_set_style_bg_opa(overlay, LV_OPA_COVER, 0);
	ribbon_clip = lv_obj_create(overlay);
	lv_obj_remove_style_all(ribbon_clip);
	lv_obj_set_size(ribbon_clip, 40, 128);
	lv_obj_set_pos(ribbon_clip, cfg->screen_width / 2 - 64, cfg->screen_height / 2 - 99);
	lv_obj_set_scrollable(ribbon_clip, false);
	lv_obj_t *ribbon = lv_image_create(ribbon_clip);
	lv_image_set_src(ribbon, &icon_ribbon_boot);
	lv_obj_set_style_image_recolor(ribbon, theme()->accent, 0);
	lv_obj_set_style_image_recolor_opa(ribbon, LV_OPA_20, 0);

	lv_obj_t *wordmark = lv_label_create(overlay);
	lv_label_set_text(wordmark, "HiBy");
	lv_obj_set_style_text_font(wordmark, &font_ui_28_bold, 0);
	lv_obj_set_style_text_color(wordmark, lv_color_hex(theme_is_dark() ? 0xf2f3ff : 0x20243b), 0);
	lv_obj_align(wordmark, LV_ALIGN_CENTER, 0, 32);

	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, overlay);
	lv_anim_set_exec_cb(&a, frame);
	lv_anim_set_values(&a, 0, 1400);
	lv_anim_set_duration(&a, 1400);
	lv_anim_set_completed_cb(&a, done);
	lv_anim_start(&a);
}
