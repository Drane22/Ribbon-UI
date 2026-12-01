#define _GNU_SOURCE 1
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "src/system/core/config.h"
#include "src/system/library/library.h"
#include "src/system/library/listeningstats.h"

// Stub default system clock check so the test binary does not pull in network/RTC code;
// deterministic tests override clocks explicitly through listeningstats_set_clocks().
bool clock_is_set(void) { return true; }

static double sim_mono = 100.0;
static bool sim_clock_valid = true;
static time_t sim_wall = 1781260800; // 2026-06-12 10:40:00 UTC

static double test_mono_fn(void) { return sim_mono; }
static bool test_clock_valid_fn(void) { return sim_clock_valid; }
static time_t test_wall_fn(void) { return sim_wall; }

static time_t make_local_time(int year, int month, int day, int hour, int min, int sec) {
	struct tm lt;
	memset(&lt, 0, sizeof(lt));
	lt.tm_year = year - 1900;
	lt.tm_mon = month - 1;
	lt.tm_mday = day;
	lt.tm_hour = hour;
	lt.tm_min = min;
	lt.tm_sec = sec;
	lt.tm_isdst = -1;
	time_t res = mktime(&lt);
	assert(res != (time_t)-1);
	return res;
}

static void advance_clocks(double secs) {
	sim_mono += secs;
	sim_wall += (time_t)llround(secs);
}

static void make_temp_dir(char *out, size_t size) {
	snprintf(out, size, "/tmp/sonix_lstats_test_XXXXXX");
	char *res = mkdtemp(out);
	assert(res != NULL);
}

static void create_dummy_audio_file(const char *path) {
	FILE *f = fopen(path, "wb");
	assert(f != NULL);
	fwrite("RIFF", 1, 4, f);
	fclose(f);
}

static void cleanup_dir(const char *dir) {
	char cmd[640];
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
	int rc = system(cmd);
	(void)rc;
}

static void play_ticks(const char *file, double duration, double start_pos, int seconds, bool skip) {
	double pos = start_pos;
	listeningstats_playback_t s = {
		.playing = true,
		.file = file,
		.position = pos,
		.duration = duration,
		.skip = skip,
	};
	listeningstats_note_playback(&s);
	for (int i = 0; i < seconds; i++) {
		advance_clocks(1.0);
		pos += 1.0;
		s.position = pos;
		listeningstats_note_playback(&s);
	}
}

static void stop_playback(const char *file, double pos, double duration) {
	listeningstats_playback_t s = {
		.playing = false,
		.file = file,
		.position = pos,
		.duration = duration,
		.skip = false,
	};
	listeningstats_note_playback(&s);
}

