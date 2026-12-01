#include "soundprofile.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/system/audio/audio.h"
#include "src/system/audio/eq.h"
#include "src/system/core/config.h"

#define SP_SECTION "soundprofile"
#define SP_MAX_VALUE_LEN 126

typedef struct {
	bool valid;
	bool bit_perfect;
	bool eq_enabled;
	int eq_width;
	bool peq_enabled;
	bool mseb_enabled;
	bool xf_enabled;
	int xf_level;
	bool bal_enabled;
	int bal_value;
	bool mono_enabled;
	int eq_tenths[EQ_BANDS];
	int mseb_val[MSEB_BANDS];
} sound_profile_t;

static bool sp_loaded;
static bool sp_enabled;
static sound_profile_t sp_profiles[VOLUME_OUTPUT_COUNT];

static bool out_valid(volume_output_t out) {
	return out >= 0 && out < VOLUME_OUTPUT_COUNT;
}

static int clamp_range(int v, int lo, int hi) {
	if (v < lo) {
		return lo;
	}
	if (v > hi) {
		return hi;
	}
	return v;
}

static bool parse_v1_ints(const char *raw, int *out, int expected) {
	if (!raw || strncmp(raw, "v1:", 3) != 0) {
		return false;
	}
	size_t len = strlen(raw);
	if (len >= SP_MAX_VALUE_LEN) {
		return false;
	}

	const char *p = raw + 3;
	for (int i = 0; i < expected; i++) {
		if (*p == '\0') {
			return false;
		}
		char *end = NULL;
		long val = strtol(p, &end, 10);
		if (!end || end == p || val < -100000L || val > 100000L) {
			return false;
		}
		out[i] = (int)val;
		if (i + 1 < expected) {
			if (*end != ',') {
				return false;
			}
			p = end + 1;
		} else {
			if (*end != '\0') {
				return false;
			}
		}
	}
	return true;
}

static void format_v1_ints(char *buf, size_t buf_size, const int *vals, int count) {
	size_t pos = (size_t)snprintf(buf, buf_size, "v1:");
	for (int i = 0; i < count && pos < buf_size; i++) {
		int n = snprintf(buf + pos, buf_size - pos, i == 0 ? "%d" : ",%d", vals[i]);
		if (n < 0) {
			break;
		}
		pos += (size_t)n;
	}
}

static bool load_one_profile(int idx, sound_profile_t *p) {
	char key_out[16], key_eq[16], key_mseb[16];
	snprintf(key_out, sizeof(key_out), "out_%d", idx);
	snprintf(key_eq, sizeof(key_eq), "eq_%d", idx);
	snprintf(key_mseb, sizeof(key_mseb), "mseb_%d", idx);

	const char *raw_out = config_get(SP_SECTION, key_out, NULL);
	const char *raw_eq = config_get(SP_SECTION, key_eq, NULL);
	const char *raw_mseb = config_get(SP_SECTION, key_mseb, NULL);

	int head[10];
	int eq_vals[EQ_BANDS];
	int mseb_vals[MSEB_BANDS];
	if (!parse_v1_ints(raw_out, head, 10) ||
		!parse_v1_ints(raw_eq, eq_vals, EQ_BANDS) ||
		!parse_v1_ints(raw_mseb, mseb_vals, MSEB_BANDS)) {
		return false;
	}

	if ((head[0] != 0 && head[0] != 1) ||
		(head[1] != 0 && head[1] != 1) ||
		(head[3] != 0 && head[3] != 1) ||
		(head[4] != 0 && head[4] != 1) ||
		(head[5] != 0 && head[5] != 1) ||
		(head[7] != 0 && head[7] != 1) ||
		(head[9] != 0 && head[9] != 1)) {
		return false;
	}

	memset(p, 0, sizeof(*p));
	p->valid = true;
	p->bit_perfect = head[0] != 0;
	p->eq_enabled = head[1] != 0;
	p->eq_width = clamp_range(head[2], 0, EQ_WIDTHS - 1);
	p->peq_enabled = head[3] != 0;
	p->mseb_enabled = head[4] != 0;
	p->xf_enabled = head[5] != 0;
	p->xf_level = clamp_range(head[6], CROSSFEED_LEVEL_MIN, CROSSFEED_LEVEL_MAX);
	p->bal_enabled = head[7] != 0;
	p->bal_value = clamp_range(head[8], BALANCE_MIN, BALANCE_MAX);
	p->mono_enabled = head[9] != 0;

	for (int i = 0; i < EQ_BANDS; i++) {
		p->eq_tenths[i] = clamp_range(eq_vals[i], EQ_GAIN_MIN_DB * 10, EQ_GAIN_MAX_DB * 10);
	}
	for (int i = 0; i < MSEB_BANDS; i++) {
		p->mseb_val[i] = clamp_range(mseb_vals[i], MSEB_VALUE_MIN, MSEB_VALUE_MAX);
	}
	return true;
}

