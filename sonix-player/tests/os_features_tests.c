// Host tests for the per-output sound profiles (soundprofile.c) and the sleep
// timer's countdown, fade and finish-track switches (sleeptimer.c).
//
// The DSP and the audio core are stubbed with plain variables: what is under
// test is which output's sound ends up live, and what lands in the config.
// The config is the real one, in a temporary directory. The clock is faked
// (clock_gettime is interposed below) so a stretch can run out without waiting.

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "src/system/audio/alsa-controls.h"
#include "src/system/audio/audio.h"
#include "src/system/audio/eq.h"
#include "src/system/audio/soundprofile.h"
#include "src/system/core/config.h"
#include "src/system/playback/sleeptimer.h"

// ---- fake clock ------------------------------------------------------------

static long long fake_ms = 1000000;

int clock_gettime(clockid_t clk, struct timespec *ts) {
	(void)clk;
	ts->tv_sec = (time_t)(fake_ms / 1000);
	ts->tv_nsec = (long)(fake_ms % 1000) * 1000000L;
	return 0;
}

// ---- stubbed DSP / audio ---------------------------------------------------

static struct {
	bool bit_perfect;
	bool eq_on;
	int eq_width;
	int eq[EQ_BANDS];
	bool peq_on;
	bool mseb_on;
	int mseb[MSEB_BANDS];
	int mseb_range;
	bool xf_on;
	int xf_level;
	bool bal_on;
	int bal;
	bool mono;
} dsp = {.eq_width = EQ_WIDTH_NORMAL, .mseb_range = 40, .xf_level = CROSSFEED_LEVEL_DEFAULT};

static volume_output_t live_output = VOLUME_OUTPUT_PHONES;

void audio_set_bit_perfect(bool on) { dsp.bit_perfect = on; }
bool audio_get_bit_perfect(void) { return dsp.bit_perfect; }
void eq_set_enabled(bool on) { dsp.eq_on = on; }
bool eq_get_enabled(void) { return dsp.eq_on; }
void eq_set_band_tenths(int band, int tenths) { dsp.eq[band] = tenths; }
int eq_get_band_tenths(int band) { return dsp.eq[band]; }
void eq_save(void) {}
void eq_set_width(int width) { dsp.eq_width = width; }
int eq_get_width(void) { return dsp.eq_width; }
void peq_set_enabled(bool on) { dsp.peq_on = on; }
bool peq_get_enabled(void) { return dsp.peq_on; }
void mseb_set_enabled(bool on) { dsp.mseb_on = on; }
bool mseb_get_enabled(void) { return dsp.mseb_on; }
void mseb_set_value(int band, int value) { dsp.mseb[band] = value; }
int mseb_get_value(int band) { return dsp.mseb[band]; }
void mseb_save(void) {}
int mseb_get_range(void) { return dsp.mseb_range; }
void mseb_set_range(int range) { dsp.mseb_range = range; }
void crossfeed_set_enabled(bool on) { dsp.xf_on = on; }
bool crossfeed_get_enabled(void) { return dsp.xf_on; }
void crossfeed_set_level(int percent) { dsp.xf_level = percent; }
int crossfeed_get_level(void) { return dsp.xf_level; }
void balance_set_enabled(bool on) { dsp.bal_on = on; }
bool balance_get_enabled(void) { return dsp.bal_on; }
void balance_set_value(int tenths) { dsp.bal = tenths; }
int balance_get_value(void) { return dsp.bal; }
void mono_set_enabled(bool on) { dsp.mono = on; }
bool mono_get_enabled(void) { return dsp.mono; }
volume_output_t volume_profile_output(void) { return live_output; }

// ---- helpers ---------------------------------------------------------------

static char cfg_path[256];