// 1. Truthful lifetime summary before dated data exists
static void test_empty_and_lifetime_first(void) {
	char dir[256], cfg_path[320], db_path[320], f1[320], f2[320];
	make_temp_dir(dir, sizeof(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	snprintf(db_path, sizeof(db_path), "%s/library.db", dir);
	snprintf(f1, sizeof(f1), "%s/harbour.flac", dir);
	snprintf(f2, sizeof(f2), "%s/orchid.flac", dir);
	create_dummy_audio_file(f1);
	create_dummy_audio_file(f2);

	config_init(cfg_path);
	assert(library_open(db_path));
	listeningstats_set_clocks(test_mono_fn, test_clock_valid_fn, test_wall_fn);
	listeningstats_reset_runtime();
	listeningstats_set_paused(false);

	library_stats_overview_t ov;
	assert(library_stats_query_overview(&ov));
	assert(!ov.has_dated_data);
	assert(ov.month_count == 0);
	assert(ov.year_count == 0);
	assert(ov.lifetime_top_count == 0);

	assert(library_test_seed_track(f1, "Glass Harbour", "Lena Vale", "Lena Vale", "Tidework"));
	assert(library_test_seed_track(f2, "Slow Field", "Orchid Hour", "Orchid Hour", "Stillness"));

	library_note_play(f1);
	library_note_play(f1);
	library_note_play(f2);

	assert(library_stats_query_overview(&ov));
	assert(!ov.has_dated_data);
	assert(ov.tracking_start_day == 0);
	assert(ov.lifetime_total_tracks == 2);
	assert(ov.lifetime_total_plays == 3);
	assert(ov.lifetime_top_count == 2);
	assert(strcmp(ov.lifetime_top[0].title, "Glass Harbour") == 0);
	assert(ov.lifetime_top[0].plays == 2);
	assert(ov.lifetime_top[0].available);
	assert(strcmp(ov.lifetime_top[1].title, "Slow Field") == 0);
	assert(ov.lifetime_top[1].plays == 1);

	library_close();
	cleanup_dir(dir);
}

// 2. Monotonic intervals, pause/resume, seeks, eligibility, repeats, screen-off, scope exclusions
static void test_intervals_seeks_repeats_and_screen_off(void) {
	setenv("TZ", "UTC0", 1);
	tzset();

	char dir[256], cfg_path[320], db_path[320];
	char f_main[320], f_short[320], f_long[320], f_unindexed[320];
	make_temp_dir(dir, sizeof(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	snprintf(db_path, sizeof(db_path), "%s/library.db", dir);
	snprintf(f_main, sizeof(f_main), "%s/main.flac", dir);
	snprintf(f_short, sizeof(f_short), "%s/short.flac", dir);
	snprintf(f_long, sizeof(f_long), "%s/long.flac", dir);
	snprintf(f_unindexed, sizeof(f_unindexed), "%s/unindexed.flac", dir);
	create_dummy_audio_file(f_main);
	create_dummy_audio_file(f_short);
	create_dummy_audio_file(f_long);
	create_dummy_audio_file(f_unindexed);

	config_init(cfg_path);
	assert(library_open(db_path));

	sim_mono = 1000.0;
	sim_clock_valid = true;
	sim_wall = make_local_time(2026, 6, 12, 14, 0, 0); // Mid-month start: Since 12 June
	listeningstats_set_clocks(test_mono_fn, test_clock_valid_fn, test_wall_fn);
	listeningstats_reset_runtime();
	listeningstats_set_paused(false);

	assert(library_test_seed_track(f_main, "North Window", "Lena Vale", "Lena Vale", "Harbour"));
	assert(library_test_seed_track(f_short, "Interlude", "Lena Vale", "Lena Vale", "Harbour"));
	assert(library_test_seed_track(f_long, "Long Movement", "Ari Sol", "Ari Sol", "Horizon"));

	int64_t expected_secs = 0;

	// A) Restored-but-unplayed / paused item earns zero time, even across a long seek while paused.
	stop_playback(f_main, 42.0, 120.0);
	advance_clocks(30.0);
	stop_playback(f_main, 95.0, 120.0);

	// B) Play 35s of a 120s track -> pause for 50s -> seek forward to 100s -> play 25s more -> total 60s, 1 play!
	play_ticks(f_main, 120.0, 0.0, 35, false);
	expected_secs += 35;
	stop_playback(f_main, 35.0, 120.0);
	advance_clocks(50.0); // Paused for 50s -> earns 0s
	// Seek to 90s while resuming, play 25s -> total 60s (>= 60s half-duration) -> 1 qualifying play, seek adds 0s!
	play_ticks(f_main, 120.0, 90.0, 25, false);
	expected_secs += 25;
	stop_playback(f_main, 115.0, 120.0);

	// C) Track shorter than 30s (24s): earns 24s of listening time, 0 qualifying plays.
	play_ticks(f_short, 24.0, 0.0, 24, false);
	expected_secs += 24;
	stop_playback(f_short, 24.0, 24.0);

	// D) Repeated plays on Repeat-One: play f_main 60s (1st play), wrap back to 0.0 and play 60s (2nd play).
	listeningstats_playback_t rep = {.playing = true, .file = f_main, .position = 0.0, .duration = 100.0, .skip = false};
	listeningstats_note_playback(&rep);
	for (int i = 1; i <= 60; i++) {
		advance_clocks(1.0);
		rep.position = (double)i;
		listeningstats_note_playback(&rep);
	}
	expected_secs += 60;
	// Wrap back near 0 on Repeat-One over a 1s step (0.5s pre-wrap + 0.5s post-wrap = 1s total)
	advance_clocks(1.0);
	rep.position = 0.5;
	listeningstats_note_playback(&rep);
	expected_secs += 1;
	for (int i = 1; i <= 50; i++) {
		advance_clocks(1.0);
		rep.position = 0.5 + (double)i;
		listeningstats_note_playback(&rep);
	}
	expected_secs += 50;
	stop_playback(f_main, rep.position, 100.0);

	// E) Screen-off continuous playback without intermediate GUI polls:
	//    f_long (600s track, 240s max threshold) starts at pos=0, then 245s elapse with screen off
	//    before pause/wake arrives at pos=245 -> earns full 245s and 1 qualifying play!
	listeningstats_playback_t off_start = {
		.playing = true, .file = f_long, .position = 0.0, .duration = 600.0, .skip = false};
	listeningstats_note_playback(&off_start);
	advance_clocks(245.0);
	stop_playback(f_long, 245.0, 600.0);
	expected_secs += 245;

	// F) Stalled / frozen gap (>= 5s monotonic jump where audio position did NOT advance) -> rejected!
	listeningstats_playback_t stall_s = {
		.playing = true, .file = f_long, .position = 245.0, .duration = 600.0, .skip = false};
	listeningstats_note_playback(&stall_s);
	advance_clocks(40.0); // 40s freeze, position still 245.0
	listeningstats_note_playback(&stall_s);
	stop_playback(f_long, 245.0, 600.0);

	// G) Excluded sources (skip=true and unindexed file) -> earn 0s and 0 plays!
	play_ticks(f_main, 120.0, 0.0, 80, true); // e.g. podcast/audiobook/radio/stream skip flag
	stop_playback(f_main, 80.0, 120.0);
	play_ticks(f_unindexed, 120.0, 0.0, 80, false); // not in MEDIA_TABLE
	stop_playback(f_unindexed, 80.0, 120.0);

	assert(listeningstats_flush());

	library_stats_overview_t ov;
	assert(library_stats_query_overview(&ov));
	assert(ov.has_dated_data);
	assert(ov.tracking_start_day == 20260612);
	assert(ov.month_count == 1 && ov.months[0] == 202606);

	library_stats_period_t p;
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202606, &p));
	assert(p.valid);
	assert(p.partial_coverage); // Started 12 June > 1 June!
	assert(p.total_seconds == expected_secs);
	assert(p.listening_days == 1);
	assert(p.total_plays == 4); // f_main: 1 + 2 = 3 plays; f_long: 1 play; f_short: 0 plays
	assert(p.top_track_count == 2); // f_short had 0 plays -> skipped from On repeat!
	assert(strcmp(p.top_tracks[0].title, "North Window") == 0);
	assert(p.top_tracks[0].plays == 3);
	assert(strcmp(p.top_tracks[1].title, "Long Movement") == 0);
	assert(p.top_tracks[1].plays == 1);

	library_close();
	cleanup_dir(dir);
}

// 3. Unknown clock -> valid clock, midnight split, DST transitions, and year boundary
static void test_unknown_clock_midnight_dst_and_year_boundary(void) {
	setenv("TZ", "CET-1CEST,M3.5.0/2,M10.5.0/3", 1);
	tzset();

	char dir[256], cfg_path[320], db_path[320], f1[320];
	make_temp_dir(dir, sizeof(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	snprintf(db_path, sizeof(db_path), "%s/library.db", dir);
	snprintf(f1, sizeof(f1), "%s/night.flac", dir);
	create_dummy_audio_file(f1);

	config_init(cfg_path);
	assert(library_open(db_path));
	assert(library_test_seed_track(f1, "Midnight Line", "Morrow", "Morrow", "Nocturne"));

	sim_mono = 5000.0;
	sim_clock_valid = false;
	sim_wall = 946684800; // Unset epoch-era clock
	listeningstats_set_clocks(test_mono_fn, test_clock_valid_fn, test_wall_fn);
	listeningstats_reset_runtime();
	listeningstats_set_paused(false);

	// A) Unknown clock: 90s played -> stored in undated counters, zero dated months invented!
	play_ticks(f1, 120.0, 0.0, 90, false);
	stop_playback(f1, 90.0, 120.0);
	assert(listeningstats_flush());

	library_stats_overview_t ov;
	assert(library_stats_query_overview(&ov));
	assert(!ov.has_dated_data);
	assert(ov.tracking_start_day == 0);
	assert(ov.undated_seconds == 90);
	assert(ov.undated_plays == 1);

	// B) Clock becomes valid on Spring-Forward DST weekend (2026-03-28 23:59:00 CET -> 2026-03-29 00:01:00 CET)
	//    and also plays across 01:59 CET -> 03:01 CEST spring-forward jump!
	sim_clock_valid = true;
	sim_wall = make_local_time(2026, 3, 28, 23, 59, 0);
	play_ticks(f1, 200.0, 0.0, 120, false); // 60s on Mar 28 + 60s on Mar 29, threshold=100s -> play lands on Mar 29!
	stop_playback(f1, 120.0, 200.0);

	// Cross 23h DST spring-forward jump (2026-03-29 01:59:30 CET -> +60s -> 03:00:30 CEST, same local day 20260329)
	sim_wall = make_local_time(2026, 3, 29, 1, 59, 30);
	play_ticks(f1, 200.0, 0.0, 60, false);
	stop_playback(f1, 60.0, 200.0);

	// Cross 25h DST fall-back midnight (2026-10-25 23:59:20 CET -> 2026-10-26 00:00:40 CET)
	sim_wall = make_local_time(2026, 10, 25, 23, 59, 20);
	play_ticks(f1, 200.0, 0.0, 80, false); // 40s on Oct 25 + 40s on Oct 26
	stop_playback(f1, 80.0, 200.0);

	// C) Year-boundary split: 2026-12-31 23:58:30 -> +180s -> 2027-01-01 00:01:30 (90s in 2026, 90s in 2027)
	sim_wall = make_local_time(2026, 12, 31, 23, 58, 30);
	listeningstats_playback_t ny = {.playing = true, .file = f1, .position = 0.0, .duration = 240.0, .skip = false};
	listeningstats_note_playback(&ny);
	// Single continuous 180s screen-off span crossing New Year's midnight!
	advance_clocks(180.0);
	stop_playback(f1, 180.0, 240.0);
	assert(listeningstats_flush());

	assert(library_stats_query_overview(&ov));
	assert(ov.has_dated_data);
	assert(ov.tracking_start_day == 20260328);
	assert(ov.undated_seconds == 90); // Undated stayed separate!
	assert(ov.year_count == 2 && ov.years[0] == 2026 && ov.years[1] == 2027);

	library_stats_period_t mar, y2026, y2027;
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202603, &mar));
	assert(mar.total_seconds == 180); // 60s (Mar 28) + 60s + 60s (Mar 29)
	assert(mar.listening_days == 2);
	assert(mar.busiest_day == 20260329 && mar.busiest_day_seconds == 120);

	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_YEAR, 2026, &y2026));
	assert(y2026.total_seconds == 180 + 80 + 90); // Mar (180) + Oct (80) + Dec 31 (90) = 350s

	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_YEAR, 2027, &y2027));
	assert(y2027.total_seconds == 90); // Jan 1 (90s), and threshold=120s was crossed at +120s (00:00:30 Jan 1)!
	assert(y2027.total_plays == 1);

	library_close();
	cleanup_dir(dir);
}