static void store_one_profile(int idx, const sound_profile_t *p) {
	if (!p || !p->valid) {
		return;
	}
	char key_out[16], key_eq[16], key_mseb[16];
	snprintf(key_out, sizeof(key_out), "out_%d", idx);
	snprintf(key_eq, sizeof(key_eq), "eq_%d", idx);
	snprintf(key_mseb, sizeof(key_mseb), "mseb_%d", idx);

	int head[10] = {
		p->bit_perfect ? 1 : 0,
		p->eq_enabled ? 1 : 0,
		clamp_range(p->eq_width, 0, EQ_WIDTHS - 1),
		p->peq_enabled ? 1 : 0,
		p->mseb_enabled ? 1 : 0,
		p->xf_enabled ? 1 : 0,
		clamp_range(p->xf_level, CROSSFEED_LEVEL_MIN, CROSSFEED_LEVEL_MAX),
		p->bal_enabled ? 1 : 0,
		clamp_range(p->bal_value, BALANCE_MIN, BALANCE_MAX),
		p->mono_enabled ? 1 : 0,
	};

	char buf_out[96];
	char buf_eq[96];
	char buf_mseb[96];
	format_v1_ints(buf_out, sizeof(buf_out), head, 10);
	format_v1_ints(buf_eq, sizeof(buf_eq), p->eq_tenths, EQ_BANDS);
	format_v1_ints(buf_mseb, sizeof(buf_mseb), p->mseb_val, MSEB_BANDS);

	config_set(SP_SECTION, key_out, buf_out);
	config_set(SP_SECTION, key_eq, buf_eq);
	config_set(SP_SECTION, key_mseb, buf_mseb);
}

static void capture_live_dsp(sound_profile_t *p) {
	memset(p, 0, sizeof(*p));
	p->valid = true;
	p->bit_perfect = audio_get_bit_perfect();
	p->eq_enabled = eq_get_enabled();
	p->eq_width = eq_get_width();
	p->peq_enabled = peq_get_enabled();
	p->mseb_enabled = mseb_get_enabled();
	p->xf_enabled = crossfeed_get_enabled();
	p->xf_level = crossfeed_get_level();
	p->bal_enabled = balance_get_enabled();
	p->bal_value = balance_get_value();
	p->mono_enabled = mono_get_enabled();

	for (int i = 0; i < EQ_BANDS; i++) {
		p->eq_tenths[i] = eq_get_band_tenths(i);
	}
	for (int i = 0; i < MSEB_BANDS; i++) {
		p->mseb_val[i] = mseb_get_value(i);
	}
}

