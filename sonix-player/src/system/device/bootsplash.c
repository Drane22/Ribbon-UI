#include "bootsplash.h"

#include "src/gui/shell/bootmark.h"
#include "src/system/core/config.h"
#include "src/system/device/bootlogo.h"
#include "src/system/device/bootprogress.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef HOST_BUILD
#include <fcntl.h>
#include <linux/fb.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#define FRAME_MS 40 // 25 frames a second: plenty for a slow sheen, and half the CPU of 50

#ifdef HOST_BUILD

void bootsplash_start(void) {}
float bootsplash_finish(void) { return 0.0f; }
bootmark_t *bootsplash_take_mark(void) { return NULL; }

#else

static pthread_t thread;
static bool running;
static atomic_bool stop;
static float reached; // how much of the word is written, set by the thread before it ends

static int fd = -1;
static uint8_t *mem;
static size_t map_size, page_size;
static struct fb_var_screeninfo var;
static int pages;
static bootmark_t *mark;
static bool turned, want_dark;
static int want_accent;

// Both pages the same as the player will ask for them (main.c's
// try_panned_display), so its own mode set changes nothing that is showing.
static bool fb_open(void) {
	fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0) return false;
	struct fb_fix_screeninfo fix;
	if (var.bits_per_pixel != 16 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0 || fix.line_length != var.xres * 2) {
		return false;
	}
	struct fb_var_screeninfo two = var;
	two.yres_virtual = two.yres * 2;
	two.xres_virtual = two.xres;
	two.yoffset = 0;
	if (ioctl(fd, FBIOPUT_VSCREENINFO, &two) == 0) ioctl(fd, FBIOGET_VSCREENINFO, &var);
	ioctl(fd, FBIOGET_FSCREENINFO, &fix);
	page_size = (size_t)fix.line_length * var.yres;
	pages = var.yres_virtual >= var.yres * 2 && fix.smem_len >= page_size * 2 ? 2 : 1;
	map_size = page_size * (size_t)pages;
	mem = mmap(NULL, map_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mem == MAP_FAILED) {
		mem = NULL;
		return false;
	}
	return true;
}

static void fb_close(void) {
	if (mem) munmap(mem, map_size);
	mem = NULL;
	if (fd >= 0) close(fd);
	fd = -1;
}

static uint16_t *page_px(int page) { return (uint16_t *)(mem + (size_t)page * page_size); }

static void draw_mark(int page, float t) {
	int x, y, w, h;
	bootmark_rect(mark, &x, &y, &w, &h);
	int W = (int)var.xres, H = (int)var.yres;
	uint16_t *px = page_px(page);
	if (turned) {
		bootmark_render_rotated(mark, t, px + (size_t)(H - y - h) * W + (W - x - w), W);
	} else {
		bootmark_render(mark, t, px + (size_t)y * W + x, W);
	}
}

static void pan(int page) {
	var.yoffset = page ? var.yres : 0;
	ioctl(fd, FBIOPAN_DISPLAY, &var);
}

static void *splash_main(void *unused) {
	(void)unused;
	// Worked out here, not on the main thread, which has the interface to build.
	mark = bootmark_create((int)var.xres, (int)var.yres, want_dark, want_accent);
	if (!mark) return NULL;
	// Frame 0 on every page: the same picture the boot logo shows, so taking
	// over from it changes nothing on screen.
	uint16_t bg = bootmark_background565(mark);
	for (int p = 0; p < pages; p++) {
		uint16_t *px = page_px(p);
		for (size_t i = 0; i < page_size / 2; i++) px[i] = bg;
		draw_mark(p, 0.0f);
	}
	pan(0);
	int shown = 0;
	float t = 0.0f; // how much of the word is written on screen
	while (!atomic_load(&stop)) {
		struct timespec nap = {0, FRAME_MS * 1000000L};
		nanosleep(&nap, NULL);
		// The pen follows the real progress, a little behind it, so its pace
		// stays smooth when a milestone lands early.
		float target = bootprogress_estimate();
		float next = t + (target - t) * 0.35f;
		if (next - t < 0.0005f) continue; // nothing new to write: no frame, no CPU
		t = next;
		int back = pages == 2 ? 1 - shown : 0;
		draw_mark(back, t);
		if (pages == 2) {
			pan(back); // latched on vsync: no tearing
			shown = back;
		}
	}
	// Hand over with the last frame on the page LVGL's first frame will NOT
	// be drawn into, and that page on screen. Upright, LVGL renders straight
	// into the first page; turned, main.c copies its frame into the second
	// (it believes the first is showing). Either way nothing half-drawn shows.
	int last = turned ? 0 : 1;
	if (pages == 2 && shown != last) {
		draw_mark(last, t);
		pan(last);
	}
	reached = t;
	return NULL;
}

void bootsplash_start(void) {
	if (running || config_get_int("ui", "startup_animation", 1) == 0 || bootlogo_has_custom()) return;
	if (!fb_open()) {
		fb_close();
		return;
	}
	want_dark = config_get_bool("ui", "dark_theme", true);
	want_accent = (int)config_get_int("ui", "accent", 0);
	turned = config_get_int("screen", "rotate_180", 0) != 0;
	atomic_store(&stop, false);
	reached = 0.0f;
	if (pthread_create(&thread, NULL, splash_main, NULL) != 0) {
		fb_close();
		return;
	}
	running = true;
	printf("bootsplash: animating the mark while the player starts\n");
}

float bootsplash_finish(void) {
	if (!running) return 0.0f;
	atomic_store(&stop, true);
	pthread_join(thread, NULL);
	running = false;
	fb_close(); // the mark itself is kept for startup_anim (bootsplash_take_mark)
	printf("bootsplash: handed over with %.0f%% of the word written\n", (double)reached * 100.0);
	return reached;
}

bootmark_t *bootsplash_take_mark(void) {
	bootmark_t *m = running ? NULL : mark;
	if (m) mark = NULL;
	return m;
}

#endif
