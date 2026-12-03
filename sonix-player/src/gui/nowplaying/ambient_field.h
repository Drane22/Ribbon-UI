#ifndef AMBIENT_FIELD_H
#define AMBIENT_FIELD_H

#include <stdint.h>

// The Now Playing backdrop, drawn by hand into an RGB565 buffer.
//
// The panel shows 16-bit colour, and LVGL 9 no longer dithers gradients, so a
// dark gradient drawn with bg_grad shows as visible steps, 5 to 15 rows tall.
// This renderer works in 16 bits per channel and dithers with an 8x8 ordered
// (Bayer) matrix only at the last step, when the colour is reduced to 5:6:5. The
// steps become an even grain finer than one quantisation level, so the eye
// reads a smooth ramp.
//
// The picture is made of three layers:
//   1. a horizontal wash from `left` to `right` (smoothstep, so there is no
//      hard middle band),
//   2. a soft radial glow of `glow` behind the artwork, with a (1 - d^2/r^2)^2
//      falloff, which has no visible edge,
//   3. a vertical fade to `floor` between `fade_from` and `fade_to` (permille
//      of the height), which keeps the controls on a dark ground.
typedef struct {
	uint32_t left, right; // 0xRRGGBB at the left and right edges
	uint32_t glow;		  // 0xRRGGBB at the glow's centre
	uint8_t glow_strength; // 0 (no glow) .. 255 (full colour at the centre)
	int glow_cx, glow_cy;  // glow centre in pixels
	int glow_r;			   // glow radius in pixels
	uint32_t floor;		   // 0xRRGGBB the bottom fades to
	uint16_t fade_from;	   // permille of the height where the fade starts
	uint16_t fade_to;	   // permille of the height where `floor` is reached
} ambient_field_spec_t;

// Renders `spec` into `dst` (RGB565, `stride_px` pixels per row).
void ambient_field_render(uint16_t *dst, int w, int h, int stride_px, const ambient_field_spec_t *spec);

#endif /* AMBIENT_FIELD_H */
