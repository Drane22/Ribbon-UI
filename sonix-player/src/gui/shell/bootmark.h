#ifndef BOOTMARK_H
#define BOOTMARK_H

#include <stdbool.h>
#include <stdint.h>

// The start-up mark, in dots: a broad ribbon of halftone dots that switches
// on along its length, then the word RIBBON in 5x7 dot-matrix letters under
// it, with the "ʀɪʙʙᴏɴ ᴜɪ · ʀ1" tag quietly underneath. Lit dots take the
// Ribbon spectrum, dithered dot to dot. How much is lit follows the player's
// real start-up progress (bootprogress.h); the finished mark blinks before
// it dissolves into Home (bootmark_render_blink).
//
// Plain C and no LVGL, because three things draw it and must draw it alike:
//   * tools/bootlogo_frames.c renders progress 0 -- the ghost and the model
//     tag -- into the boot-logo JPEGs the firmware shows before the player
//     runs (sonix-packer/assets/*/etc/boot-logo);
//   * bootsplash.c writes the word into the framebuffer while the player is
//     still starting, over exactly that picture;
//   * startup_anim.c finishes the word in LVGL and dissolves it into Home.
//
// The stroke is worked out once (bootmark_create) into per-pixel colours and
// thresholds; a frame is then one comparison per pixel of the mark's
// rectangle, with no geometry at all.

typedef struct bootmark bootmark_t;

// For a screen of `w` x `h` (the model name is chosen by the height: 800 the
// R1, 720 the R3 Pro II, anything else none), the theme and the accent (0-5,
// theme.c's order). NULL when out of memory.
bootmark_t *bootmark_create(int w, int h, bool dark, int accent);
void bootmark_destroy(bootmark_t *m);

// The flat colour around the mark (RGB565 and 0xRRGGBB).
uint16_t bootmark_background565(const bootmark_t *m);
uint32_t bootmark_background_rgb(const bootmark_t *m);

// The rectangle the mark is drawn in, on the screen.
void bootmark_rect(const bootmark_t *m, int *x, int *y, int *w, int *h);

// Draws the mark with `progress` (0..1) of the word written: the rectangle's
// pixels, RGB565, into `dst`, `stride` pixels apart row to row. Everything
// outside the rectangle is plain background.
void bootmark_render(const bootmark_t *m, float progress, uint16_t *dst, int stride);

// The same, turned through 180 degrees, for a screen shown upside down:
// `dst` is the rectangle's top-left as it lands on the turned screen.
void bootmark_render_rotated(const bootmark_t *m, float progress, uint16_t *dst, int stride);

// The finished mark with its dots at `level` (0 = back to unlit, 1 = fully
// lit), for the blink at the end.
void bootmark_render_blink(const bootmark_t *m, float level, uint16_t *dst, int stride);

// Progress 0 at full precision, 3 bytes a pixel over the rectangle, for
// tools/bootlogo_frames.c, which writes the boot-logo JPEGs.
const uint8_t *bootmark_still_rgb(const bootmark_t *m);

#endif // BOOTMARK_H