// 4. Idempotent retries, missing media snapshots, and swapped SD card UID guard
static void test_idempotency_missing_media_and_card_swap(void) {
	setenv("TZ", "UTC0", 1);
	tzset();

	char dir[256], cfg_path[320], db1[320], db2[320], gone_file[320];
	make_temp_dir(dir, sizeof(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	snprintf(db1, sizeof(db1), "%s/card_a.db", dir);
	snprintf(db2, sizeof(db2), "%s/card_b.db", dir);
	snprintf(gone_file, sizeof(gone_file), "%s/vanishing.flac", dir);
	create_dummy_audio_file(gone_file);

	config_init(cfg_path);
	assert(library_open(db1));
	assert(library_test_seed_track(gone_file, "Pale Current", "Ari Sol", "Ari Sol", "Drift"));

	int64_t uid_a = library_stats_db_uid();
	assert(uid_a > 0);

	// A) Idempotent (session_id, seq) transaction retry must not double count.
	library_stats_daily_row_t row = {
		.day = 20261105,
		.path = gone_file,
		.seconds = 240,
		.plays = 2,
		.title = "Pale Current",
		.artist = "Ari Sol",
		.album = "Drift",
	};
	assert(library_stats_commit_batch(uid_a, 777001LL, 1, &row, 1, 0, 0) == LIBRARY_STATS_COMMIT_OK);
	assert(library_stats_commit_batch(uid_a, 777001LL, 1, &row, 1, 0, 0) == LIBRARY_STATS_COMMIT_DUPLICATE);

	// B) File disappears from disk AND from MEDIA_TABLE -> snapshot metadata stays readable, available=false!
	unlink(gone_file);
	const char *gone_list[1] = {gone_file};
	library_forget_deleted(gone_list, 1);

	library_stats_period_t p;
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202611, &p));
	assert(p.total_seconds == 240);
	assert(p.top_track_count == 1);
	assert(strcmp(p.top_tracks[0].title, "Pale Current") == 0);
	assert(strcmp(p.top_tracks[0].artist, "Ari Sol") == 0);
	assert(!p.top_tracks[0].available);

	// C) Card swap / replacement under buffered events:
	//    Buffer events against Card A's uid_a, then replace card_a.db with card_b.db -> rejected!
	assert(library_stats_commit_batch(uid_a + 99, 777001LL, 2, &row, 1, 0, 0) == LIBRARY_STATS_COMMIT_CARD_MISMATCH);

	// Also verify runtime buffer discard when DB file is swapped on disk while un-flushed ticks sit in memory:
	char keep_file[320];
	snprintf(keep_file, sizeof(keep_file), "%s/keep.flac", dir);
	create_dummy_audio_file(keep_file);
	assert(library_test_seed_track(keep_file, "Card A Song", "Artist A", "Artist A", "Album A"));

	sim_mono = 9000.0;
	sim_clock_valid = true;
	sim_wall = make_local_time(2026, 11, 10, 12, 0, 0);
	listeningstats_set_clocks(test_mono_fn, test_clock_valid_fn, test_wall_fn);
	listeningstats_reset_runtime();

	// Play 20s without stopping/flushing yet (below 60s checkpoint)
	play_ticks(keep_file, 180.0, 0.0, 20, false);

	// Simulate physical card yank (unlink card_a.db before close, then open fresh card_b.db)
	unlink(db1);
	library_close();
	assert(library_open(db2));
	int64_t uid_b = library_stats_db_uid();
	assert(uid_b > 0 && uid_b != uid_a);

	// Any flush now sees uid_b != uid_a and discards Card A's buffered 20s cleanly!
	listeningstats_flush();
	library_stats_overview_t ov_b;
	assert(library_stats_query_overview(&ov_b));
	assert(!ov_b.has_dated_data);

	library_close();
	cleanup_dir(dir);
}

