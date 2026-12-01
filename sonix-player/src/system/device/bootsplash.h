#ifndef BOOTSPLASH_H
#define BOOTSPLASH_H

#include <stdbool.h>

// The start-up mark, kept alive while the player starts.
//
// The firmware shows the boot logo (frame 0 of the mark, see bootmark.h) long
// before the player runs, and the player then spends a few seconds building
// its interface before LVGL draws anything: on the device the logo used to
// sit frozen for that whole time. From bootsplash_start() a thread of its own
// animates the mark straight into the framebuffer, starting from exactly the
// picture the logo shows, until bootsplash_finish(), right before the first
// LVGL frame; startup_anim.c then carries on from the same moment.
//
// The thread touches nothing but its own mapping of /dev/fb0 and the mark's
// own memory. A no-op on the host build, where start-up takes a blink.

// Starts the thread when the animation is wanted: the start-up animation is
// on and no custom boot logo replaces the mark. Reads the theme from the
// config, so after config_init().
void bootsplash_start(void);

// Stops the thread and waits for it. Returns how much of the word it had
// written (0..1), for startup_anim to continue from, or 0 when it never ran.
// Leaves its last frame on screen on the framebuffer page LVGL's first frame
// is not drawn into, so that frame does not tear.
float bootsplash_finish(void);

#include "src/gui/shell/bootmark.h"
// The mark the splash drew, handed over so startup_anim does not spend the
// time working it out again: the caller owns it. NULL when there is none.
bootmark_t *bootsplash_take_mark(void);

#endif // BOOTSPLASH_H
