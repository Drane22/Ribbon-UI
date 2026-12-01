#ifndef BOOTPROGRESS_H
#define BOOTPROGRESS_H

// How far the player is through starting, for the start-up mark (bootsplash.c
// writes "HiBy" in step with it).
//
// The main thread marks real milestones as it passes them. Between two marks
// the estimate advances at the pace the same stretch took on the previous
// boot, remembered in the config, so the ribbon writes evenly instead of
// jumping at each milestone and stalling between them. It never goes
// backwards, and it never reaches the next milestone before the main thread
// does.

typedef enum {
	BOOT_STEP_FONTS = 0,  // fonts loaded
	BOOT_STEP_DISPLAY,	  // the panel and the touch screen opened
	BOOT_STEP_SERVICES,	  // system services started
	BOOT_STEP_LIBRARY,	  // the music library and the other databases open
	BOOT_STEP_INTERFACE,  // every page built
	BOOT_STEP_READY,	  // about to draw the first frame
	BOOT_STEP_COUNT
} boot_step_t;

// Starts the clock and reads the previous boot's timings. After config_init().
void bootprogress_begin(void);

// The main thread has reached `step`. Later steps imply the earlier ones.
void bootprogress_mark(boot_step_t step);

// 0..1, safe from any thread.
float bootprogress_estimate(void);

// Keeps this boot's timings for the next one: set in the config, which is
// written the next time anything saves it -- never a flash write of its own.
void bootprogress_remember(void);

#endif // BOOTPROGRESS_H