// 5. Unknown artist exclusion, artist/track/busiest-day tie-breakers, partial spans, and single-story recap
static void test_rankings_ties_and_single_story(void) {
	char dir[256], cfg_path[320], db_path[320];
	make_temp_dir(dir, sizeof(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	snprintf(db_path, sizeof(db_path), "%s/library.db", dir);
	config_init(cfg_path);
	assert(library_open(db_path));

	int64_t uid = library_stats_db_uid();

	// A) Single-story recap: 1 day, unknown artist (""), 0 qualifying plays -> ONLY Story 1 eligible!
	library_stats_daily_row_t single = {
		.day = 20280229, // Leap-year Feb 29!
		.path = "/sd/untagged_mix.flac",
		.seconds = 300,
		.plays = 0,
		.title = "Untagged Mix",
		.artist = "",
		.album = "",
	};
	assert(library_stats_commit_batch(uid, 8801LL, 1, &single, 1, 0, 0) == LIBRARY_STATS_COMMIT_OK);

	library_stats_period_t leap_feb;
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202802, &leap_feb));
	assert(leap_feb.total_seconds == 300);
	assert(!leap_feb.has_top_artist); // Unknown artist does not win artist ranking!
	assert(leap_feb.top_track_count == 0);
	assert(leap_feb.bucket_count == 5);
	assert(leap_feb.buckets[4].start_num == 29 && leap_feb.buckets[4].end_num == 29 && leap_feb.buckets[4].partial);

	listeningstats_story_t stories[LISTENING_STORY_COUNT];
	int scount = listeningstats_eligible_stories(&leap_feb, stories);
	assert(scount == 1 && stories[0] == LISTENING_STORY_TIME);

	// B) Full 4-story month with artist ties, track ties, and busiest-day joint-high tie (Nov 2026):
	//    - Unknown artist has 900s (highest raw seconds, STILL excluded from winning top_artist!)
	//    - "Zeta Band" vs "Alpha Trio": both 600s, both 4 plays -> "Alpha Trio" wins by folded key!
	//    - "Beta Duo": 600s, 5 plays -> beats both on qualifying plays tie-breaker!
	//    - Busiest day tie: 20261110 (900s) and 20261124 (900s) -> earliest 20261110 wins with busiest_day_tied=true!
	library_stats_daily_row_t nov[] = {
		{20261110, "/sd/u.flac", 900, 0, "Mystery", "", ""},
		{20261124, "/sd/b.flac", 600, 5, "Track B", "Beta Duo", "Album B"},
		{20261124, "/sd/z.flac", 300, 4, "Track Z", "Zeta Band", "Album Z"},
		{20261115, "/sd/z2.flac", 300, 0, "Track Z2", "Zeta Band", "Album Z"},
		{20261118, "/sd/a.flac", 600, 4, "Track A", "Alpha Trio", "Album A"},
	};
	assert(library_stats_commit_batch(uid, 8801LL, 2, nov, 5, 0, 0) == LIBRARY_STATS_COMMIT_OK);

	library_stats_period_t pnov;
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202611, &pnov));
	assert(pnov.total_seconds == 2700); // Unknown artist's 900s IS included in total_seconds!
	assert(pnov.has_top_artist);
	assert(strcmp(pnov.top_artist.name, "Beta Duo") == 0); // 600s, 5 plays beats 600s, 4 plays!
	assert(pnov.has_runner_up);
	assert(strcmp(pnov.runner_up_artist.name, "Alpha Trio") == 0); // 600s, 4 plays beats Zeta Band by folded key!

	// Track ties: Track B (5 plays), then Track A vs Track Z (both 4 plays -> Track A has 600s > Track Z 300s!)
	assert(pnov.top_track_count == 3);
	assert(strcmp(pnov.top_tracks[0].title, "Track B") == 0);
	assert(strcmp(pnov.top_tracks[1].title, "Track A") == 0);
	assert(strcmp(pnov.top_tracks[2].title, "Track Z") == 0);

	// Busiest day tie: 20261110 has 900s, 20261124 has 600+300=900s -> earliest 20261110 + tied=true!
	assert(pnov.busiest_day == 20261110);
	assert(pnov.busiest_day_seconds == 900);
	assert(pnov.busiest_day_tied);

	scount = listeningstats_eligible_stories(&pnov, stories);
	assert(scount == 4);

	library_close();
	cleanup_dir(dir);
}