static void apply_live_dsp(const sound_profile_t *p) {
	if (!p || !p->valid) {
		return;
	}

	audio_set_bit_perfect(p->bit_perfect);
	config_set_int("audio", "bit_perfect", p->bit_perfect ? 1 : 0);
	if (config_get("bit_perfect_hold", "held", NULL) != NULL) {
		config_set_int("bit_perfect_hold", "held", p->bit_perfect ? 1 : 0);
	}

	for (int i = 0; i < EQ_BANDS; i++) {
		eq_set_band_tenths(i, p->eq_tenths[i]);
	}
	eq_set_width(p->eq_width);
	eq_set_enabled(p->eq_enabled);
	eq_save();

	peq_set_enabled(p->peq_enabled);

	int max_mseb_abs = 0;
	for (int i = 0; i < MSEB_BANDS; i++) {
		int a = p->mseb_val[i] < 0 ? -p->mseb_val[i] : p->mseb_val[i];
		if (a > max_mseb_abs) {
			max_mseb_abs = a;
		}
	}
	if (max_mseb_abs > mseb_get_range()) {
		mseb_set_range(max_mseb_abs > 40 ? 100 : 40);
	}
	for (int i = 0; i < MSEB_BANDS; i++) {
		mseb_set_value(i, p->mseb_val[i]);
	}
	mseb_set_enabled(p->mseb_enabled);
	mseb_save();

	crossfeed_set_level(p->xf_level);
	crossfeed_set_enabled(p->xf_enabled);

	balance_set_value(p->bal_value);
	balance_set_enabled(p->bal_enabled);

	mono_set_enabled(p->mono_enabled);
}

// The output the live DSP settings belong to, remembered across restarts:
// what the EQ and friends were saved as last time is that output's sound, and
// that is not necessarily the output the player comes up on. -1 until known.
static int sp_owner = -1;

static void set_owner(volume_output_t out) {
	sp_owner = (int)out;
	config_set_int(SP_SECTION, "owner", (int)out);
}

static void ensure_loaded(void) {
	if (!sp_loaded) {
		soundprofile_init();
	}
}

// Loading only: nothing is applied or captured here. Which output is live is
// settled by soundprofile_sync_output(), once the routing is known.
void soundprofile_init(void) {
	sp_loaded = true;
	sp_enabled = config_get_int("audio", "sound_profiles", 0) != 0;
	memset(sp_profiles, 0, sizeof(sp_profiles));
	for (int i = 0; i < VOLUME_OUTPUT_COUNT; i++) {
		load_one_profile(i, &sp_profiles[i]);
	}
	int owner = (int)config_get_int(SP_SECTION, "owner", -1);
	sp_owner = out_valid((volume_output_t)owner) ? owner : -1;
}

bool soundprofile_enabled(void) {
	ensure_loaded();
	return sp_enabled;
}

void soundprofile_set_enabled(bool on) {
	ensure_loaded();
	sp_enabled = on;
	config_set_int("audio", "sound_profiles", on ? 1 : 0);
	if (on) {
		// What is playing now is this output's sound from here on.
		volume_output_t cur = volume_profile_output();
		if (out_valid(cur)) {
			capture_live_dsp(&sp_profiles[cur]);
			store_one_profile((int)cur, &sp_profiles[cur]);
			set_owner(cur);
		}
	}
	config_save();
}

void soundprofile_persist_current(void) {
	ensure_loaded();
	if (!sp_enabled || !out_valid((volume_output_t)sp_owner)) {
		return;
	}
	capture_live_dsp(&sp_profiles[sp_owner]);
	store_one_profile(sp_owner, &sp_profiles[sp_owner]);
	config_save();
}

void soundprofile_sync_output(volume_output_t entering) {
	ensure_loaded();
	if (!sp_enabled || !out_valid(entering) || sp_owner == (int)entering) {
		return;
	}
	if (out_valid((volume_output_t)sp_owner)) {
		// The live settings are the owner's, whatever output the caller
		// thinks it is leaving: keep them as the owner's before swapping.
		capture_live_dsp(&sp_profiles[sp_owner]);
		store_one_profile(sp_owner, &sp_profiles[sp_owner]);
	}
	if (sp_profiles[entering].valid) {
		apply_live_dsp(&sp_profiles[entering]);
	} else {
		// First time on this output: it starts from the sound in hand.
		capture_live_dsp(&sp_profiles[entering]);
		store_one_profile((int)entering, &sp_profiles[entering]);
	}
	set_owner(entering);
	config_save();
}

void soundprofile_switch_output(volume_output_t leaving, volume_output_t entering) {
	(void)leaving; // the owner, not the caller's idea of it, holds the live sound
	soundprofile_sync_output(entering);
}
