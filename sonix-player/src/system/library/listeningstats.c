#define _GNU_SOURCE 1
#include "listeningstats.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "src/system/core/config.h"
#include "src/system/core/utils.h"
#include "src/system/device/clock.h"

#define STEP_MAX_SECS 5.0
#define CONTINUOUS_DRIFT_TOL_SECS 5.0
#define PAUSE_LATE_TOL_SECS 1.5
#define AGAIN_NEAR_START_SECS 5.0
#define AGAIN_BACK_SECS 10.0
#define PLAY_MIN_DURATION_SECS 30.0
#define PLAY_MAX_THRESHOLD_SECS 240.0
#define CHECKPOINT_INTERVAL_SECS 60.0
#define PENDING_DAILY_CAP 64
#define RETRY_DELAY_US 10000000

typedef struct {
	int day;
	char path[512];
	int seconds;
	int plays;
	char title[256];
	char artist[256];
	char album[256];
} pending_daily_t;

// Two locks, always taken in this order when both are needed:
//
//   commit_lock  serialises everything that talks to SQLite: the background
//                worker and the synchronous listeningstats_flush() callers
//                (library close, sleep, shutdown, the recap page's worker).
//   stats_lock   guards the in-memory accounting below. The GUI thread takes
//                only this one, and never for longer than it takes to add to
//                the buffer -- it never waits on the database.
//
// Rows are resolved against the library (title/artist/album, and whether the
// file is indexed at all) on the committing side, so the GUI thread does no
// lookups either. Rows for files outside the library are dropped there.
static pthread_mutex_t stats_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t commit_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t flush_wake = PTHREAD_COND_INITIALIZER;
static bool hook_registered;
static bool worker_started;
static bool flush_requested;
static bool overflow_logged;

static listeningstats_mono_fn g_mono_fn;
static listeningstats_clock_valid_fn g_clock_valid_fn;
static listeningstats_wall_fn g_wall_fn;

static struct {
	char file[512];
	bool skip;
	bool was_playing;
	bool play_counted;
	double duration;
	double play_listened;
	double last_mono;
	double last_position;
	int last_day;
} active;

// Accounting not yet handed to the committer. Undated listening (clock not
// set) is kept as day-0 rows per path, so it can be filtered against the
// library like everything else before it is summed into the undated counters.
static struct {
	int64_t session_id;
	int next_seq;
	double dated_frac;
	double undated_frac;
	double last_flush_mono;
	pending_daily_t rows[PENDING_DAILY_CAP];
	int row_count;
	unsigned commits;
} batch;

// The batch being committed, under commit_lock. It keeps its (session, seq)
// and its resolved contents until a commit succeeds, so a retry after a
// transient error is the identical, idempotent transaction.
static struct {
	bool valid;
	int64_t session_id;
	int seq;
	pending_daily_t rows[PENDING_DAILY_CAP];
	library_stats_daily_row_t views[PENDING_DAILY_CAP];
	int n;
	int undated_seconds;
	int undated_plays;
} inflight;

// The card the committer writes to; 0 until learned, and reset by the library
// close hook so a new card is asked for its own id.
static int64_t commit_uid;

