#ifndef LISTENINGSTATS_H
#define LISTENINGSTATS_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "src/system/library/library.h"

// Local indexed-music listening time and qualifying-play collector for
// Music -> Listening stats and the Ribbon recap.
//
// Scope in v1 ("Library listening"):
//   - Tracks present in MEDIA_TABLE only.
//   - Excludes radio, podcasts, audiobooks, Qobuz/Tidal streaming caches,
//     DLNA, Bluetooth receiver, and USB DAC.
//   - Monotonic elapsed clock across playing intervals; paused, stopped,
//     buffering/opening, and restored-but-unplayed items earn zero time.
//   - Seeks add zero duration; repeated plays of the same track qualify
//     separately when restarted near the beginning.
//   - Splits intervals crossing local midnight at the exact boundary and
//     routes unknown-clock intervals to undated counters without inventing
//     a calendar month.

typedef struct {
	bool playing; // actively rendering audible frames (not paused, stopped, or opening)
	const char *file;
	double position;
	double duration;
	bool skip; // external/non-library-music source (radio, audiobook, podcast, stream, receiver)
} listeningstats_playback_t;

typedef enum {
	LISTENING_STORY_TIME = 0,
	LISTENING_STORY_ARTIST = 1,
	LISTENING_STORY_REPEAT = 2,
	LISTENING_STORY_RHYTHM = 3,
	LISTENING_STORY_COUNT = 4,
} listeningstats_story_t;

typedef double (*listeningstats_mono_fn)(void);
typedef bool (*listeningstats_clock_valid_fn)(void);
typedef time_t (*listeningstats_wall_fn)(void);

// Registers the library_close() flush hook. Safe to call multiple times.
void listeningstats_init(void);

// Advances interval tracking from a periodic sample or playback-state transition.
void listeningstats_note_playback(const listeningstats_playback_t *now);

// Commits any buffered dated/undated listening increments to SQLite.
bool listeningstats_flush(void);

// Resets in-memory runtime tracking state (used on recap clear and in tests).
void listeningstats_reset_runtime(void);

// User control: [stats] paused in device_config.ini.
bool listeningstats_is_paused(void);
void listeningstats_set_paused(bool paused);

// Clears dated recap records and undated counters while preserving PLAY_COUNTS,
// FAVOURITES, PLAY_HISTORY, and playlists.
bool listeningstats_clear_recap(void);

// Computes the ordered list of eligible Ribbon Recap stories (1..4) for `period`,
// skipping empty slides when artist, qualifying-play, or multi-day rhythm data
// is absent.
int listeningstats_eligible_stories(const library_stats_period_t *period,
									listeningstats_story_t out[LISTENING_STORY_COUNT]);

// Number of SQLite batch commits completed in the current runtime session.
unsigned listeningstats_commit_count(void);

// Injects deterministic clocks for unit tests (pass NULLs to restore system clocks).
void listeningstats_set_clocks(listeningstats_mono_fn mono_fn, listeningstats_clock_valid_fn clock_valid_fn,
							   listeningstats_wall_fn wall_fn);

#endif /* LISTENINGSTATS_H */
