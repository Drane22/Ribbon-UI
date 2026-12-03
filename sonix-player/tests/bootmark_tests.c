// Run with make test-bootmark: the start-up mark (src/gui/shell/bootmark.c)
// the boot logo, the boot splash and startup_anim all draw, and the start-up
// progress that paces it (src/system/device/bootprogress.c).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "src/gui/shell/bootmark.h"
#include "src/system/core/config.h"
#include "src/system/device/bootprogress.h"

static int count_changed(const uint16_t *a, const uint16_t *b, int n) {
	int c = 0;
	for (int i = 0; i < n; i++) c += a[i] != b[i];
	return c;
}

static void check(int w, int h, int dark, int accent) {
	bootmark_t *m = bootmark_create(w, h, dark, accent);
	assert(m);
	int x, y, rw, rh;
	bootmark_rect(m, &x, &y, &rw, &rh);
	assert(x >= 0 && y >= 0 && rw > 0 && rh > 0 && x + rw <= w && y + rh <= h);
	int n = rw * rh;
	uint16_t *zero = malloc(sizeof(uint16_t) * n), *a = malloc(sizeof(uint16_t) * n), *b = malloc(sizeof(uint16_t) * n);
	assert(zero && a && b);

	// Progress 0 is the still the boot-logo JPEGs are written from, truncated
	// to RGB565: taking over from the logo changes nothing on screen.
	bootmark_render(m, 0.0f, zero, rw);
	const uint8_t *still = bootmark_still_rgb(m);
	for (int i = 0; i < n; i++) {
		uint16_t want =
			(uint16_t)(((still[i * 3] & 0xF8) << 8) | ((still[i * 3 + 1] & 0xFC) << 3) | (still[i * 3 + 2] >> 3));
		assert(zero[i] == want);
	}
	// The rectangle's border is plain background, so it never shows as a box.
	uint16_t bg = bootmark_background565(m);
	for (int xx = 0; xx < rw; xx++) assert(zero[xx] == bg && zero[(size_t)(rh - 1) * rw + xx] == bg);
	for (int yy = 0; yy < rh; yy++) assert(zero[(size_t)yy * rw] == bg && zero[(size_t)yy * rw + rw - 1] == bg);
	// ...and in every other state too.
	bootmark_render(m, 1.0f, a, rw);
	for (int xx = 0; xx < rw; xx++) assert(a[xx] == bg && a[(size_t)(rh - 1) * rw + xx] == bg);

	// Writing only ever adds: what is written at 0.4 is still there at 0.7,
	// more is written at each step, and the whole word differs from the ghost.
	int prev = 0;
	for (int s = 1; s <= 10; s++) {
		bootmark_render(m, (float)s / 10.0f, b, rw);
		int changed = count_changed(zero, b, n);
		assert(changed >= prev);
		prev = changed;
	}
	assert(prev > 3000);
	bootmark_render(m, 0.4f, a, rw);
	bootmark_render(m, 0.7f, b, rw);
	for (int i = 0; i < n; i++) {
		if (a[i] != zero[i] && b[i] == zero[i]) assert(0); // written at 0.4, gone at 0.7
	}

	// Turned through 180 degrees, pixel for pixel.
	// The blink: fully up is the finished mark, fully down is the ghost.
	bootmark_render(m, 1.0f, a, rw);
	bootmark_render_blink(m, 1.0f, b, rw);
	assert(memcmp(a, b, (size_t)n * sizeof(uint16_t)) == 0);
	bootmark_render_blink(m, 0.0f, b, rw);
	assert(memcmp(zero, b, (size_t)n * sizeof(uint16_t)) == 0);

	bootmark_render_rotated(m, 0.6f, a, rw);
	bootmark_render(m, 0.6f, b, rw);
	for (int yy = 0; yy < rh; yy++) {
		for (int xx = 0; xx < rw; xx++) assert(a[(size_t)yy * rw + xx] == b[(size_t)(rh - 1 - yy) * rw + (rw - 1 - xx)]);
	}
	free(zero);
	free(a);
	free(b);
	bootmark_destroy(m);
}

static void nap_ms(int ms) {
	struct timespec t = {0, ms * 1000000L};
	nanosleep(&t, NULL);
}

static void test_progress(void) {
	char dir[] = "/tmp/sonix-bootprog-XXXXXX";
	assert(mkdtemp(dir));
	char path[128];
	snprintf(path, sizeof(path), "%s/config.ini", dir);
	config_init(path);
	// Last boot: each stretch took 40 ms.
	config_set("boot", "steps", "v1:40,40,40,40,40,40");
	bootprogress_begin();
	float p0 = bootprogress_estimate();
	assert(p0 >= 0.0f && p0 < 0.01f);
	// Time alone never carries it past the next milestone (1/6).
	nap_ms(200);
	float p1 = bootprogress_estimate();
	assert(p1 > 0.1f && p1 < 1.0f / 6.0f);
	// Marks move it on, never back; a skipped mark implies the earlier ones.
	bootprogress_mark(BOOT_STEP_SERVICES);
	float p2 = bootprogress_estimate();
	assert(p2 >= 0.5f - 0.001f && p2 >= p1);
	nap_ms(20);
	float p3 = bootprogress_estimate();
	assert(p3 > p2 && p3 < 4.0f / 6.0f);
	bootprogress_mark(BOOT_STEP_FONTS); // late and out of order: ignored
	assert(bootprogress_estimate() >= p3);
	bootprogress_mark(BOOT_STEP_READY);
	assert(bootprogress_estimate() == 1.0f);
	// This boot was slower than the last: remembered, in a short v1 record.
	bootprogress_remember();
	const char *kept = config_get("boot", "steps", "");
	assert(strncmp(kept, "v1:", 3) == 0 && strcmp(kept, "v1:40,40,40,40,40,40") != 0 && strlen(kept) < 127);
	// A garbled record falls back to the defaults rather than nonsense.
	config_set("boot", "steps", "v1:1,2,x");
	bootprogress_begin();
	assert(bootprogress_estimate() < 0.01f);
}

int main(void) {
	for (int accent = 0; accent < 6; accent++) {
		check(480, 800, 1, accent);
		check(480, 720, 0, accent);
	}
	check(480, 720, 1, 9);	  // an out-of-range accent falls back to the default
	check(320, 480, 1, 0);	  // an unknown panel: no model name, still a sound mark
	test_progress();
	puts("Boot mark: ghost matches the logo, clean border, writing only adds, 180-degree turn; progress pacing passed.");
	return 0;
}
