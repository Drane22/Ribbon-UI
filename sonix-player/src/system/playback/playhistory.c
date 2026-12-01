#include "playhistory.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "src/system/core/utils.h"
#include "src/system/device/clock.h"
#include "src/system/library/library.h"

#define HISTORY_QUEUE_CAP 32

typedef struct {
	char path[512];
	char title[256];
	char artist[256];
	long long when;
} history_item_t;

static pthread_mutex_t live_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t queue_wake = PTHREAD_COND_INITIALIZER;
// Broadcast whenever the queue shrinks: playhistory_flush waits on it for the
// queue to empty, playhistory_left for a free slot.
static pthread_cond_t queue_drained = PTHREAD_COND_INITIALIZER;
static struct {
	bool pending; // to be written down when it is left
	bool waiting; // to become pending once it plays
	char path[512];
	char title[256];
	char artist[256];
} live;

static history_item_t queue_buf[HISTORY_QUEUE_CAP];
static unsigned queue_head, queue_count;
static bool worker_started, worker_writing;

static void commit_item(const history_item_t *item) {
	// The library's title first, as the lists show it; the tags' when the file
	// is not in the index. Done off the GUI thread so track changes never block
	// on SQLite or SD card journal commits.
	char shown[sizeof(item->title)];
	if (!library_track_title(item->path, shown, sizeof(shown))) {
		snprintf(shown, sizeof(shown), "%s", item->title);
	}
	library_history_add(item->path, shown, item->artist, item->when);
}

static void *history_worker(void *unused) {
	(void)unused;
	thread_be_low_priority("playhistory");
	for (;;) {
		history_item_t item;
		pthread_mutex_lock(&live_lock);
		while (queue_count == 0) {
			pthread_cond_broadcast(&queue_drained);
			pthread_cond_wait(&queue_wake, &live_lock);
		}
		item = queue_buf[queue_head];
		queue_head = (queue_head + 1) % HISTORY_QUEUE_CAP;
		queue_count--;
		worker_writing = true;
		pthread_cond_broadcast(&queue_drained);
		pthread_mutex_unlock(&live_lock);

		commit_item(&item);

		pthread_mutex_lock(&live_lock);
		worker_writing = false;
		if (queue_count == 0) {
			pthread_cond_broadcast(&queue_drained);
		}
		pthread_mutex_unlock(&live_lock);
	}
	return NULL;
}

void playhistory_started(const char *path, const char *title, const char *artist, bool kept_out, bool waiting) {
	bool counts = path && path[0] && !kept_out;
	pthread_mutex_lock(&live_lock);
	live.pending = counts && !waiting;
	live.waiting = counts && waiting;
	snprintf(live.path, sizeof(live.path), "%s", path ? path : "");
	snprintf(live.title, sizeof(live.title), "%s", title ? title : "");
	snprintf(live.artist, sizeof(live.artist), "%s", artist ? artist : "");
	pthread_mutex_unlock(&live_lock);
}

void playhistory_resumed(void) {
	pthread_mutex_lock(&live_lock);
	if (live.waiting) {
		live.waiting = false;
		live.pending = true;
	}
	pthread_mutex_unlock(&live_lock);
}

void playhistory_left(void) {
	history_item_t item;
	bool sync_fallback = false;

	pthread_mutex_lock(&live_lock);
	bool pending = live.pending;
	live.pending = false;
	live.waiting = false;
	if (!pending) {
		pthread_mutex_unlock(&live_lock);
		return;
	}
	snprintf(item.path, sizeof(item.path), "%s", live.path);
	snprintf(item.title, sizeof(item.title), "%s", live.title);
	snprintf(item.artist, sizeof(item.artist), "%s", live.artist);
	// A time that is not known is not written down as one: the history would
	// file the entry under a day in 1970.
	item.when = clock_is_set() ? (long long)time(NULL) : 0;

	if (!worker_started) {
		pthread_t thread;
		if (pthread_create(&thread, NULL, history_worker, NULL) == 0) {
			pthread_detach(thread);
			worker_started = true;
			// Every way the database closes (card swap, factory reset,
			// shutdown) drains what is queued first, so an entry is never
			// written to a closed handle or to the next card's history.
			library_add_close_hook(playhistory_flush);
		}
	}
	// A full queue waits for the worker rather than committing this entry
	// ahead of older ones: the history is ordered by insertion, so jumping the
	// queue would list the newest track below tracks played before it.
	while (worker_started && queue_count >= HISTORY_QUEUE_CAP) {
		pthread_cond_signal(&queue_wake);
		pthread_cond_wait(&queue_drained, &live_lock);
	}
	if (worker_started) {
		unsigned tail = (queue_head + queue_count) % HISTORY_QUEUE_CAP;
		queue_buf[tail] = item;
		queue_count++;
		pthread_cond_signal(&queue_wake);
	} else {
		sync_fallback = true;
	}
	pthread_mutex_unlock(&live_lock);

	if (sync_fallback) {
		commit_item(&item);
	}
}

void playhistory_flush(void) {
	for (;;) {
		history_item_t item;
		bool have_item = false;

		pthread_mutex_lock(&live_lock);
		if (!worker_started && queue_count > 0) {
			item = queue_buf[queue_head];
			queue_head = (queue_head + 1) % HISTORY_QUEUE_CAP;
			queue_count--;
			have_item = true;
		} else {
			while (queue_count > 0 || worker_writing) {
				pthread_cond_signal(&queue_wake);
				pthread_cond_wait(&queue_drained, &live_lock);
			}
			pthread_mutex_unlock(&live_lock);
			return;
		}
		pthread_mutex_unlock(&live_lock);

		if (have_item) {
			commit_item(&item);
		}
	}
}