// 6. Pause collection, clear recap preserving library data, write frequency, and 365-day scale benchmark
static void test_controls_preservation_and_year_scale(void) {
	setenv("TZ", "UTC0", 1);
	tzset();

	char dir[256], cfg_path[320], db_path[320], f1[320];
	make_temp_dir(dir, sizeof(dir));
	snprintf(cfg_path, sizeof(cfg_path), "%s/config.ini", dir);
	snprintf(db_path, sizeof(db_path), "%s/library.db", dir);
	snprintf(f1, sizeof(f1), "%s/keep_all.flac", dir);
	create_dummy_audio_file(f1);

	config_init(cfg_path);
	assert(library_open(db_path));
	assert(library_test_seed_track(f1, "Evergreen", "Lena Vale", "Lena Vale", "Tidework"));

	// Seed PLAY_COUNTS, FAVOURITES, PLAY_HISTORY, and a user playlist
	library_note_play(f1);
	assert(library_fav_toggle(f1, "Evergreen", "Lena Vale"));
	library_history_add(f1, "Evergreen", "Lena Vale", 1780000000LL);
	library_playlist_row_t pl_row = {.seconds = 200, .present = true};
	snprintf(pl_row.path, sizeof(pl_row.path), "%s", f1);
	snprintf(pl_row.title, sizeof(pl_row.title), "Evergreen");
	snprintf(pl_row.artist, sizeof(pl_row.artist), "Lena Vale");
	assert(library_playlist_append("Roadtrip", &pl_row));

	// Measure write frequency over 1 simulated hour (3,600 1s ticks across 18 x 200s tracks)
	sim_mono = 20000.0;
	sim_clock_valid = true;
	sim_wall = make_local_time(2026, 1, 1, 9, 0, 0);
	listeningstats_set_clocks(test_mono_fn, test_clock_valid_fn, test_wall_fn);
	listeningstats_reset_runtime();
	listeningstats_set_paused(false);

	unsigned before_commits = listeningstats_commit_count();
	for (int trk = 0; trk < 18; trk++) {
		char path[340], title[64];
		snprintf(path, sizeof(path), "%s/t_%d.flac", dir, trk);
		snprintf(title, sizeof(title), "Song %d", trk);
		library_test_seed_track(path, title, "Lena Vale", "Lena Vale", "Album");
		play_ticks(path, 200.0, 0.0, 200, false);
	}
	assert(listeningstats_flush());
	unsigned hour_commits = listeningstats_commit_count() - before_commits;
	// 3,600 ticks must batch into <= 80 SQLite commits (~1 per 60s checkpoint + track change), never 3,600!
	assert(hour_commits > 0 && hour_commits <= 80);

	// Pause collection -> earns zero seconds while paused
	listeningstats_set_paused(true);
	assert(listeningstats_is_paused());
	play_ticks(f1, 200.0, 0.0, 180, false);
	stop_playback(f1, 180.0, 200.0);
	listeningstats_flush();

	library_stats_period_t pjan;
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202601, &pjan));
	assert(pjan.total_seconds == 3600);
	listeningstats_set_paused(false);

	// Clear recap data -> wipes dated stats while preserving Most Played, Favourites, History, and Playlists!
	assert(listeningstats_clear_recap());
	library_stats_overview_t ov;
	assert(library_stats_query_overview(&ov));
	assert(!ov.has_dated_data);
	assert(ov.tracking_start_day == 0);
	assert(ov.lifetime_total_plays == 1);
	assert(library_fav_contains(f1));
	assert(library_playlist_count("Roadtrip") == 1);
	library_history_item_t *hist = NULL;
	assert(library_history_items(&hist) == 1);
	free(hist);

	// Simulate 365 days of listening (16 distinct tracks/day = 5,840 daily rows across a full year)
	int64_t uid = library_stats_db_uid();
	time_t day_base = make_local_time(2026, 1, 1, 12, 0, 0);
	int64_t year_expected_secs = 0;
	for (int d = 0; d < 365; d++) {
		struct tm lt;
		time_t cur_t = day_base + (time_t)d * 86400;
		gmtime_r(&cur_t, &lt);
		int ymd = (lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday;

		library_stats_daily_row_t batch_rows[16];
		char paths[16][128], titles[16][64], artists[16][64];
		for (int k = 0; k < 16; k++) {
			int track_id = (d * 7 + k) % 240;
			int artist_id = track_id % 24;
			snprintf(paths[k], sizeof(paths[k]), "/sd/music/track_%03d.flac", track_id);
			snprintf(titles[k], sizeof(titles[k]), "Track %03d", track_id);
			snprintf(artists[k], sizeof(artists[k]), "Artist %02d", artist_id);
			int secs = 150 + ((d + k) % 90);
			batch_rows[k] = (library_stats_daily_row_t){
				.day = ymd,
				.path = paths[k],
				.seconds = secs,
				.plays = 1,
				.title = titles[k],
				.artist = artists[k],
				.album = "Collection",
			};
			year_expected_secs += secs;
		}
		assert(library_stats_commit_batch(uid, 990001LL, d + 1, batch_rows, 16, 0, 0) == LIBRARY_STATS_COMMIT_OK);
	}

	struct stat db_st;
	assert(stat(db_path, &db_st) == 0);

	struct timespec q0, q1, q2;
	clock_gettime(CLOCK_MONOTONIC, &q0);
	library_stats_overview_t year_ov;
	library_stats_period_t year_p, month_p;
	assert(library_stats_query_overview(&year_ov));
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_MONTH, 202611, &month_p));
	clock_gettime(CLOCK_MONOTONIC, &q1);
	assert(library_stats_query_period(LIBRARY_STATS_PERIOD_YEAR, 2026, &year_p));
	clock_gettime(CLOCK_MONOTONIC, &q2);

	double month_ms = (double)(q1.tv_sec - q0.tv_sec) * 1000.0 + (double)(q1.tv_nsec - q0.tv_nsec) / 1e6;
	double year_ms = (double)(q2.tv_sec - q1.tv_sec) * 1000.0 + (double)(q2.tv_nsec - q1.tv_nsec) / 1e6;

	printf("Listening stats metrics: 1h commits=%u, 365d db=%ld KB, month_query=%.2f ms, year_query=%.2f ms\n",
		   hour_commits, (long)(db_st.st_size / 1024), month_ms, year_ms);
	fflush(stdout);

	assert(year_ov.month_count == 12);
	assert(year_p.total_seconds == year_expected_secs);
	assert(year_p.listening_days == 365);
	assert(year_p.bucket_count == 12);
	// Database stays compact (< 2.5 MB) and queries run well within interactive frame budgets.
	assert(db_st.st_size < 2500000);
	assert(month_ms < 100.0 && year_ms < 150.0);

	library_close();
	cleanup_dir(dir);
}

int main(void) {
	test_empty_and_lifetime_first();
	test_intervals_seeks_repeats_and_screen_off();
	test_unknown_clock_midnight_dst_and_year_boundary();
	test_idempotency_missing_media_and_card_swap();
	test_rankings_ties_and_single_story();
	test_controls_preservation_and_year_scale();
	printf("Listening stats unit tests passed.\n");
	return 0;
}