static void fresh_config(void) {
	char dir[] = "/tmp/sonix-osfeat-XXXXXX";
	assert(mkdtemp(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	config_init(cfg_path); // false for a file not written yet
}

static void reload_config(void) {
	assert(config_save());
	config_init(cfg_path); // false for a file not written yet
}

static void set_sound(int seed, bool bit_perfect) {
	dsp.bit_perfect = bit_perfect;
	dsp.eq_on = seed & 1;
	dsp.eq_width = seed % EQ_WIDTHS;
	for (int i = 0; i < EQ_BANDS; i++) dsp.eq[i] = (seed * 7 + i * 13) % 241 - 120;
	dsp.peq_on = seed & 2;
	dsp.mseb_on = seed & 4;
	for (int i = 0; i < MSEB_BANDS; i++) dsp.mseb[i] = (seed * 11 + i * 3) % 81 - 40;
	dsp.xf_on = seed & 8;
	dsp.xf_level = CROSSFEED_LEVEL_MIN + (seed * 5) % (CROSSFEED_LEVEL_MAX - CROSSFEED_LEVEL_MIN + 1);
	dsp.bal_on = seed & 16;
	dsp.bal = (seed * 17) % 401 - 200;
	dsp.mono = seed & 32;
}

static void assert_sound(int seed, bool bit_perfect) {
	typeof(dsp) actual = dsp;
	set_sound(seed, bit_perfect);
	typeof(dsp) expect = dsp;
	dsp = actual;
	assert(dsp.bit_perfect == expect.bit_perfect);
	assert(dsp.eq_on == expect.eq_on);
	assert(dsp.eq_width == expect.eq_width);
	assert(memcmp(dsp.eq, expect.eq, sizeof(dsp.eq)) == 0);
	assert(dsp.peq_on == expect.peq_on);
	assert(dsp.mseb_on == expect.mseb_on);
	assert(memcmp(dsp.mseb, expect.mseb, sizeof(dsp.mseb)) == 0);
	assert(dsp.xf_on == expect.xf_on);
	assert(dsp.xf_level == expect.xf_level);
	assert(dsp.bal_on == expect.bal_on);
	assert(dsp.bal == expect.bal);
	assert(dsp.mono == expect.mono);
}

static void assert_records_compact(void) {
	static const char *const prefixes[] = {"out_", "eq_", "mseb_"};
	for (int o = 0; o < VOLUME_OUTPUT_COUNT; o++) {
		for (int p = 0; p < 3; p++) {
			char key[16];
			snprintf(key, sizeof(key), "%s%d", prefixes[p], o);
			const char *v = config_get("soundprofile", key, NULL);
			if (!v) continue;
			assert(strncmp(v, "v1:", 3) == 0);
			assert(strlen(v) < 127);
		}
	}
}

// ---- sound profiles --------------------------------------------------------

static void test_profiles_off_by_default(void) {
	fresh_config();
	soundprofile_init();
	assert(!soundprofile_enabled());
	set_sound(3, false);
	soundprofile_sync_output(VOLUME_OUTPUT_USB);
	assert_sound(3, false); // nothing swapped while the option is off
	assert(config_get("soundprofile", "out_2", NULL) == NULL);
}

static void test_profiles_follow_output(void) {
	fresh_config();
	soundprofile_init();
	live_output = VOLUME_OUTPUT_PHONES;
	set_sound(5, false);
	soundprofile_set_enabled(true);
	assert(config_get_int("audio", "sound_profiles", 0) == 1);

	// First visit to USB starts from the sound in hand...
	live_output = VOLUME_OUTPUT_USB;
	soundprofile_switch_output(VOLUME_OUTPUT_PHONES, VOLUME_OUTPUT_USB);
	assert_sound(5, false);
	// ...and what is set there stays there.
	set_sound(42, true);
	soundprofile_persist_current();

	live_output = VOLUME_OUTPUT_PHONES;
	soundprofile_switch_output(VOLUME_OUTPUT_USB, VOLUME_OUTPUT_PHONES);
	assert_sound(5, false);
	assert(config_get_int("audio", "bit_perfect", -1) == 0);

	live_output = VOLUME_OUTPUT_USB;
	soundprofile_switch_output(VOLUME_OUTPUT_PHONES, VOLUME_OUTPUT_USB);
	assert_sound(42, true);
	assert(config_get_int("audio", "bit_perfect", -1) == 1);

	// Unpersisted edits are still kept: leaving captures the live sound.
	set_sound(17, false);
	live_output = VOLUME_OUTPUT_BLUETOOTH;
	soundprofile_switch_output(VOLUME_OUTPUT_USB, VOLUME_OUTPUT_BLUETOOTH);
	assert_sound(17, false); // Bluetooth's first visit
	set_sound(60, false);
	live_output = VOLUME_OUTPUT_USB;
	soundprofile_switch_output(VOLUME_OUTPUT_BLUETOOTH, VOLUME_OUTPUT_USB);
	assert_sound(17, false);

	// Syncing to the output that already owns the sound changes nothing.
	set_sound(23, false);
	soundprofile_sync_output(VOLUME_OUTPUT_USB);
	assert_sound(23, false);
	assert_records_compact();
}

static void test_profiles_survive_restart(void) {
	fresh_config();
	soundprofile_init();
	live_output = VOLUME_OUTPUT_PHONES;
	set_sound(9, false);
	soundprofile_set_enabled(true);
	live_output = VOLUME_OUTPUT_BALANCED;
	soundprofile_sync_output(VOLUME_OUTPUT_BALANCED);
	set_sound(30, true);
	soundprofile_persist_current();

	reload_config();
	soundprofile_init();
	assert(soundprofile_enabled());
	// Boot on the balanced socket, where the live sound was saved: no swap.
	soundprofile_sync_output(VOLUME_OUTPUT_BALANCED);
	assert_sound(30, true);
	// Boot-time move to 3.5 mm gets that output's own sound back.
	soundprofile_sync_output(VOLUME_OUTPUT_PHONES);
	assert_sound(9, false);
}

static void test_profiles_extremes_fit(void) {
	fresh_config();
	soundprofile_init();
	live_output = VOLUME_OUTPUT_PHONES;
	dsp.bit_perfect = true;
	dsp.eq_on = dsp.peq_on = dsp.mseb_on = dsp.xf_on = dsp.bal_on = dsp.mono = true;
	dsp.eq_width = EQ_WIDTHS - 1;
	for (int i = 0; i < EQ_BANDS; i++) dsp.eq[i] = EQ_GAIN_MIN_DB * 10;
	for (int i = 0; i < MSEB_BANDS; i++) dsp.mseb[i] = MSEB_VALUE_MIN;
	dsp.xf_level = CROSSFEED_LEVEL_MAX;
	dsp.bal = BALANCE_MIN;
	soundprofile_set_enabled(true);
	assert_records_compact();
	assert(config_get("soundprofile", "eq_0", NULL));
	assert(config_get("soundprofile", "mseb_0", NULL));

	// MSEB values past the current range widen it rather than being clipped.
	live_output = VOLUME_OUTPUT_USB;
	soundprofile_sync_output(VOLUME_OUTPUT_USB);
	dsp.mseb_range = 40;
	for (int i = 0; i < MSEB_BANDS; i++) dsp.mseb[i] = 0;
	live_output = VOLUME_OUTPUT_PHONES;
	soundprofile_sync_output(VOLUME_OUTPUT_PHONES);
	assert(dsp.mseb_range == 100);
	assert(dsp.mseb[0] == MSEB_VALUE_MIN);
}

static void test_profiles_reject_bad_records(void) {
	static const char *const bad_out[] = {
		"v2:0,1,1,0,0,0,60,0,0,0",	// unknown version
		"v1:0,1,1,0,0,0,60,0,0",	// a field short
		"v1:0,1,1,0,0,0,60,0,0,0,1", // a field over
		"v1:2,1,1,0,0,0,60,0,0,0",	// flag out of range
		"v1:0,1,x,0,0,0,60,0,0,0",	// not a number
		"",
	};
	for (size_t n = 0; n < sizeof(bad_out) / sizeof(bad_out[0]); n++) {
		fresh_config();
		config_set_int("audio", "sound_profiles", 1);
		config_set_int("soundprofile", "owner", VOLUME_OUTPUT_PHONES);
		config_set("soundprofile", "out_2", bad_out[n]);
		config_set("soundprofile", "eq_2", "v1:0,0,0,0,0,0,0,0,0,0");
		config_set("soundprofile", "mseb_2", "v1:0,0,0,0,0,0,0,0,0,0");
		soundprofile_init();
		set_sound(11, false);
		live_output = VOLUME_OUTPUT_USB;
		soundprofile_sync_output(VOLUME_OUTPUT_USB);
		assert_sound(11, false); // treated as a first visit, nothing applied
		assert(strncmp(config_get("soundprofile", "out_2", ""), "v1:", 3) == 0);
	}

	// A hand-edited value out of range is clamped, not trusted.
	fresh_config();
	config_set_int("audio", "sound_profiles", 1);
	config_set_int("soundprofile", "owner", VOLUME_OUTPUT_PHONES);
	config_set("soundprofile", "out_2", "v1:0,1,99,0,0,1,9999,1,-9999,0");
	config_set("soundprofile", "eq_2", "v1:999,-999,0,0,0,0,0,0,0,0");
	config_set("soundprofile", "mseb_2", "v1:0,0,0,0,0,0,0,0,0,0");
	soundprofile_init();
	live_output = VOLUME_OUTPUT_USB;
	soundprofile_sync_output(VOLUME_OUTPUT_USB);
	assert(dsp.eq_width == EQ_WIDTHS - 1);
	assert(dsp.xf_level == CROSSFEED_LEVEL_MAX);
	assert(dsp.bal == BALANCE_MIN);
	assert(dsp.eq[0] == EQ_GAIN_MAX_DB * 10);
	assert(dsp.eq[1] == EQ_GAIN_MIN_DB * 10);
}

// ---- sleep timer -----------------------------------------------------------

static void test_sleep_switch_defaults_and_persistence(void) {
	fresh_config();
	sleeptimer_init();
	assert(sleeptimer_fade_enabled());
	assert(!sleeptimer_finish_track());
	sleeptimer_set_fade_enabled(false);
	sleeptimer_set_finish_track(true);
	reload_config();
	sleeptimer_init();
	assert(!sleeptimer_fade_enabled());
	assert(sleeptimer_finish_track());
}

static void test_sleep_countdown(void) {
	fresh_config();
	sleeptimer_init();
	sleeptimer_set_enabled(SLEEPTIMER_MUSIC, true);
	assert(!sleeptimer_running(SLEEPTIMER_MUSIC)); // no time chosen yet
	sleeptimer_set_minutes(SLEEPTIMER_MUSIC, 1);
	assert(!sleeptimer_running(SLEEPTIMER_MUSIC)); // nothing playing

	sleeptimer_note_playing(SLEEPTIMER_MUSIC);
	assert(sleeptimer_running(SLEEPTIMER_MUSIC));
	assert(sleeptimer_remaining(SLEEPTIMER_MUSIC) == 60);

	fake_ms += 52000;
	assert(!sleeptimer_expired(SLEEPTIMER_MUSIC));
	long left = sleeptimer_remaining_ms(SLEEPTIMER_MUSIC);
	assert(left == 8000);
	assert(left <= SLEEPTIMER_FADE_SECS * 1000L); // the fade window has begun

	fake_ms += 8000;
	assert(sleeptimer_expired(SLEEPTIMER_MUSIC));
	assert(!sleeptimer_expired(SLEEPTIMER_MUSIC)); // once only
	assert(!sleeptimer_running(SLEEPTIMER_MUSIC));

	// Pressing play again is a full stretch, not the leftovers.
	sleeptimer_note_playing(SLEEPTIMER_COUNT);
	sleeptimer_note_playing(SLEEPTIMER_MUSIC);
	assert(sleeptimer_remaining(SLEEPTIMER_MUSIC) == 60);

	// Another kind playing stops this one counting.
	sleeptimer_note_playing(SLEEPTIMER_PODCAST);
	assert(!sleeptimer_running(SLEEPTIMER_MUSIC));
	assert(!sleeptimer_any_running());

	// A hand-edited length cannot arm something that never ends.
	sleeptimer_set_minutes(SLEEPTIMER_MUSIC, 999999);
	assert(sleeptimer_minutes(SLEEPTIMER_MUSIC) == 23 * 60 + 59);
	sleeptimer_set_minutes(SLEEPTIMER_MUSIC, -5);
	assert(sleeptimer_minutes(SLEEPTIMER_MUSIC) == 0);
}

int main(void) {
	test_profiles_off_by_default();
	test_profiles_follow_output();
	test_profiles_survive_restart();
	test_profiles_extremes_fit();
	test_profiles_reject_bad_records();
	test_sleep_switch_defaults_and_persistence();
	test_sleep_countdown();
	puts("OS features: sound profiles per output, record limits, sleep countdown, fade and finish-track passed.");
	return 0;
}