static double default_mono_now(void) {
	struct timespec ts = {0, 0};
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static bool default_clock_valid(void) { return clock_is_set(); }

static time_t default_wall_now(void) { return time(NULL); }

static double mono_now(void) { return g_mono_fn ? g_mono_fn() : default_mono_now(); }

static bool clock_valid_now(void) { return g_clock_valid_fn ? g_clock_valid_fn() : default_clock_valid(); }

static time_t wall_now(void) { return g_wall_fn ? g_wall_fn() : default_wall_now(); }

static int64_t new_session_id(void) {
	uint64_t v = 0;
	FILE *ur = fopen("/dev/urandom", "rb");
	if (ur) {
		size_t got = fread(&v, 1, sizeof(v), ur);
		fclose(ur);
		if (got == sizeof(v)) {
			v &= 0x7fffffffffffffffULL;
			if (v != 0) {
				return (int64_t)v;
			}
		}
	}
	struct timespec ts = {0, 0};
	clock_gettime(CLOCK_MONOTONIC, &ts);
	static uint64_t salt = 0x517cc1b727220a95ULL;
	salt += 0x9e3779b97f4a7c15ULL;
	v = ((uint64_t)ts.tv_sec << 32) ^ (uint64_t)ts.tv_nsec ^ ((uint64_t)getpid() << 16) ^ salt;
	v &= 0x7fffffffffffffffULL;
	return v ? (int64_t)v : 1;
}

static void ensure_session_locked(double now_m) {
	if (batch.session_id == 0) {
		batch.session_id = new_session_id();
		batch.next_seq = 1;
		batch.last_flush_mono = now_m;
	}
	if (batch.next_seq <= 0) {
		batch.next_seq = 1;
	}
}

static double play_threshold(double duration) {
	if (duration < PLAY_MIN_DURATION_SECS) {
		return -1.0;
	}
	double half = duration * 0.5;
	return half < PLAY_MAX_THRESHOLD_SECS ? half : PLAY_MAX_THRESHOLD_SECS;
}

static int local_day_of(time_t t, struct tm *lt_out) {
	struct tm lt;
	memset(&lt, 0, sizeof(lt));
	if (!localtime_r(&t, &lt)) {
		return 0;
	}
	if (lt_out) {
		*lt_out = lt;
	}
	int year = lt.tm_year + 1900;
	int mon = lt.tm_mon + 1;
	int mday = lt.tm_mday;
	if (year < 1970 || year > 9999 || mon < 1 || mon > 12 || mday < 1 || mday > 31) {
		return 0;
	}
	return year * 10000 + mon * 100 + mday;
}

static bool has_pending_locked(void) { return batch.row_count > 0; }

static void clear_pending_locked(void) { batch.row_count = 0; }

// Moves the buffer into `inflight` and resolves it against the library.
// commit_lock held. False when there is nothing to commit.
static bool take_snapshot(void) {
	if (inflight.valid) {
		return true;
	}
	pthread_mutex_lock(&stats_lock);
	if (batch.row_count == 0) {
		pthread_mutex_unlock(&stats_lock);
		return false;
	}
	pending_daily_t *raw = inflight.rows;
	int count = batch.row_count;
	memcpy(raw, batch.rows, (size_t)count * sizeof(raw[0]));
	ensure_session_locked(mono_now());
	inflight.session_id = batch.session_id;
	inflight.seq = batch.next_seq++;
	batch.row_count = 0;
	pthread_mutex_unlock(&stats_lock);

	int n = 0;
	inflight.undated_seconds = 0;
	inflight.undated_plays = 0;
	for (int i = 0; i < count; i++) {
		pending_daily_t *r = &raw[i];
		if (!library_stats_track_lookup(r->path, r->title, sizeof(r->title), r->artist, sizeof(r->artist), r->album,
										sizeof(r->album))) {
			continue; // not in this card's library: not counted
		}
		if (r->day <= 0) {
			inflight.undated_seconds += r->seconds;
			inflight.undated_plays += r->plays;
			continue;
		}
		if (n != i) {
			raw[n] = *r;
		}
		library_stats_daily_row_t *v = &inflight.views[n];
		v->day = raw[n].day;
		v->path = raw[n].path;
		v->seconds = raw[n].seconds;
		v->plays = raw[n].plays;
		v->title = raw[n].title;
		v->artist = raw[n].artist;
		v->album = raw[n].album;
		n++;
	}
	inflight.n = n;
	inflight.valid = true;
	return true;
}

// commit_lock held.
static library_stats_commit_result_t commit_inflight(void) {
	if (inflight.n == 0 && inflight.undated_seconds == 0 && inflight.undated_plays == 0) {
		inflight.valid = false;
		return LIBRARY_STATS_COMMIT_OK;
	}
	if (commit_uid == 0) {
		commit_uid = library_stats_db_uid();
	}
	library_stats_commit_result_t res =
		library_stats_commit_batch(commit_uid, inflight.session_id, inflight.seq, inflight.views, inflight.n,
								   inflight.undated_seconds, inflight.undated_plays);
	if (res == LIBRARY_STATS_COMMIT_OK || res == LIBRARY_STATS_COMMIT_DUPLICATE) {
		inflight.valid = false;
		if (res == LIBRARY_STATS_COMMIT_OK) {
			pthread_mutex_lock(&stats_lock);
			batch.commits++;
			pthread_mutex_unlock(&stats_lock);
		}
	} else if (res == LIBRARY_STATS_COMMIT_CARD_MISMATCH) {
		// Card/database removed or swapped: discard this batch rather than
		// misattribute it to the replacement card, and start a fresh session
		// against whichever card is there now.
		inflight.valid = false;
		commit_uid = library_stats_db_uid();
		pthread_mutex_lock(&stats_lock);
		batch.dated_frac = 0.0;
		batch.undated_frac = 0.0;
		batch.session_id = new_session_id();
		batch.next_seq = 1;
		pthread_mutex_unlock(&stats_lock);
	}
	// LIBRARY_STATS_COMMIT_ERROR (busy/IO): inflight stays as it is for an
	// idempotent retry with the same (session_id, seq).
	return res;
}

// Commits everything buffered so far. commit_lock held.
static bool commit_all(void) {
	// Bounded: the GUI thread may keep adding while this runs, and what it adds
	// after the last pass is the next request's work.
	for (int pass = 0; pass < 4; pass++) {
		if (!take_snapshot()) {
			return true;
		}
		library_stats_commit_result_t res = commit_inflight();
		if (res == LIBRARY_STATS_COMMIT_ERROR || res == LIBRARY_STATS_COMMIT_CARD_MISMATCH) {
			return false;
		}
	}
	return true;
}

static void *commit_worker(void *unused) {
	(void)unused;
	thread_be_low_priority("lstats");
	for (;;) {
		pthread_mutex_lock(&stats_lock);
		while (!flush_requested) {
			pthread_cond_wait(&flush_wake, &stats_lock);
		}
		flush_requested = false;
		pthread_mutex_unlock(&stats_lock);

		pthread_mutex_lock(&commit_lock);
		bool ok = commit_all();
		bool retry = !ok && inflight.valid;
		pthread_mutex_unlock(&commit_lock);

		if (retry) {
			// A busy or failing card: try again later rather than spinning.
			usleep(RETRY_DELAY_US);
			pthread_mutex_lock(&stats_lock);
			flush_requested = true;
			pthread_mutex_unlock(&stats_lock);
		}
	}
	return NULL;
}

// Asks the worker to commit what is buffered. stats_lock held; never blocks.
static void request_flush_locked(double now_m) {
	batch.last_flush_mono = now_m;
	if (!has_pending_locked()) {
		return;
	}
	if (!worker_started) {
		pthread_t thread;
		if (pthread_create(&thread, NULL, commit_worker, NULL) != 0) {
			return; // left buffered for the next synchronous flush
		}
		pthread_detach(thread);
		worker_started = true;
	}
	flush_requested = true;
	pthread_cond_signal(&flush_wake);
}

static void add_daily_locked(double now_m, int day, const char *path, int seconds, int plays, const char *title,
							 const char *artist, const char *album) {
	if (day < 0 || !path || !path[0] || (seconds <= 0 && plays <= 0)) {
		return;
	}
	for (int i = 0; i < batch.row_count; i++) {
		if (batch.rows[i].day == day && strcasecmp(batch.rows[i].path, path) == 0) {
			batch.rows[i].seconds += seconds;
			batch.rows[i].plays += plays;
			if (title && title[0]) {
				snprintf(batch.rows[i].title, sizeof(batch.rows[i].title), "%s", title);
			}
			if (artist && artist[0]) {
				snprintf(batch.rows[i].artist, sizeof(batch.rows[i].artist), "%s", artist);
			}
			if (album && album[0]) {
				snprintf(batch.rows[i].album, sizeof(batch.rows[i].album), "%s", album);
			}
			return;
		}
	}
	if (batch.row_count >= PENDING_DAILY_CAP) {
		request_flush_locked(now_m);
		// The committer is stuck (a busy or failing card) and the buffer is
		// full. Keep the listening rather than drop it: fold it into this
		// track's row for another day, which keeps the total and the track's
		// count right at the cost of the day it is filed under.
		for (int i = 0; i < batch.row_count; i++) {
			if (strcasecmp(batch.rows[i].path, path) == 0) {
				batch.rows[i].seconds += seconds;
				batch.rows[i].plays += plays;
				return;
			}
		}
		if (!overflow_logged) {
			fprintf(stderr, "listeningstats: buffer full while the card is not taking commits; dropping listening\n");
			overflow_logged = true;
		}
		return;
	}
	pending_daily_t *dst = &batch.rows[batch.row_count++];
	memset(dst, 0, sizeof(*dst));
	dst->day = day;
	snprintf(dst->path, sizeof(dst->path), "%s", path);
	dst->seconds = seconds;
	dst->plays = plays;
	snprintf(dst->title, sizeof(dst->title), "%s", title ? title : "");
	snprintf(dst->artist, sizeof(dst->artist), "%s", artist ? artist : "");
	snprintf(dst->album, sizeof(dst->album), "%s", album ? album : "");
}

static void add_undated_locked(double now_m, double step, int new_plays) {
	batch.undated_frac += step;
	int whole = (int)floor(batch.undated_frac + 1e-9);
	if (whole > 0) {
		batch.undated_frac -= (double)whole;
		if (batch.undated_frac < 0.0) {
			batch.undated_frac = 0.0;
		}
	} else {
		whole = 0;
	}
	add_daily_locked(now_m, 0, active.file, whole, new_plays, NULL, NULL, NULL);
}

// Attributes `step` monotonic playing seconds (and at most 1 newly qualified play
// reached `qual_offset` seconds into `step`) onto either undated counters or
// local calendar days, splitting cleanly at local midnight boundaries.
static bool attribute_step_locked(double now_m, double step, int new_plays, double qual_offset) {
	if (step <= 0.0 && new_plays <= 0) {
		return false;
	}
	if (!clock_valid_now()) {
		add_undated_locked(now_m, step, new_plays);
		active.last_day = 0;
		return false;
	}

	double wall_end = (double)wall_now();
	double wall_start = wall_end - step;
	time_t start_sec = (time_t)floor(wall_start);
	time_t end_sec = (time_t)floor(wall_end > wall_start ? wall_end - 1e-6 : wall_end);

	int start_day = local_day_of(start_sec, NULL);
	int end_day = local_day_of(end_sec, NULL);
	if (start_day <= 0 || end_day <= 0) {
		add_undated_locked(now_m, step, new_plays);
		return false;
	}

	bool crossed_midnight = (active.last_day > 0 && start_day != active.last_day) || (start_day != end_day);

	if (start_day == end_day) {
		batch.dated_frac += step;
		int whole = (int)floor(batch.dated_frac + 1e-9);
		if (whole > 0) {
			batch.dated_frac -= (double)whole;
			if (batch.dated_frac < 0.0) {
				batch.dated_frac = 0.0;
			}
			add_daily_locked(now_m, end_day, active.file, whole, 0, NULL, NULL, NULL);
		}
		if (new_plays > 0) {
			add_daily_locked(now_m, end_day, active.file, 0, new_plays, NULL, NULL, NULL);
		}
		active.last_day = end_day;
		return crossed_midnight;
	}

	// Midnight (or multi-midnight / DST / year-end) split: slice [wall_start, wall_end]
	// at each local 00:00:00 boundary using mktime() with tm_isdst = -1.
	int qual_day = end_day;
	if (new_plays > 0) {
		if (qual_offset < 0.0) {
			qual_offset = 0.0;
		}
		if (qual_offset > step) {
			qual_offset = step;
		}
		double qual_wall = wall_start + qual_offset;
		int qd = local_day_of((time_t)floor(qual_wall > wall_start ? qual_wall - 1e-6 : qual_wall), NULL);
		if (qd > 0) {
			qual_day = qd;
		}
	}

	double cursor = wall_start;
	int guard = 0;
	while (cursor + 1e-9 < wall_end && guard++ < 400) {
		time_t cur_sec = (time_t)floor(cursor);
		struct tm lt;
		int cur_day = local_day_of(cur_sec, &lt);
		if (cur_day <= 0) {
			break;
		}
		struct tm next_tm = lt;
		next_tm.tm_mday += 1;
		next_tm.tm_hour = 0;
		next_tm.tm_min = 0;
		next_tm.tm_sec = 0;
		next_tm.tm_isdst = -1;
		time_t next_mid = mktime(&next_tm);
		if (next_mid <= cur_sec) {
			next_mid = cur_sec + 86400;
		}

		double seg_end = ((double)next_mid < wall_end) ? (double)next_mid : wall_end;
		double seg = seg_end - cursor;
		if (seg > 0.0) {
			batch.dated_frac += seg;
			int whole = (int)floor(batch.dated_frac + 1e-9);
			if (whole > 0) {
				batch.dated_frac -= (double)whole;
				if (batch.dated_frac < 0.0) {
					batch.dated_frac = 0.0;
				}
				add_daily_locked(now_m, cur_day, active.file, whole, 0, NULL, NULL, NULL);
			}
		}
		cursor = seg_end;
		active.last_day = cur_day;
	}

	if (new_plays > 0) {
		add_daily_locked(now_m, qual_day, active.file, 0, new_plays, NULL, NULL, NULL);
	}
	return true;
}

static void record_active_interval_locked(double now_m, bool still_playing, double new_pos, double duration) {
	if (!active.was_playing || !active.file[0] || active.skip) {
		return;
	}

	double raw_step = now_m - active.last_mono;
	if (raw_step <= 0.0) {
		return;
	}

	double eff_step = 0.0;
	double pos_delta = new_pos - active.last_position;
	if (still_playing) {
		if (raw_step < STEP_MAX_SECS) {
			eff_step = raw_step;
		} else if (pos_delta > 0.0 && fabs(pos_delta - raw_step) <= CONTINUOUS_DRIFT_TOL_SECS) {
			// Continuous screen-off / sparse-transition playback where audio
			// position advanced in lockstep with the monotonic clock. The
			// position is the truth when it advanced by less.
			eff_step = fmin(raw_step, pos_delta);
		}
	} else {
		if (new_pos > 0.0 && pos_delta >= 0.0) {
			if (raw_step < STEP_MAX_SECS) {
				eff_step = (raw_step > pos_delta + PAUSE_LATE_TOL_SECS) ? pos_delta : raw_step;
			} else if (pos_delta > 0.0 && fabs(pos_delta - raw_step) <= CONTINUOUS_DRIFT_TOL_SECS) {
				eff_step = fmin(raw_step, pos_delta);
			}
		} else if (raw_step < STEP_MAX_SECS) {
			eff_step = raw_step;
		}
	}

	if (eff_step <= 0.0) {
		return;
	}

	double eff_dur = duration > 0.0 ? duration : active.duration;
	double prev_listened = active.play_listened;
	active.play_listened += eff_step;

	int new_plays = 0;
	double qual_offset = eff_step;
	double thresh = play_threshold(eff_dur);
	if (!active.play_counted && thresh > 0.0 && active.play_listened + 1e-9 >= thresh) {
		active.play_counted = true;
		new_plays = 1;
		qual_offset = thresh - prev_listened;
		if (qual_offset < 0.0) {
			qual_offset = 0.0;
		}
	}

	bool midnight_split = attribute_step_locked(now_m, eff_step, new_plays, qual_offset);
	if (midnight_split || (now_m - batch.last_flush_mono) >= CHECKPOINT_INTERVAL_SECS) {
		request_flush_locked(now_m);
	}
}

// Every way the database closes drains what is buffered into it first, then
// forgets its id so the next card is asked for its own.
static void on_library_closing(void) {
	pthread_mutex_lock(&commit_lock);
	commit_all();
	// Whatever the closing card would not take is that card's, already resolved
	// against its library: never carry it over to be retried on the next one.
	inflight.valid = false;
	commit_uid = 0;
	pthread_mutex_lock(&stats_lock);
	clear_pending_locked();
	batch.last_flush_mono = mono_now();
	pthread_mutex_unlock(&stats_lock);
	pthread_mutex_unlock(&commit_lock);
}

void listeningstats_init(void) {
	pthread_mutex_lock(&stats_lock);
	if (!hook_registered) {
		library_add_close_hook(on_library_closing);
		hook_registered = true;
	}
	ensure_session_locked(mono_now());
	pthread_mutex_unlock(&stats_lock);
}

bool listeningstats_is_paused(void) { return config_get_bool("stats", "paused", false); }

void listeningstats_set_paused(bool paused) {
	pthread_mutex_lock(&stats_lock);
	double now_m = mono_now();
	if (paused) {
		request_flush_locked(now_m);
	}
	memset(&active, 0, sizeof(active));
	pthread_mutex_unlock(&stats_lock);

	config_set_bool("stats", "paused", paused);
	config_save();
}

void listeningstats_note_playback(const listeningstats_playback_t *now) {
	if (!now) {
		return;
	}
	if (!hook_registered) {
		listeningstats_init();
	}
	if (listeningstats_is_paused()) {
		pthread_mutex_lock(&stats_lock);
		if (active.file[0]) {
			memset(&active, 0, sizeof(active));
		}
		pthread_mutex_unlock(&stats_lock);
		return;
	}

	pthread_mutex_lock(&stats_lock);
	double t = mono_now();
	ensure_session_locked(t);

	const char *file = now->file ? now->file : "";
	bool same = active.file[0] && file[0] && strcmp(active.file, file) == 0;
	bool again = same && now->playing && now->position < AGAIN_NEAR_START_SECS &&
				 (now->position + AGAIN_BACK_SECS < active.last_position);

	if (!same) {
		if (active.was_playing) {
			// The outgoing track was audible up to the change: credit the gap
			// since its last sample (sparse with the screen off), but no
			// further than the end of the track.
			double tail_pos = active.last_position + (t - active.last_mono);
			if (active.duration > 0.0 && tail_pos > active.duration) {
				tail_pos = active.duration;
			}
			record_active_interval_locked(t, true, tail_pos, active.duration);
		}
		request_flush_locked(t);
		memset(&active, 0, sizeof(active));
		if (now->playing && file[0] && !now->skip) {
			snprintf(active.file, sizeof(active.file), "%s", file);
			active.skip = false;
			active.was_playing = true;
			active.duration = now->duration;
			active.last_mono = t;
			active.last_position = now->position;
			if (clock_valid_now()) {
				active.last_day = local_day_of(wall_now(), NULL);
			}
		}
		pthread_mutex_unlock(&stats_lock);
		return;
	}

	if (now->duration > 0.0) {
		active.duration = now->duration;
	}
	if (now->skip) {
		active.skip = true;
		active.was_playing = false;
		pthread_mutex_unlock(&stats_lock);
		return;
	}

	if (again) {
		// Finish attributing the step up to the repeat wrap, then start a fresh
		// play-eligibility window so repeated plays qualify independently.
		if (active.was_playing) {
			double step = t - active.last_mono;
			if (step > 0.0 && step < STEP_MAX_SECS) {
				double pre_wrap = step > now->position ? (step - now->position) : 0.0;
				if (pre_wrap > 0.0) {
					record_active_interval_locked(active.last_mono + pre_wrap, true, active.last_position + pre_wrap,
												  active.duration);
					active.last_mono += pre_wrap;
				}
			}
		}
		active.play_counted = false;
		active.play_listened = 0.0;
		active.last_position = 0.0;
	}

	if (now->playing) {
		if (active.was_playing) {
			record_active_interval_locked(t, true, now->position, active.duration);
		} else if (clock_valid_now()) {
			active.last_day = local_day_of(wall_now(), NULL);
		}
		active.was_playing = true;
		active.last_mono = t;
		active.last_position = now->position;
	} else {
		if (active.was_playing) {
			record_active_interval_locked(t, false, now->position, active.duration);
			active.was_playing = false;
			request_flush_locked(t);
		}
		active.last_mono = t;
		if (now->position >= 0.0) {
			active.last_position = now->position;
		}
	}

	pthread_mutex_unlock(&stats_lock);
}

bool listeningstats_flush(void) {
	pthread_mutex_lock(&commit_lock);
	bool ok = commit_all();
	pthread_mutex_unlock(&commit_lock);
	pthread_mutex_lock(&stats_lock);
	batch.last_flush_mono = mono_now();
	pthread_mutex_unlock(&stats_lock);
	return ok;
}

void listeningstats_reset_runtime(void) {
	pthread_mutex_lock(&commit_lock);
	inflight.valid = false;
	commit_uid = 0;
	pthread_mutex_lock(&stats_lock);
	memset(&active, 0, sizeof(active));
	memset(&batch, 0, sizeof(batch));
	batch.session_id = new_session_id();
	batch.next_seq = 1;
	batch.last_flush_mono = mono_now();
	pthread_mutex_unlock(&stats_lock);
	pthread_mutex_unlock(&commit_lock);
}

bool listeningstats_clear_recap(void) {
	pthread_mutex_lock(&commit_lock);
	inflight.valid = false;
	pthread_mutex_lock(&stats_lock);
	clear_pending_locked();
	batch.dated_frac = 0.0;
	batch.undated_frac = 0.0;
	batch.session_id = new_session_id();
	batch.next_seq = 1;
	batch.last_flush_mono = mono_now();
	memset(&active, 0, sizeof(active));
	pthread_mutex_unlock(&stats_lock);
	pthread_mutex_unlock(&commit_lock);

	return library_stats_clear_recap();
}

int listeningstats_eligible_stories(const library_stats_period_t *period,
									listeningstats_story_t out[LISTENING_STORY_COUNT]) {
	if (!period || !period->valid || !out) {
		return 0;
	}
	if (period->total_seconds <= 0 && period->total_plays <= 0) {
		return 0;
	}

	int n = 0;
	out[n++] = LISTENING_STORY_TIME;
	if (period->has_top_artist && period->top_artist.name[0] != '\0') {
		out[n++] = LISTENING_STORY_ARTIST;
	}
	if (period->top_track_count > 0) {
		out[n++] = LISTENING_STORY_REPEAT;
	}
	if (period->listening_days >= 2 && period->busiest_day > 0 && period->max_bucket_minutes > 0) {
		out[n++] = LISTENING_STORY_RHYTHM;
	}
	return n;
}

unsigned listeningstats_commit_count(void) {
	pthread_mutex_lock(&stats_lock);
	unsigned c = batch.commits;
	pthread_mutex_unlock(&stats_lock);
	return c;
}

void listeningstats_set_clocks(listeningstats_mono_fn mono_fn, listeningstats_clock_valid_fn clock_valid_fn,
							   listeningstats_wall_fn wall_fn) {
	pthread_mutex_lock(&stats_lock);
	g_mono_fn = mono_fn;
	g_clock_valid_fn = clock_valid_fn;
	g_wall_fn = wall_fn;
	pthread_mutex_unlock(&stats_lock);
}
