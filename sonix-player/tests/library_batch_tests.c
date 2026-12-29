// User writes made while a scan holds its transaction open must leave that
// transaction alone, and a scan must wait for a playlist being written.
// The library is included rather than linked: the point is its private handle.
#include "src/system/library/library.c"

#include <assert.h>
#include <stdatomic.h>

static void scan_begin(void) {
	assert(exec("BEGIN"));
	assert(exec("INSERT INTO GENRE_TABLE(genre) VALUES('scanned')"));
}

static void scan_commit(void) {
	assert(!sqlite3_get_autocommit(db)); // still the scan's
	assert(exec("COMMIT"));
	assert(count_rows("SELECT COUNT(*) FROM GENRE_TABLE") == 1);
	assert(exec("DELETE FROM GENRE_TABLE"));
}

static atomic_bool waited;
static void *waiting_scan(void *unused) {
	(void)unused;
	pthread_mutex_lock(&db_lock);
	playlist_writers_wait_locked();
	assert(exec("BEGIN"));
	assert(exec("COMMIT"));
	waited = true;
	pthread_mutex_unlock(&db_lock);
	return NULL;
}

int main(void) {
	char dir[64] = "/tmp/sonix-batch-XXXXXX", path[128], cfg[128];
	assert(mkdtemp(dir));
	snprintf(path, sizeof(path), "%s/library.db", dir);
	snprintf(cfg, sizeof(cfg), "%s/config.ini", dir);
	config_init(cfg);
	assert(library_open(path));

	const char *const tracks[] = {"/a.flac", "/b.flac", "/c.flac"};
	const library_fav_row_t favs[] = {{"/a.flac", "A", ""}, {"/b.flac", "B", ""}};
	assert(library_playlist_create("p"));
	for (int i = 0; i < 3; i++) {
		library_playlist_row_t row = {{0}, {0}, {0}, -1, true};
		snprintf(row.path, sizeof(row.path), "%s", tracks[i]);
		assert(library_playlist_append("p", &row));
	}

	// Each once inside a scan's transaction and once on its own.
	for (int scanning = 1; scanning >= 0; scanning--) {
		if (scanning) scan_begin();
		assert(library_fav_add_many(favs, 2) == 2);
		if (scanning) scan_commit(), scan_begin();
		assert(library_fav_remove_many(tracks, 2) == 2);
		if (scanning) scan_commit(), scan_begin();
		assert(library_playlist_move("p", 0, 2));
		if (scanning) scan_commit(), scan_begin();
		library_queue_save(tracks, 3, 1, true);
		if (scanning) scan_commit();
		assert(sqlite3_get_autocommit(db));
	}
	const int first = 0;
	scan_begin();
	assert(library_playlist_remove_positions("p", &first, 1) == 1);
	scan_commit();
	assert(library_playlist_count("p") == 2);

	char **queue = NULL;
	int index = 0;
	bool custom = false;
	assert(library_queue_load(&queue, &index, &custom) == 3 && index == 1 && custom);
	library_queue_free(queue, 3);

	library_playlist_writer_t *writer = library_playlist_write_begin("w");
	assert(writer);
	pthread_t scan;
	assert(pthread_create(&scan, NULL, waiting_scan, NULL) == 0);
	usleep(100 * 1000);
	assert(!waited);
	library_playlist_row_t row = {"/a.flac", "A", "", -1, true};
	assert(library_playlist_write_row(writer, &row));
	assert(library_playlist_write_end(writer, true));
	pthread_join(scan, NULL);
	assert(waited && library_playlist_count("w") == 1);

	remove(path);
	remove(cfg);
	rmdir(dir);
	puts("library batch tests passed");
	return 0;
}
