// Smart Mixes against a real index: ordering by eligibility, unique playable
// entries, seeded variety, missing files and an empty library.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "src/system/core/config.h"
#include "src/system/library/library.h"

bool clock_is_set(void) { return true; }

static char dir[256];

static void track(const char *file, const char *artist, int format, int rate, int bits, int64_t added) {
	char path[400];
	snprintf(path, sizeof(path), "%s/%s", dir, file);
	FILE *f = fopen(path, "wb");
	assert(f);
	fputs("x", f);
	fclose(f);
	assert(library_test_seed_track_ex(path, file, artist, format, rate, bits, added));
}

static const char *base(const char *path) { return strrchr(path, '/') + 1; }

static bool has(char **p, int n, const char *file) {
	for (int i = 0; i < n; i++)
		if (strcmp(base(p[i]), file) == 0) return true;
	return false;
}

static void assert_unique(char **p, int n) {
	for (int i = 0; i < n; i++)
		for (int j = i + 1; j < n; j++) assert(strcmp(p[i], p[j]) != 0);
}

int main(void) {
	snprintf(dir, sizeof(dir), "/tmp/sonix-smartmix-XXXXXX");
	assert(mkdtemp(dir));
	char cfg[320], dbp[320];
	snprintf(cfg, sizeof(cfg), "%s/config.ini", dir);
	snprintf(dbp, sizeof(dbp), "%s/library.db", dir);
	config_init(cfg);
	assert(library_open(dbp));

	char **p = NULL;
	int n = -1;
	// An empty index deals nothing and says so.
	for (int k = 0; k < LIBRARY_SMART_MIX_COUNT; k++) {
		assert(!library_build_smart_mix((library_smart_mix_t)k, 30, 7, &p, &n));
		assert(p == NULL && n == 0);
	}

	// 3 hi-res, 1 DSD, 4 CD FLAC, 6 MP3 across five artists.
	track("hr1.flac", "Ari Sol", 2, 96000, 24, 100);
	track("hr2.flac", "Ari Sol", 2, 192000, 24, 101);
	track("hr3.wav", "Lena Vale", 0, 48000, 24, 102);
	track("dsd.dsf", "Morrow", 4, 2822400, 1, 103);
	for (int i = 0; i < 4; i++) {
		char f[32];
		snprintf(f, sizeof(f), "cd%d.flac", i);
		track(f, "Orchid Hour", 2, 44100, 16, 200 + i);
	}
	for (int i = 0; i < 6; i++) {
		char f[32];
		snprintf(f, sizeof(f), "mp%d.mp3", i);
		track(f, i < 4 ? "Lena Vale" : "Kite", 1, 44100, 16, 300 + i);
	}

	// Recently added: newest first.
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_RECENT, 3, 1, &p, &n));
	assert(n == 3 && !strcmp(base(p[0]), "mp5.mp3") && !strcmp(base(p[1]), "mp4.mp3") &&
		   !strcmp(base(p[2]), "mp3.mp3"));
	library_smart_mix_free(p, n);

	// Hi-Res & Lossless: the four hi-res/DSD tracks lead, CD lossless fills,
	// lossy never appears.
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_HIRES, 30, 9, &p, &n));
	assert(n == 8);
	for (int i = 0; i < 4; i++) assert(!strncmp(base(p[i]), "hr", 2) || !strcmp(base(p[i]), "dsd.dsf"));
	for (int i = 4; i < 8; i++) assert(!strncmp(base(p[i]), "cd", 2));
	assert_unique(p, n);
	library_smart_mix_free(p, n);

	// Rediscover: unplayed first, then the least played.
	char path[400];
	const char *played[] = {"hr1.flac", "hr2.flac", "hr3.wav", "dsd.dsf", "cd0.flac", "cd1.flac",
							"cd2.flac", "cd3.flac", "mp0.mp3", "mp1.mp3", "mp2.mp3", "mp3.mp3"};
	for (size_t i = 0; i < sizeof(played) / sizeof(played[0]); i++) {
		snprintf(path, sizeof(path), "%s/%s", dir, played[i]);
		for (size_t k = 0; k <= i % 3; k++) library_note_play(path); // 1..3 plays
	}
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_REDISCOVER, 6, 3, &p, &n));
	assert(n == 6);
	assert((!strcmp(base(p[0]), "mp4.mp3") && !strcmp(base(p[1]), "mp5.mp3")) ||
		   (!strcmp(base(p[0]), "mp5.mp3") && !strcmp(base(p[1]), "mp4.mp3")));
	// Next come the one-play tracks (every third in `played`).
	for (int i = 2; i < 6; i++) {
		bool once = false;
		for (size_t k = 0; k < sizeof(played) / sizeof(played[0]); k += 3) once |= !strcmp(base(p[i]), played[k]);
		assert(once);
	}
	library_smart_mix_free(p, n);

	// Seeds vary the order of ties; the same seed repeats it.
	char first_a[64], first_b[64];
	bool varied = false;
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_INSTANT, 30, 11, &p, &n));
	snprintf(first_a, sizeof(first_a), "%s", base(p[0]));
	assert(n == 14);
	assert_unique(p, n);
	library_smart_mix_free(p, n);
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_INSTANT, 30, 11, &p, &n));
	assert(!strcmp(first_a, base(p[0])));
	library_smart_mix_free(p, n);
	for (uint32_t seed = 0xFFFFFF00u; seed < 0xFFFFFF20u && !varied; seed++) { // high seeds too
		assert(library_build_smart_mix(LIBRARY_SMART_MIX_INSTANT, 30, seed, &p, &n));
		snprintf(first_b, sizeof(first_b), "%s", base(p[0]));
		varied = strcmp(first_a, first_b) != 0;
		library_smart_mix_free(p, n);
	}
	assert(varied);

	// Instant Mix spreads artists: within the first pass, no artist twice in a
	// row and none more than twice -- five artists, so the first ten qualify.
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_INSTANT, 8, 5, &p, &n));
	assert(n == 8);
	for (int i = 1; i < n; i++) {
		char t[64], ta[64] = "", tb[64] = "";
		assert(library_track_names(p[i - 1], t, sizeof(t), ta, sizeof(ta)));
		assert(library_track_names(p[i], t, sizeof(t), tb, sizeof(tb)));
		assert(strcasecmp(ta, tb) != 0);
	}
	library_smart_mix_free(p, n);

	// Favourites float up: a starred track makes a four-track mix far more
	// often than its one-in-fourteen share would. (Weighting, not exclusion.)
	snprintf(path, sizeof(path), "%s/dsd.dsf", dir);
	assert(library_fav_toggle(path, "dsd.dsf", "Morrow"));
	int lead = 0;
	for (uint32_t seed = 1; seed <= 40; seed++) {
		assert(library_build_smart_mix(LIBRARY_SMART_MIX_INSTANT, 4, seed, &p, &n));
		lead += has(p, n, "dsd.dsf");
		library_smart_mix_free(p, n);
	}
	assert(lead >= 30); // about 11 of 40 unweighted

	// A file gone from the card is never dealt; the mix still fills.
	snprintf(path, sizeof(path), "%s/mp5.mp3", dir);
	unlink(path);
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_RECENT, 3, 1, &p, &n));
	assert(n == 3 && !has(p, n, "mp5.mp3") && !strcmp(base(p[0]), "mp4.mp3"));
	library_smart_mix_free(p, n);

	// The clamp: asking for more than the cap deals no more than the cap.
	assert(library_build_smart_mix(LIBRARY_SMART_MIX_INSTANT, 500, 2, &p, &n));
	assert(n <= LIBRARY_SMART_MIX_MAX);
	library_smart_mix_free(p, n);

	library_close();
	puts("Smart mixes: empty, recent, hi-res, rediscover, seeds, artist spread, favourites, missing files passed.");
	return 0;
}
