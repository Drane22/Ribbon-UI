#include "bootprogress.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "src/system/core/config.h"

// What each stretch took on a device with no history yet, in ms: about five
// seconds in all, as measured on an R1 before the boot splash existed.
static const int DEFAULT_MS[BOOT_STEP_COUNT] = {400, 200, 800, 400, 2500, 700};

static long long start_ms;
static int expect_ms[BOOT_STEP_COUNT];
static float edge[BOOT_STEP_COUNT + 1]; // the fraction reached at each milestone
static atomic_int reached = -1;			// the last milestone passed
// When each milestone was passed, in ms since bootprogress_begin(). 32 bits
// on purpose: the X1600 is MIPS32, which has no 64-bit atomics without
// libatomic, and a start-up longer than 24 days is not something to plan for.
static atomic_int mark_ms[BOOT_STEP_COUNT];
static atomic_int shown_milli; // the highest estimate handed out, so it never goes back

static long long now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// "[boot] steps = v1:400,200,800,400,2500,700" (well under 127 characters).
static bool parse_steps(const char *s, int *out) {
	if (!s || strncmp(s, "v1:", 3) != 0) return false;
	s += 3;
	for (int i = 0; i < BOOT_STEP_COUNT; i++) {
		char *end;
		long v = strtol(s, &end, 10);
		if (end == s || v < 0 || v > 60000) return false;
		out[i] = (int)v;
		if (i + 1 < BOOT_STEP_COUNT) {
			if (*end != ',') return false;
			s = end + 1;
		} else if (*end != '\0') {
			return false;
		}
	}
	return true;
}

void bootprogress_begin(void) {
	start_ms = now_ms();
	if (!parse_steps(config_get("boot", "steps", NULL), expect_ms)) memcpy(expect_ms, DEFAULT_MS, sizeof(expect_ms));
	long total = 0;
	for (int i = 0; i < BOOT_STEP_COUNT; i++) {
		if (expect_ms[i] < 20) expect_ms[i] = 20; // every stretch gets some ink
		total += expect_ms[i];
	}
	long run = 0;
	edge[0] = 0.0f;
	for (int i = 0; i < BOOT_STEP_COUNT; i++) {
		run += expect_ms[i];
		edge[i + 1] = (float)run / (float)total;
	}
	atomic_store(&reached, -1);
	atomic_store(&shown_milli, 0);
	for (int i = 0; i < BOOT_STEP_COUNT; i++) atomic_store(&mark_ms[i], 0);
}

void bootprogress_mark(boot_step_t step) {
	if (step < 0 || step >= BOOT_STEP_COUNT) return;
	int t = (int)(now_ms() - start_ms);
	for (int i = atomic_load(&reached) + 1; i <= (int)step; i++) atomic_store(&mark_ms[i], t);
	if ((int)step > atomic_load(&reached)) atomic_store(&reached, (int)step);
}

float bootprogress_estimate(void) {
	int done = atomic_load(&reached); // milestones 0..done passed
	if (done >= BOOT_STEP_COUNT - 1) return 1.0f;
	int cur = done + 1; // the stretch under way
	long long since = start_ms + (done >= 0 ? atomic_load(&mark_ms[done]) : 0);
	float k = (float)(now_ms() - since) / (float)expect_ms[cur];
	// Eases towards the next milestone and stops short of it: if this stretch
	// runs long, the ribbon slows down instead of waiting at the line.
	float into = k < 0 ? 0 : 0.92f * (1.0f - 1.0f / (1.0f + 1.6f * k));
	float p = edge[cur] + (edge[cur + 1] - edge[cur]) * into;
	int milli = (int)(p * 1000.0f);
	int prev = atomic_load(&shown_milli);
	while (milli > prev && !atomic_compare_exchange_weak(&shown_milli, &prev, milli)) {
	}
	return (float)(milli > prev ? milli : prev) / 1000.0f;
}

void bootprogress_remember(void) {
	if (atomic_load(&reached) < BOOT_STEP_COUNT - 1) return;
	int took[BOOT_STEP_COUNT];
	long long prev = 0;
	bool changed = false;
	for (int i = 0; i < BOOT_STEP_COUNT; i++) {
		long long t = atomic_load(&mark_ms[i]);
		took[i] = (int)(t - prev < 0 ? 0 : (t - prev > 60000 ? 60000 : t - prev));
		prev = t;
		// Only a real change is worth keeping: the config is not rewritten
		// for every boot that took a few ms more or less.
		int d = took[i] - expect_ms[i];
		if (d < 0) d = -d;
		if (d > expect_ms[i] / 5 + 50) changed = true;
	}
	char buf[96];
	snprintf(buf, sizeof(buf), "v1:%d,%d,%d,%d,%d,%d", took[0], took[1], took[2], took[3], took[4], took[5]);
	printf("boot: %s ms (fonts, display, services, library, interface, ready)%s\n", buf + 3,
		   changed ? ", kept for the next start" : "");
	if (changed) config_set("boot", "steps", buf);
}
