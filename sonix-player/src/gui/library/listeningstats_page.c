#define _GNU_SOURCE 1
#include "listeningstats_page.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/library/medialist.h"
#include "src/gui/library/playlistpage.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/nowplaying/trackmenu.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/popover.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/core/lang.h"
#include "src/system/device/clock.h"
#include "src/system/library/library.h"
#include "src/system/library/listeningstats.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/playlist.h"

lv_obj_t *listeningstats_screen;
lv_obj_t *listeningrecap_screen;

static gui_config_t *page_cfg;

// ---------------------------------------------------------------------------
// Off-thread period & overview query worker (latest-request-wins, bounded RAM)
// ---------------------------------------------------------------------------

typedef struct {
	uint32_t req_id;
	library_stats_period_kind_t wanted_kind;
	int wanted_key; // 0 = pick latest available for wanted_kind
	library_stats_overview_t overview;
	library_stats_period_t period;
	char cached_art_path[512];
	bool overview_ok;
} query_payload_t;

static pthread_mutex_t worker_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t worker_cond = PTHREAD_COND_INITIALIZER;
static bool worker_started;
static bool worker_has_job;
static uint32_t next_req_id = 1;
static uint32_t active_req_id;
static uint32_t cancelled_req_id;
static library_stats_period_kind_t job_kind;
static int job_key;

// State owned by the LVGL thread
static bool summary_visible;
static bool recap_visible;
static library_stats_period_kind_t selected_kind = LIBRARY_STATS_PERIOD_MONTH;
static int selected_key;
static library_stats_overview_t cur_overview;
static library_stats_period_t cur_period;
static listeningstats_story_t cur_stories[LISTENING_STORY_COUNT];
static int cur_story_count;
static int cur_story_index;

// Cached cover image for Story 2 (owned by GUI thread; freed on change/unload)
static cover_image_t artist_cover;
static bool has_artist_cover;

// Track action popover state
static char action_track_path[512];
static char action_track_title[256];
static char action_track_album[256];

// Summary widgets
static lv_obj_t *summary_container;
static lv_obj_t *empty_card;
static lv_obj_t *empty_label;
static lv_obj_t *undated_label;

static lv_obj_t *dated_card;
static lv_obj_t *scope_label;
static lv_obj_t *paused_badge;
static lv_obj_t *mode_month_pill;
static lv_obj_t *mode_year_pill;
static lv_obj_t *prev_period_btn;
static lv_obj_t *period_title_label;
static lv_obj_t *next_period_btn;
static lv_obj_t *since_label;
static lv_obj_t *summary_minutes_label;
static lv_obj_t *summary_sub_label;
static lv_obj_t *view_recap_btn;
static lv_obj_t *view_recap_label;

static lv_obj_t *lifetime_section;
static lv_obj_t *lifetime_heading_label;
static lv_obj_t *lifetime_see_all_btn;
static lv_obj_t *lifetime_see_all_label;
static lv_obj_t *lifetime_rows[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *lifetime_rank_labels[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *lifetime_title_labels[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *lifetime_artist_labels[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *lifetime_count_labels[LIBRARY_STATS_TOP_TRACKS_MAX];

static lv_obj_t *pause_switch;
static lv_obj_t *clear_recap_row;

// Single reusable Recap story screen widgets
static lv_obj_t *recap_wallpaper;
static lv_obj_t *recap_surface;
static lv_obj_t *recap_back_edge;
static lv_obj_t *recap_seg_row;
static lv_obj_t *recap_segs[LISTENING_STORY_COUNT];
static lv_obj_t *recap_period_label;

static lv_obj_t *story_time_box;
static lv_obj_t *story_time_heading;
static lv_obj_t *story_time_numeral;
static lv_obj_t *story_time_unit;
static lv_obj_t *story_time_days;

static lv_obj_t *story_artist_box;
static lv_obj_t *story_artist_heading;
static lv_obj_t *story_artist_art_frame;
static lv_obj_t *story_artist_art_fallback;
static lv_obj_t *story_artist_art_img;
static lv_obj_t *story_artist_name;
static lv_obj_t *story_artist_minutes;
static lv_obj_t *story_artist_share;
static lv_obj_t *story_artist_runner;

static lv_obj_t *story_repeat_box;
static lv_obj_t *story_repeat_heading;
static lv_obj_t *story_repeat_sub;
static lv_obj_t *story_repeat_list;
static lv_obj_t *repeat_rows[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *repeat_divs[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *repeat_ranks[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *repeat_titles[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *repeat_artists[LIBRARY_STATS_TOP_TRACKS_MAX];
static lv_obj_t *repeat_counts[LIBRARY_STATS_TOP_TRACKS_MAX];

static lv_obj_t *story_rhythm_box;
static lv_obj_t *story_rhythm_heading;
static lv_obj_t *story_rhythm_sub;
static lv_obj_t *story_rhythm_scroll;
static lv_obj_t *rhythm_rows[LIBRARY_STATS_MAX_BUCKETS];
static lv_obj_t *rhythm_labels[LIBRARY_STATS_MAX_BUCKETS];
static lv_obj_t *rhythm_tracks[LIBRARY_STATS_MAX_BUCKETS];
static lv_obj_t *rhythm_bars[LIBRARY_STATS_MAX_BUCKETS];
static lv_obj_t *rhythm_caps[LIBRARY_STATS_MAX_BUCKETS];
static lv_obj_t *rhythm_vals[LIBRARY_STATS_MAX_BUCKETS];
static lv_obj_t *rhythm_divider;
static lv_obj_t *rhythm_busiest_caption;
static lv_obj_t *rhythm_busiest_value;

static lv_obj_t *recap_nav_row;
static lv_obj_t *recap_back_btn;
static lv_obj_t *recap_back_label;
static lv_obj_t *recap_next_btn;
static lv_obj_t *recap_next_label;

// Swipe tracking confined to recap_surface
static lv_point_t swipe_start;
static bool swipe_tracking;
static bool swipe_consumed;

// ---------------------------------------------------------------------------
// Formatting helpers
// ---------------------------------------------------------------------------

static void format_int_commas(int64_t value, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	char raw[32];
	bool neg = value < 0;
	uint64_t u = neg ? (uint64_t)(-value) : (uint64_t)value;
	snprintf(raw, sizeof(raw), "%llu", (unsigned long long)u);
	size_t len = strlen(raw);
	size_t pos = 0;
	if (neg && pos + 1 < size) {
		out[pos++] = '-';
	}
	for (size_t i = 0; i < len && pos + 1 < size; i++) {
		if (i > 0 && (len - i) % 3 == 0 && pos + 1 < size) {
			out[pos++] = ',';
		}
		if (pos + 1 < size) {
			out[pos++] = raw[i];
		}
	}
	out[pos] = '\0';
}

static void nth_line(const char *lines, int idx_zero_based, const char *fallback, char *out, size_t out_size) {
	if (!out || out_size == 0) {
		return;
	}
	out[0] = '\0';
	const char *p = lines ? lines : "";
	int cur = 0;
	while (*p) {
		const char *nl = strchr(p, '\n');
		size_t len = nl ? (size_t)(nl - p) : strlen(p);
		if (cur == idx_zero_based && len > 0) {
			if (len >= out_size) {
				len = out_size - 1;
			}
			memcpy(out, p, len);
			out[len] = '\0';
			return;
		}
		if (!nl) {
			break;
		}
		p = nl + 1;
		cur++;
	}
	snprintf(out, out_size, "%s", fallback ? fallback : "");
}

static void month_full_name(int month_1_12, char *out, size_t out_size) {
	static const char *const EN[12] = {"January",   "February", "March",    "April",   "May",      "June",
									   "July",      "August",   "September","October", "November", "December"};
	int idx = (month_1_12 >= 1 && month_1_12 <= 12) ? (month_1_12 - 1) : 0;
	nth_line(tr("timeset_month_names"), idx, EN[idx], out, out_size);
}

static void month_short_name(int month_1_12, char *out, size_t out_size) {
	static const char *const EN_SHORT[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
											 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	int idx = (month_1_12 >= 1 && month_1_12 <= 12) ? (month_1_12 - 1) : 0;
	nth_line(tr("recap_months_short"), idx, EN_SHORT[idx], out, out_size);
}

static void format_day_month(int yyyymmdd, char *out, size_t out_size) {
	int m = (yyyymmdd / 100) % 100;
	int d = yyyymmdd % 100;
	char mname[48];
	month_full_name(m, mname, sizeof(mname));
	snprintf(out, out_size, "%d %s", d, mname);
}

static void format_since_date(int yyyymmdd, char *out, size_t out_size) {
	int m = (yyyymmdd / 100) % 100;
	int d = yyyymmdd % 100;
	char mname[48];
	month_full_name(m, mname, sizeof(mname));
	const char *fmt = tr("stats_since_date");
	// Japanese uses "%s %d日以降" (%s before %d); all other locales use "%d ... %s".
	const char *ps = strstr(fmt, "%s");
	const char *pd = strstr(fmt, "%d");
	if (ps && pd && ps < pd) {
		snprintf(out, out_size, fmt, mname, d);
	} else {
		snprintf(out, out_size, fmt, d, mname);
	}
}

static void format_period_title(library_stats_period_kind_t kind, int key, char *out, size_t out_size) {
	if (kind == LIBRARY_STATS_PERIOD_MONTH) {
		int y = key / 100;
		int m = key % 100;
		char mname[48];
		month_full_name(m, mname, sizeof(mname));
		snprintf(out, out_size, "%s %d", mname, y);
	} else {
		snprintf(out, out_size, "%d", key);
	}
}

static int find_key_index(const int *arr, int count, int key) {
	for (int i = 0; i < count; i++) {
		if (arr[i] == key) {
			return i;
		}
	}
	return -1;
}

// ---------------------------------------------------------------------------
// Async query worker
// ---------------------------------------------------------------------------

static void apply_query_payload(void *arg);

static void *query_worker_main(void *arg) {
	(void)arg;
	for (;;) {
		pthread_mutex_lock(&worker_lock);
		while (!worker_has_job) {
			pthread_cond_wait(&worker_cond, &worker_lock);
		}
		uint32_t req_id = active_req_id;
		library_stats_period_kind_t kind = job_kind;
		int key = job_key;
		worker_has_job = false;
		pthread_mutex_unlock(&worker_lock);

		query_payload_t *payload = calloc(1, sizeof(*payload));
		if (!payload) {
			continue;
		}
		payload->req_id = req_id;
		payload->wanted_kind = kind;
		payload->wanted_key = key;

		listeningstats_flush();
		payload->overview_ok = library_stats_query_overview(&payload->overview);
		if (payload->overview_ok && payload->overview.has_dated_data) {
			const int *list = (kind == LIBRARY_STATS_PERIOD_MONTH) ? payload->overview.months : payload->overview.years;
			int count =
				(kind == LIBRARY_STATS_PERIOD_MONTH) ? payload->overview.month_count : payload->overview.year_count;
			if (count > 0) {
				if (key <= 0 || find_key_index(list, count, key) < 0) {
					key = list[count - 1];
				}
				payload->wanted_key = key;
				library_stats_query_period(kind, key, &payload->period);

				// Probe locally cached thumbnails off-thread for Story 2 without decoding JPEGs.
				if (payload->period.has_top_artist) {
					for (int i = 0; i < payload->period.top_artist_candidate_count; i++) {
						const char *cand = payload->period.top_artist_candidates[i];
						cover_image_t probe = {0};
						if (cand[0] && cover_thumb_cached(cand, 88, &probe)) {
							cover_free(&probe);
							snprintf(payload->cached_art_path, sizeof(payload->cached_art_path), "%s", cand);
							break;
						}
					}
				}
			}
		}

		pthread_mutex_lock(&worker_lock);
		bool obsolete = (req_id <= cancelled_req_id) || (req_id != active_req_id && worker_has_job);
		pthread_mutex_unlock(&worker_lock);

		if (obsolete || !gui_post(apply_query_payload, payload)) {
			free(payload);
		}
	}
	return NULL;
}

static void request_refresh(library_stats_period_kind_t kind, int key) {
	device_state_sync_listening_stats();

	pthread_mutex_lock(&worker_lock);
	if (!worker_started) {
		pthread_t tid;
		if (pthread_create(&tid, NULL, query_worker_main, NULL) == 0) {
			pthread_detach(tid);
			worker_started = true;
		}
	}
	uint32_t id = next_req_id++;
	active_req_id = id;
	job_kind = kind;
	job_key = key;
	worker_has_job = true;
	pthread_cond_signal(&worker_cond);
	pthread_mutex_unlock(&worker_lock);
}

static void cancel_pending_queries(void) {
	pthread_mutex_lock(&worker_lock);
	cancelled_req_id = active_req_id;
	pthread_mutex_unlock(&worker_lock);
}

// ---------------------------------------------------------------------------
// Artist cover helper (GUI thread, cached thumbnail only)
// ---------------------------------------------------------------------------

static void release_artist_cover(void) {
	if (story_artist_art_img) {
		lv_image_set_src(story_artist_art_img, NULL);
		lv_obj_set_hidden(story_artist_art_img, true);
	}
	if (story_artist_art_fallback) {
		lv_obj_set_hidden(story_artist_art_fallback, false);
	}
	if (has_artist_cover) {
		cover_free(&artist_cover);
		memset(&artist_cover, 0, sizeof(artist_cover));
		has_artist_cover = false;
	}
}

static void bind_artist_cover(const char *cached_path) {
	release_artist_cover();
	if (!cached_path || !cached_path[0] || !story_artist_art_img) {
		return;
	}
	if (cover_thumb_cached(cached_path, 88, &artist_cover)) {
		has_artist_cover = true;
		lv_image_set_src(story_artist_art_img, &artist_cover.dsc);
		lv_obj_set_hidden(story_artist_art_img, false);
		if (story_artist_art_fallback) {
			lv_obj_set_hidden(story_artist_art_fallback, true);
		}
	}
}

// ---------------------------------------------------------------------------
// Track actions popover (Summary lifetime rows & Recap Story 3 rows)
// ---------------------------------------------------------------------------

static void action_play_cb(void *user) {
	(void)user;
	if (!action_track_path[0]) {
		return;
	}
	device_state_play_file(action_track_path);
	player_refresh_now_playing();
}

static void action_fav_cb(void *user) {
	(void)user;
	if (!action_track_path[0]) {
		return;
	}
	library_fav_toggle(action_track_path, action_track_title, "");
}

static void action_queue_cb(void *user) {
	(void)user;
	if (!action_track_path[0]) {
		return;
	}
	if (playlist_enqueue(action_track_path)) {
		device_state_queue_changed();
		toast_success("added_to_the_queue");
	}
}

static void action_playlist_cb(void *user) {
	(void)user;
	if (action_track_path[0]) {
		playlistpage_add_track(action_track_path);
	}
}

static void action_album_cb(void *user) {
	(void)user;
	if (action_track_album[0]) {
		char shown[256];
		library_album_title(action_track_album, shown, sizeof(shown));
		medialist_open(shown[0] ? shown : action_track_album, LIBRARY_LIST_TRACKS, LIBRARY_FILTER_ALBUM,
					   action_track_album);
	}
}

static void action_details_cb(void *user) {
	(void)user;
	if (action_track_path[0]) {
		trackmenu_details_open(action_track_path);
	}
}

static void open_track_actions(lv_obj_t *anchor, const library_stats_track_row_t *row) {
	if (!anchor || !row || !row->path[0]) {
		return;
	}
	if (!row->available) {
		toast_error("history_track_gone");
		return;
	}

	snprintf(action_track_path, sizeof(action_track_path), "%s", row->path);
	snprintf(action_track_title, sizeof(action_track_title), "%s", row->title);
	action_track_album[0] = '\0';
	if (!library_track_album_value(action_track_path, action_track_album, sizeof(action_track_album))) {
		action_track_album[0] = '\0';
	}

	popover_item_t items[6];
	int n = 0;
	items[n++] = (popover_item_t){"arcade_play", action_play_cb, NULL, false};
	items[n++] = (popover_item_t){
		library_fav_contains(action_track_path) ? "remove_from_favourites" : "medialist_add_to_favourites",
		action_fav_cb, NULL, false};
	items[n++] = (popover_item_t){"add_to_queue", action_queue_cb, NULL, false};
	items[n++] = (popover_item_t){"add_to_playlist", action_playlist_cb, NULL, false};
	if (action_track_album[0]) {
		items[n++] = (popover_item_t){"show_album", action_album_cb, NULL, false};
	}
	items[n++] = (popover_item_t){"details", action_details_cb, NULL, false};
	popover_show(anchor, items, n);
}

// ---------------------------------------------------------------------------
// Painting & populating the single reusable Ribbon Recap screen
// ---------------------------------------------------------------------------

typedef struct {
	lv_color_t bg_solid;
	lv_color_t ink;
	lv_color_t dim;
	lv_color_t lead_accent;
	lv_color_t bar_fill;
	lv_color_t bar_cap;
	lv_color_t bar_track;
	lv_color_t divider;
	lv_color_t seg_on;
	lv_color_t seg_off;
	lv_color_t back_bg;
	lv_color_t back_ink;
	lv_color_t next_bg;
	lv_color_t next_ink;
} recap_palette_t;

static recap_palette_t current_recap_palette(void) {
	if (theme_is_dark()) {
		return (recap_palette_t){
			.bg_solid = lv_color_hex(0x0F1222),
			.ink = lv_color_hex(0xF4F6FF),
			.dim = lv_color_hex(0x9BA4C6),
			.lead_accent = lv_color_hex(0xB9DCFA),
			.bar_fill = lv_color_hex(0x788CEB),
			.bar_cap = lv_color_hex(0xCBE6FF),
			.bar_track = lv_color_hex(0x1B2038),
			.divider = lv_color_hex(0x232944),
			.seg_on = lv_color_hex(0xB9DCFA),
			.seg_off = lv_color_hex(0x2B314D),
			.back_bg = lv_color_hex(0x20253E),
			.back_ink = lv_color_hex(0xF2F4FF),
			.next_bg = lv_color_hex(0xB4D6F5),
			.next_ink = lv_color_hex(0x101426),
		};
	}
	return (recap_palette_t){
		.bg_solid = lv_color_hex(0xF2F2F8),
		.ink = lv_color_hex(0x1A1E34),
		.dim = lv_color_hex(0x5B627E),
		.lead_accent = lv_color_hex(0x4648AC),
		.bar_fill = lv_color_hex(0x5258DC),
		.bar_cap = lv_color_hex(0x8E9AF6),
		.bar_track = lv_color_hex(0xE1E3F0),
		.divider = lv_color_hex(0xD8DBE9),
		.seg_on = lv_color_hex(0x4A4CB6),
		.seg_off = lv_color_hex(0xCFD3E6),
		.back_bg = lv_color_hex(0xE3E5F1),
		.back_ink = lv_color_hex(0x1A1E34),
		.next_bg = lv_color_hex(0x4A4CB6),
		.next_ink = lv_color_hex(0xFFFFFF),
	};
}

static void render_recap_story(void) {
	if (!listeningrecap_screen || cur_story_count <= 0) {
		return;
	}
	if (cur_story_index < 0) {
		cur_story_index = 0;
	}
	if (cur_story_index >= cur_story_count) {
		cur_story_index = cur_story_count - 1;
	}

	listeningstats_story_t story = cur_stories[cur_story_index];
	recap_palette_t pal = current_recap_palette();
	bool dark = theme_is_dark();
	bool large = fonts_large_text();

	// Wallpaper on Story 1 & Story 2 (quiet upper half over Ribbon folds);
	// calm Midnight / Porcelain field on Story 3 & Story 4 for list & chart legibility.
	lv_obj_set_style_bg_color(listeningrecap_screen, pal.bg_solid, 0);
	lv_obj_set_style_bg_opa(listeningrecap_screen, LV_OPA_COVER, 0);
	bool show_wp = (story == LISTENING_STORY_TIME || story == LISTENING_STORY_ARTIST);
	lv_image_set_src(recap_wallpaper, dark ? &ribbon_midnight : &ribbon_porcelain);
	lv_obj_set_hidden(recap_wallpaper, !show_wp);

	// Segmented progress indicator (1..cur_story_count)
	for (int i = 0; i < LISTENING_STORY_COUNT; i++) {
		if (i < cur_story_count) {
			lv_obj_set_hidden(recap_segs[i], false);
			lv_obj_set_style_bg_color(recap_segs[i], i <= cur_story_index ? pal.seg_on : pal.seg_off, 0);
		} else {
			lv_obj_set_hidden(recap_segs[i], true);
		}
	}

	// Period + optional partial-coverage header
	char ptitle[96];
	format_period_title(cur_period.kind, cur_period.period_key, ptitle, sizeof(ptitle));
	if (cur_period.partial_coverage && cur_period.tracking_start_day > 0) {
		char since[96];
		format_since_date(cur_period.tracking_start_day, since, sizeof(since));
		char combined[200];
		snprintf(combined, sizeof(combined), "%s · %s", ptitle, since);
		lv_label_set_text(recap_period_label, combined);
	} else {
		lv_label_set_text(recap_period_label, ptitle);
	}
	lv_obj_set_style_text_color(recap_period_label, pal.dim, 0);

	lv_obj_set_hidden(story_time_box, story != LISTENING_STORY_TIME);
	lv_obj_set_hidden(story_artist_box, story != LISTENING_STORY_ARTIST);
	lv_obj_set_hidden(story_repeat_box, story != LISTENING_STORY_REPEAT);
	lv_obj_set_hidden(story_rhythm_box, story != LISTENING_STORY_RHYTHM);

	if (story == LISTENING_STORY_TIME) {
		lv_label_set_text(story_time_heading, tr("recap_listening_time"));
		lv_obj_set_style_text_color(story_time_heading, pal.ink, 0);

		char mins_buf[32];
		format_int_commas(cur_period.total_minutes, mins_buf, sizeof(mins_buf));
		lv_label_set_text(story_time_numeral, mins_buf);
		lv_obj_set_style_text_color(story_time_numeral, pal.ink, 0);

		lv_label_set_text(story_time_unit, tr("recap_minutes_listened"));
		lv_obj_set_style_text_color(story_time_unit, pal.lead_accent, 0);

		if (cur_period.listening_days == 1) {
			lv_label_set_text(story_time_days, tr("recap_across_one_day"));
		} else {
			char days_buf[96];
			snprintf(days_buf, sizeof(days_buf), tr("recap_across_days"), cur_period.listening_days);
			lv_label_set_text(story_time_days, days_buf);
		}
		lv_obj_set_style_text_color(story_time_days, pal.dim, 0);
	} else if (story == LISTENING_STORY_ARTIST) {
		lv_label_set_text(story_artist_heading, tr("recap_top_artist"));
		lv_obj_set_style_text_color(story_artist_heading, pal.ink, 0);

		const char *aname = cur_period.top_artist.name;
		size_t alen = strlen(aname);
		const lv_font_t *afont = &font_ui_64_bold;
		if (large || alen > 26) {
			afont = &font_ui_32_bold;
		} else if (alen > 14 || page_cfg->screen_height <= 720) {
			afont = &font_ui_36_bold;
		}
		lv_obj_set_style_text_font(story_artist_name, afont, 0);
		lv_label_set_text(story_artist_name, aname);
		lv_obj_set_style_text_color(story_artist_name, pal.ink, 0);
		// A name of three lines pushes the rest down onto the ribbon's folds,
		// where it cannot be read.
		lv_obj_update_layout(story_artist_name);
		if (lv_obj_get_height(story_artist_name) > lv_font_get_line_height(afont) * 5 / 2) {
			lv_obj_set_hidden(recap_wallpaper, true);
		}

		char m_num[32], m_line[96];
		format_int_commas(cur_period.top_artist.minutes, m_num, sizeof(m_num));
		snprintf(m_line, sizeof(m_line), tr("recap_minutes_count"), m_num);
		lv_label_set_text(story_artist_minutes, m_line);
		lv_obj_set_style_text_color(story_artist_minutes, pal.lead_accent, 0);

		char share_line[96];
		snprintf(share_line, sizeof(share_line), tr("recap_share_of_time"), cur_period.top_artist.share_pct);
		lv_label_set_text(story_artist_share, share_line);
		lv_obj_set_style_text_color(story_artist_share, pal.ink, 0);

		if (cur_period.has_runner_up && cur_period.runner_up_artist.name[0]) {
			char r_num[32], r_line[160];
			format_int_commas(cur_period.runner_up_artist.minutes, r_num, sizeof(r_num));
			snprintf(r_line, sizeof(r_line), tr("recap_runner_up"), cur_period.runner_up_artist.name, r_num);
			lv_label_set_text(story_artist_runner, r_line);
			lv_obj_set_style_text_color(story_artist_runner, pal.dim, 0);
			lv_obj_set_hidden(story_artist_runner, false);
		} else {
			lv_obj_set_hidden(story_artist_runner, true);
		}
		lv_obj_scroll_to_y(story_artist_box, 0, LV_ANIM_OFF);
	} else if (story == LISTENING_STORY_REPEAT) {
		lv_label_set_text(story_repeat_heading, tr("recap_on_repeat"));
		lv_obj_set_style_text_color(story_repeat_heading, pal.ink, 0);
		lv_label_set_text(story_repeat_sub, tr("recap_most_played_tracks"));
		lv_obj_set_style_text_color(story_repeat_sub, pal.dim, 0);

		for (int i = 0; i < LIBRARY_STATS_TOP_TRACKS_MAX; i++) {
			bool vis = i < cur_period.top_track_count;
			lv_obj_set_hidden(repeat_divs[i], !vis);
			lv_obj_set_hidden(repeat_rows[i], !vis);
			if (!vis) {
				continue;
			}
			const library_stats_track_row_t *r = &cur_period.top_tracks[i];
			lv_obj_set_style_bg_color(repeat_divs[i], pal.divider, 0);

			lv_label_set_text_fmt(repeat_ranks[i], "%d", i + 1);
			lv_obj_set_style_text_color(repeat_ranks[i], pal.bar_fill, 0);

			lv_label_set_text(repeat_titles[i], r->title);
			lv_obj_set_style_text_color(repeat_titles[i], pal.ink, 0);

			if (r->artist[0]) {
				lv_label_set_text(repeat_artists[i], r->artist);
				lv_obj_set_style_text_color(repeat_artists[i], pal.dim, 0);
				lv_obj_set_hidden(repeat_artists[i], false);
			} else {
				lv_obj_set_hidden(repeat_artists[i], true);
			}

			char cbuf[32];
			format_int_commas(r->plays, cbuf, sizeof(cbuf));
			lv_label_set_text(repeat_counts[i], cbuf);
			lv_obj_set_style_text_color(repeat_counts[i], pal.ink, 0);
		}
		lv_obj_scroll_to_y(story_repeat_list, 0, LV_ANIM_OFF);
	} else if (story == LISTENING_STORY_RHYTHM) {
		lv_label_set_text(story_rhythm_heading, tr("recap_your_rhythm"));
		lv_obj_set_style_text_color(story_rhythm_heading, pal.ink, 0);
		lv_label_set_text(
			story_rhythm_sub,
			tr(cur_period.kind == LIBRARY_STATS_PERIOD_MONTH ? "recap_minutes_by_day_range" : "recap_minutes_by_month"));
		lv_obj_set_style_text_color(story_rhythm_sub, pal.dim, 0);

		int track_max_w = page_cfg->screen_width - 40 - 118 - 62 - 20;
		if (track_max_w < 120) {
			track_max_w = 120;
		}
		int max_min = cur_period.max_bucket_minutes > 0 ? cur_period.max_bucket_minutes : 1;

		for (int i = 0; i < LIBRARY_STATS_MAX_BUCKETS; i++) {
			bool vis = i < cur_period.bucket_count;
			lv_obj_set_hidden(rhythm_rows[i], !vis);
			if (!vis) {
				continue;
			}
			const library_stats_bucket_t *b = &cur_period.buckets[i];
			char raw_lbl[48];
			if (cur_period.kind == LIBRARY_STATS_PERIOD_MONTH) {
				if (b->start_num == b->end_num) {
					snprintf(raw_lbl, sizeof(raw_lbl), "%d", b->start_num);
				} else {
					snprintf(raw_lbl, sizeof(raw_lbl), "%d\xE2\x80\x93%d", b->start_num, b->end_num);
				}
			} else {
				month_short_name(b->start_num, raw_lbl, sizeof(raw_lbl));
			}

			char full_lbl[80];
			if (b->partial) {
				snprintf(full_lbl, sizeof(full_lbl), tr("recap_partial_span"), raw_lbl);
			} else {
				snprintf(full_lbl, sizeof(full_lbl), "%s", raw_lbl);
			}
			lv_label_set_text(rhythm_labels[i], full_lbl);
			lv_obj_set_style_text_color(rhythm_labels[i], pal.dim, 0);

			lv_obj_set_width(rhythm_tracks[i], track_max_w);
			lv_obj_set_style_bg_color(rhythm_tracks[i], pal.bar_track, 0);

			int fill_w = 0;
			if (b->minutes > 0) {
				fill_w = (int)((int64_t)b->minutes * track_max_w / max_min);
				if (fill_w < 8) {
					fill_w = 8;
				}
				if (fill_w > track_max_w) {
					fill_w = track_max_w;
				}
			}
			if (fill_w > 0) {
				lv_obj_set_width(rhythm_bars[i], fill_w);
				lv_obj_set_style_bg_color(rhythm_bars[i], pal.bar_fill, 0);
				lv_obj_set_hidden(rhythm_bars[i], false);

				lv_obj_set_style_bg_color(rhythm_caps[i], pal.bar_cap, 0);
				lv_obj_align(rhythm_caps[i], LV_ALIGN_RIGHT_MID, 0, 0);
				lv_obj_set_hidden(rhythm_caps[i], fill_w < 10);
			} else {
				lv_obj_set_hidden(rhythm_bars[i], true);
				lv_obj_set_hidden(rhythm_caps[i], true);
			}

			char vbuf[24];
			format_int_commas(b->minutes, vbuf, sizeof(vbuf));
			lv_label_set_text(rhythm_vals[i], vbuf);
			lv_obj_set_style_text_color(rhythm_vals[i], pal.ink, 0);
		}

		lv_obj_set_style_bg_color(rhythm_divider, pal.divider, 0);
		lv_label_set_text(rhythm_busiest_caption, tr("recap_busiest_day"));
		lv_obj_set_style_text_color(rhythm_busiest_caption, pal.dim, 0);

		if (cur_period.busiest_day > 0) {
			char dstr[64];
			format_day_month(cur_period.busiest_day, dstr, sizeof(dstr));
			if (cur_period.busiest_day_tied) {
				char jstr[112];
				snprintf(jstr, sizeof(jstr), tr("recap_joint_high"), dstr);
				lv_label_set_text(rhythm_busiest_value, jstr);
			} else {
				lv_label_set_text(rhythm_busiest_value, dstr);
			}
		} else {
			lv_label_set_text(rhythm_busiest_value, "\xE2\x80\x94");
		}
		lv_obj_set_style_text_color(rhythm_busiest_value, pal.ink, 0);
		lv_obj_scroll_to_y(story_rhythm_scroll, 0, LV_ANIM_OFF);
	}

	// Bottom navigation buttons
	lv_obj_set_style_bg_color(recap_back_btn, pal.back_bg, 0);
	lv_obj_set_style_text_color(recap_back_label, pal.back_ink, 0);
	lv_label_set_text(recap_back_label, tr("recap_back"));

	bool is_last = (cur_story_index + 1 >= cur_story_count);
	lv_obj_set_style_bg_color(recap_next_btn, pal.next_bg, 0);
	lv_obj_set_style_text_color(recap_next_label, pal.next_ink, 0);
	lv_label_set_text(recap_next_label, tr(is_last ? "recap_done" : "recap_next"));
}

// ---------------------------------------------------------------------------
// Painting & populating the Summary screen
// ---------------------------------------------------------------------------

static lv_color_t readable_card_accent(void) {
	lv_color_t acc = theme()->accent;
	if (!theme_is_dark() && lv_color_luminance(acc) > 150) {
		return lv_color_darken(acc, 95);
	}
	return acc;
}

static void paint_summary_accents(void) {
	if (!listeningstats_screen) {
		return;
	}
	bool month_mode = (selected_kind == LIBRARY_STATS_PERIOD_MONTH);
	if (mode_month_pill && mode_year_pill) {
		settingsrow_pill_active(mode_month_pill, month_mode);
		settingsrow_pill_active(mode_year_pill, !month_mode);
	}
	if (paused_badge) {
		lv_obj_set_style_bg_color(paused_badge, theme()->surface_pressed, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(paused_badge, 0), theme()->text_primary, 0);
	}
	if (lifetime_see_all_btn) {
		lv_obj_set_style_bg_color(lifetime_see_all_btn, theme()->surface_pressed, 0);
		lv_obj_set_style_text_color(lifetime_see_all_label, theme()->text_primary, 0);
	}
	lv_color_t rank_col = readable_card_accent();
	for (int i = 0; i < LIBRARY_STATS_TOP_TRACKS_MAX; i++) {
		if (lifetime_rank_labels[i]) {
			lv_obj_set_style_text_color(lifetime_rank_labels[i], rank_col, 0);
		}
	}
	if (recap_visible) {
		render_recap_story();
	}
}

static void render_summary(void) {
	if (!listeningstats_screen) {
		return;
	}

	bool paused = listeningstats_is_paused();
	if (pause_switch) {
		if (paused) {
			lv_obj_add_state(pause_switch, LV_STATE_CHECKED);
		} else {
			lv_obj_remove_state(pause_switch, LV_STATE_CHECKED);
		}
	}

	bool has_dated = cur_overview.has_dated_data && cur_period.valid;
	bool has_lifetime = cur_overview.lifetime_top_count > 0;

	lv_obj_set_hidden(empty_card, has_dated || has_lifetime);
	if (!has_dated && !has_lifetime) {
		lv_label_set_text(empty_label, tr("stats_empty"));
		bool show_undated_hint = (cur_overview.undated_seconds > 0 && !clock_is_set());
		lv_label_set_text(undated_label, tr("stats_undated_note"));
		lv_obj_set_hidden(undated_label, !show_undated_hint);
	}

	// Dated summary card: hidden until dated data exists.
	lv_obj_set_hidden(dated_card, !has_dated);
	if (has_dated) {
		lv_label_set_text(scope_label, tr("stats_scope"));
		lv_label_set_text(lv_obj_get_child(paused_badge, 0), tr("stats_paused_badge"));
		lv_obj_set_hidden(paused_badge, !paused);

		const int *list =
			(selected_kind == LIBRARY_STATS_PERIOD_MONTH) ? cur_overview.months : cur_overview.years;
		int list_count =
			(selected_kind == LIBRARY_STATS_PERIOD_MONTH) ? cur_overview.month_count : cur_overview.year_count;
		int idx = find_key_index(list, list_count, selected_key);

		if (idx <= 0) {
			lv_obj_add_state(prev_period_btn, LV_STATE_DISABLED);
		} else {
			lv_obj_remove_state(prev_period_btn, LV_STATE_DISABLED);
		}
		if (idx < 0 || idx + 1 >= list_count) {
			lv_obj_add_state(next_period_btn, LV_STATE_DISABLED);
		} else {
			lv_obj_remove_state(next_period_btn, LV_STATE_DISABLED);
		}

		char ptitle[96];
		format_period_title(cur_period.kind, cur_period.period_key, ptitle, sizeof(ptitle));
		lv_label_set_text(period_title_label, ptitle);

		if (cur_period.partial_coverage && cur_period.tracking_start_day > 0) {
			char since[96];
			format_since_date(cur_period.tracking_start_day, since, sizeof(since));
			lv_label_set_text(since_label, since);
			lv_obj_set_hidden(since_label, false);
		} else {
			lv_obj_set_hidden(since_label, true);
		}

		char m_num[32], m_line[128];
		format_int_commas(cur_period.total_minutes, m_num, sizeof(m_num));
		snprintf(m_line, sizeof(m_line), "%s %s", m_num, tr("recap_minutes_listened"));
		lv_label_set_text(summary_minutes_label, m_line);

		char days_part[96];
		if (cur_period.listening_days == 1) {
			snprintf(days_part, sizeof(days_part), "%s", tr("recap_across_one_day"));
		} else {
			snprintf(days_part, sizeof(days_part), tr("recap_across_days"), cur_period.listening_days);
		}
		if (cur_period.has_top_artist && cur_period.top_artist.name[0]) {
			char sub_buf[368];
			snprintf(sub_buf, sizeof(sub_buf), "%s · %s", days_part, cur_period.top_artist.name);
			lv_label_set_text(summary_sub_label, sub_buf);
		} else {
			lv_label_set_text(summary_sub_label, days_part);
		}

		lv_label_set_text(view_recap_label, tr("stats_view_recap"));
		lv_obj_set_hidden(view_recap_btn, cur_story_count <= 0);
	}

	// Lifetime Most Played section
	lv_obj_set_hidden(lifetime_section, !has_lifetime);
	if (has_lifetime) {
		lv_label_set_text(lifetime_heading_label, tr("stats_lifetime_most_played"));
		lv_label_set_text(lifetime_see_all_label, tr("stats_see_all"));
		lv_obj_set_hidden(lifetime_see_all_btn, cur_overview.lifetime_total_tracks <= 0);

		for (int i = 0; i < LIBRARY_STATS_TOP_TRACKS_MAX; i++) {
			bool vis = i < cur_overview.lifetime_top_count;
			lv_obj_set_hidden(lifetime_rows[i], !vis);
			if (!vis) {
				continue;
			}
			const library_stats_track_row_t *r = &cur_overview.lifetime_top[i];
			lv_label_set_text_fmt(lifetime_rank_labels[i], "%d", i + 1);
			lv_label_set_text(lifetime_title_labels[i], r->title);
			if (r->artist[0]) {
				lv_label_set_text(lifetime_artist_labels[i], r->artist);
				lv_obj_set_hidden(lifetime_artist_labels[i], false);
			} else {
				lv_obj_set_hidden(lifetime_artist_labels[i], true);
			}

			char p_str[64];
			if (r->plays == 1) {
				snprintf(p_str, sizeof(p_str), "%s", tr("stats_plays_one"));
			} else {
				char nbuf[32];
				format_int_commas(r->plays, nbuf, sizeof(nbuf));
				snprintf(p_str, sizeof(p_str), tr("stats_plays_many"), nbuf);
			}
			lv_label_set_text(lifetime_count_labels[i], p_str);
		}
	}

	paint_summary_accents();
}

static void apply_query_payload(void *arg) {
	query_payload_t *payload = arg;
	if (!payload) {
		return;
	}

	pthread_mutex_lock(&worker_lock);
	bool stale = (payload->req_id <= cancelled_req_id) || (payload->req_id != active_req_id);
	pthread_mutex_unlock(&worker_lock);

	if (stale || (!summary_visible && !recap_visible)) {
		free(payload);
		return;
	}

	if (payload->overview_ok) {
		cur_overview = payload->overview;
		cur_period = payload->period;
		if (cur_overview.has_dated_data && cur_period.valid) {
			selected_kind = payload->wanted_kind;
			selected_key = payload->wanted_key;
			cur_story_count = listeningstats_eligible_stories(&cur_period, cur_stories);
			bind_artist_cover(payload->cached_art_path);
		} else {
			memset(&cur_period, 0, sizeof(cur_period));
			cur_story_count = 0;
			release_artist_cover();
		}
		render_summary();
		if (recap_visible) {
			if (cur_story_count <= 0) {
				back_btn_cb(NULL);
			} else {
				render_recap_story();
			}
		}
	}

	free(payload);
}

// ---------------------------------------------------------------------------
// UI callbacks
// ---------------------------------------------------------------------------

static void mode_pill_cb(lv_event_t *e) {
	library_stats_period_kind_t want = (library_stats_period_kind_t)(intptr_t)lv_event_get_user_data(e);
	if (want == selected_kind) {
		return;
	}
	selected_kind = want;
	selected_key = 0;
	paint_summary_accents();
	request_refresh(selected_kind, 0);
}

static void step_period_cb(lv_event_t *e) {
	int dir = (int)(intptr_t)lv_event_get_user_data(e);
	const int *list = (selected_kind == LIBRARY_STATS_PERIOD_MONTH) ? cur_overview.months : cur_overview.years;
	int count = (selected_kind == LIBRARY_STATS_PERIOD_MONTH) ? cur_overview.month_count : cur_overview.year_count;
	int idx = find_key_index(list, count, selected_key);
	if (idx < 0) {
		return;
	}
	int next = idx + dir;
	if (next < 0 || next >= count) {
		return;
	}
	selected_key = list[next];
	request_refresh(selected_kind, selected_key);
}

static void open_recap_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active() || cur_story_count <= 0) {
		return;
	}
	cur_story_index = 0;
	render_recap_story();
	switch_screen(listeningrecap_screen);
}

static void see_all_most_played_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	medialist_open(tr("music_most_played"), LIBRARY_LIST_MOST_PLAYED, LIBRARY_FILTER_NONE, NULL);
}

static void lifetime_row_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	int idx = (int)(intptr_t)lv_event_get_user_data(e);
	if (idx >= 0 && idx < cur_overview.lifetime_top_count) {
		open_track_actions(lv_event_get_current_target(e), &cur_overview.lifetime_top[idx]);
	}
}

static void repeat_row_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || swipe_consumed) {
		return;
	}
	int idx = (int)(intptr_t)lv_event_get_user_data(e);
	if (idx >= 0 && idx < cur_period.top_track_count) {
		open_track_actions(lv_event_get_current_target(e), &cur_period.top_tracks[idx]);
	}
}

static void pause_toggle_cb(lv_event_t *e) {
	(void)e;
	bool paused = lv_obj_has_state(pause_switch, LV_STATE_CHECKED);
	listeningstats_set_paused(paused);
	render_summary();
}

static void clear_recap_confirmed(void *user) {
	(void)user;
	cancel_pending_queries();
	if (listeningstats_clear_recap()) {
		selected_key = 0;
		memset(&cur_period, 0, sizeof(cur_period));
		cur_story_count = 0;
		release_artist_cover();
		toast_success("stats_cleared_toast");
	}
	request_refresh(selected_kind, 0);
}

static void clear_recap_ask_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	confirm_show("stats_clear_confirm_title", tr("stats_clear_confirm_note"), "stats_clear_confirm_btn",
				 clear_recap_confirmed, NULL);
}

static void recap_back_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	if (cur_story_index > 0) {
		cur_story_index--;
		render_recap_story();
	} else {
		back_btn_cb(NULL);
	}
}

static void recap_next_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	if (cur_story_index + 1 < cur_story_count) {
		cur_story_index++;
		render_recap_story();
	} else {
		back_btn_cb(NULL);
	}
}

static void recap_surface_gesture_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_point_t pt;
	lv_indev_get_point(indev, &pt);

	if (code == LV_EVENT_PRESSED) {
		swipe_start = pt;
		swipe_tracking = (pt.x >= 28 && pt.y < page_cfg->screen_height - 84);
		swipe_consumed = false;
		return;
	}
	if (!swipe_tracking) {
		return;
	}
	if (code == LV_EVENT_PRESSING) {
		int dx = pt.x - swipe_start.x;
		int dy = pt.y - swipe_start.y;
		int adx = dx < 0 ? -dx : dx;
		int ady = dy < 0 ? -dy : dy;
		if (!swipe_consumed && adx >= 44 && adx * 10 > ady * 13) {
			swipe_consumed = true;
			swipe_tracking = false;
			if (dx < 0 && cur_story_index + 1 < cur_story_count) {
				cur_story_index++;
				render_recap_story();
			} else if (dx > 0 && cur_story_index > 0) {
				cur_story_index--;
				render_recap_story();
			}
		}
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		swipe_tracking = false;
	}
}

static void summary_loaded_cb(lv_event_t *e) {
	(void)e;
	summary_visible = true;
	render_summary();
	request_refresh(selected_kind, selected_key);
}

static void summary_unloaded_cb(lv_event_t *e) {
	(void)e;
	summary_visible = false;
	if (!recap_visible) {
		cancel_pending_queries();
	}
}

static void recap_edge_capture_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	if (!recap_back_edge || !page_cfg) {
		return;
	}
	if (code == LV_EVENT_PRESSED) {
		lv_obj_set_width(recap_back_edge, page_cfg->screen_width);
	} else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		lv_obj_set_width(recap_back_edge, 28);
	}
}

static void recap_loaded_cb(lv_event_t *e) {
	(void)e;
	recap_visible = true;
	if (recap_back_edge) {
		lv_obj_set_width(recap_back_edge, 28);
	}
	render_recap_story();
}

static void recap_unloaded_cb(lv_event_t *e) {
	(void)e;
	recap_visible = false;
	if (recap_back_edge) {
		lv_obj_set_width(recap_back_edge, 28);
	}
	if (!summary_visible) {
		cancel_pending_queries();
		release_artist_cover();
	}
}

static void on_fonts_changed(void) {
	if (summary_visible) {
		render_summary();
	}
	if (recap_visible) {
		render_recap_story();
	}
}

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

static lv_obj_t *make_clean_box(lv_obj_t *parent) {
	lv_obj_t *box = lv_obj_create(parent);
	lv_obj_remove_style_all(box);
	lv_obj_set_scrollable(box, false);
	lv_obj_set_event_bubble(box, true);
	return box;
}

static void build_summary_screen(gui_config_t *cfg) {
	listeningstats_screen = lv_obj_create(NULL);
	summary_container = settingsrow_page(listeningstats_screen, cfg, "music_listening_stats");
	settingsrow_title_corner_slots(settingsrow_page_title(listeningstats_screen), cfg, 0);

	// 1. Empty state card
	empty_card = lv_obj_create(summary_container);
	lv_obj_set_width(empty_card, lv_pct(100));
	lv_obj_set_height(empty_card, LV_SIZE_CONTENT);
	lv_obj_add_style(empty_card, &theme_style_card, 0);
	lv_obj_set_style_radius(empty_card, THEME_RADIUS_CARD, 0);
	lv_obj_set_style_border_width(empty_card, 0, 0);
	lv_obj_set_style_shadow_width(empty_card, 0, 0);
	lv_obj_set_style_pad_all(empty_card, 20, 0);
	lv_obj_set_style_pad_row(empty_card, 10, 0);
	lv_obj_set_flex_flow(empty_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(empty_card, false);
	lv_obj_set_event_bubble(empty_card, true);

	empty_label = lv_label_create(empty_card);
	lv_obj_set_width(empty_label, lv_pct(100));
	lv_label_set_long_mode(empty_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(empty_label, &theme_style_text, 0);
	lv_obj_set_style_text_font(empty_label, &font_ui_22, 0);
	lv_label_set_text(empty_label, tr("stats_empty"));

	undated_label = lv_label_create(empty_card);
	lv_obj_set_width(undated_label, lv_pct(100));
	lv_label_set_long_mode(undated_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(undated_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(undated_label, &font_ui_18, 0);
	lv_obj_set_hidden(undated_label, true);

	// 2. Dated Recap summary card
	dated_card = lv_obj_create(summary_container);
	lv_obj_set_width(dated_card, lv_pct(100));
	lv_obj_set_height(dated_card, LV_SIZE_CONTENT);
	lv_obj_add_style(dated_card, &theme_style_card, 0);
	lv_obj_set_style_radius(dated_card, THEME_RADIUS_CARD, 0);
	lv_obj_set_style_border_width(dated_card, 0, 0);
	lv_obj_set_style_shadow_width(dated_card, 0, 0);
	lv_obj_set_style_pad_all(dated_card, 16, 0);
	lv_obj_set_style_pad_row(dated_card, 12, 0);
	lv_obj_set_flex_flow(dated_card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scrollable(dated_card, false);
	lv_obj_set_event_bubble(dated_card, true);
	lv_obj_set_hidden(dated_card, true);

	// Scope + paused badge row
	lv_obj_t *top_meta_row = make_clean_box(dated_card);
	lv_obj_set_size(top_meta_row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(top_meta_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(top_meta_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	scope_label = lv_label_create(top_meta_row);
	lv_obj_add_style(scope_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(scope_label, &font_ui_18, 0);
	lv_label_set_text(scope_label, tr("stats_scope"));

	paused_badge = make_clean_box(top_meta_row);
	lv_obj_set_size(paused_badge, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(paused_badge, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(paused_badge, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_pad_hor(paused_badge, 10, 0);
	lv_obj_set_style_pad_ver(paused_badge, 4, 0);
	lv_obj_t *pbadge_lbl = lv_label_create(paused_badge);
	lv_obj_set_style_text_font(pbadge_lbl, &font_ui_14, 0);
	lv_label_set_text(pbadge_lbl, tr("stats_paused_badge"));
	lv_obj_set_hidden(paused_badge, true);

	// Month / Year toggle pills
	lv_obj_t *pills_row = make_clean_box(dated_card);
	lv_obj_set_size(pills_row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(pills_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(pills_row, 8, 0);
	mode_month_pill = settingsrow_pill(pills_row, "stats_period_month", LIBRARY_STATS_PERIOD_MONTH, mode_pill_cb);
	mode_year_pill = settingsrow_pill(pills_row, "stats_period_year", LIBRARY_STATS_PERIOD_YEAR, mode_pill_cb);

	// < Period > stepper row
	lv_obj_t *stepper_row = make_clean_box(dated_card);
	lv_obj_set_size(stepper_row, lv_pct(100), 46);
	lv_obj_set_flex_flow(stepper_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(stepper_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	prev_period_btn = lv_btn_create(stepper_row);
	lv_obj_set_size(prev_period_btn, 44, 44);
	lv_obj_set_style_bg_opa(prev_period_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(prev_period_btn, 0, 0);
	lv_obj_set_style_shadow_width(prev_period_btn, 0, 0);
	lv_obj_set_style_opa(prev_period_btn, LV_OPA_30, LV_STATE_DISABLED);
	lv_obj_add_event_cb(prev_period_btn, step_period_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
	lv_obj_t *prev_ic = lv_image_create(prev_period_btn);
	lv_image_set_src(prev_ic, &icon_chevron_left);
	lv_obj_add_style(prev_ic, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(prev_ic, LV_OPA_COVER, 0);
	lv_obj_center(prev_ic);

	period_title_label = lv_label_create(stepper_row);
	lv_obj_set_flex_grow(period_title_label, 1);
	lv_obj_set_style_text_align(period_title_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(period_title_label, LV_LABEL_LONG_DOT);
	lv_obj_add_style(period_title_label, &theme_style_text, 0);
	lv_obj_set_style_text_font(period_title_label, &font_ui_24_bold, 0);

	next_period_btn = lv_btn_create(stepper_row);
	lv_obj_set_size(next_period_btn, 44, 44);
	lv_obj_set_style_bg_opa(next_period_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(next_period_btn, 0, 0);
	lv_obj_set_style_shadow_width(next_period_btn, 0, 0);
	lv_obj_set_style_opa(next_period_btn, LV_OPA_30, LV_STATE_DISABLED);
	lv_obj_add_event_cb(next_period_btn, step_period_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
	lv_obj_t *next_ic = lv_image_create(next_period_btn);
	lv_image_set_src(next_ic, &icon_chevron_right);
	lv_obj_add_style(next_ic, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(next_ic, LV_OPA_COVER, 0);
	lv_obj_center(next_ic);

	since_label = lv_label_create(dated_card);
	lv_obj_set_width(since_label, lv_pct(100));
	lv_label_set_long_mode(since_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(since_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(since_label, &font_ui_18, 0);
	lv_obj_set_hidden(since_label, true);

	summary_minutes_label = lv_label_create(dated_card);
	lv_obj_set_width(summary_minutes_label, lv_pct(100));
	lv_label_set_long_mode(summary_minutes_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(summary_minutes_label, &theme_style_text, 0);
	lv_obj_set_style_text_font(summary_minutes_label, &font_ui_28_bold, 0);

	summary_sub_label = lv_label_create(dated_card);
	lv_obj_set_width(summary_sub_label, lv_pct(100));
	lv_label_set_long_mode(summary_sub_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(summary_sub_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(summary_sub_label, &font_ui_20, 0);

	view_recap_btn = lv_btn_create(dated_card);
	lv_obj_set_size(view_recap_btn, lv_pct(100), 48);
	lv_obj_add_style(view_recap_btn, &theme_style_accent_bg, 0);
	lv_obj_set_style_radius(view_recap_btn, THEME_RADIUS_CONTROL, 0);
	lv_obj_set_style_border_width(view_recap_btn, 0, 0);
	lv_obj_set_style_shadow_width(view_recap_btn, 0, 0);
	lv_obj_set_style_opa(view_recap_btn, LV_OPA_80, LV_STATE_PRESSED);
	lv_obj_add_event_cb(view_recap_btn, open_recap_cb, LV_EVENT_CLICKED, NULL);

	view_recap_label = lv_label_create(view_recap_btn);
	lv_obj_add_style(view_recap_label, &theme_style_accent_ink, 0);
	lv_obj_set_style_text_font(view_recap_label, &font_ui_22_bold, 0);
	lv_label_set_text(view_recap_label, tr("stats_view_recap"));
	lv_obj_center(view_recap_label);

	// 3. Lifetime Most Played section
	lifetime_section = make_clean_box(summary_container);
	lv_obj_set_size(lifetime_section, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(lifetime_section, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(lifetime_section, 8, 0);
	lv_obj_set_hidden(lifetime_section, true);

	lv_obj_t *lf_head_row = make_clean_box(lifetime_section);
	lv_obj_set_size(lf_head_row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(lf_head_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(lf_head_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	lifetime_heading_label = lv_label_create(lf_head_row);
	lv_obj_set_flex_grow(lifetime_heading_label, 1);
	lv_label_set_long_mode(lifetime_heading_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(lifetime_heading_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(lifetime_heading_label, &font_ui_20_bold, 0);
	lv_label_set_text(lifetime_heading_label, tr("stats_lifetime_most_played"));

	lifetime_see_all_btn = lv_btn_create(lf_head_row);
	lv_obj_set_size(lifetime_see_all_btn, LV_SIZE_CONTENT, 36);
	lv_obj_set_style_bg_opa(lifetime_see_all_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(lifetime_see_all_btn, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(lifetime_see_all_btn, 0, 0);
	lv_obj_set_style_shadow_width(lifetime_see_all_btn, 0, 0);
	lv_obj_set_style_pad_hor(lifetime_see_all_btn, 14, 0);
	lv_obj_add_event_cb(lifetime_see_all_btn, see_all_most_played_cb, LV_EVENT_CLICKED, NULL);

	lifetime_see_all_label = lv_label_create(lifetime_see_all_btn);
	lv_obj_set_style_text_font(lifetime_see_all_label, &font_ui_18, 0);
	lv_label_set_text(lifetime_see_all_label, tr("stats_see_all"));
	lv_obj_center(lifetime_see_all_label);

	for (int i = 0; i < LIBRARY_STATS_TOP_TRACKS_MAX; i++) {
		lv_obj_t *row = lv_btn_create(lifetime_section);
		lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
		lv_obj_add_style(row, &theme_style_card, 0);
		lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
		lv_obj_set_style_radius(row, THEME_RADIUS_CONTROL, 0);
		lv_obj_set_style_border_width(row, 0, 0);
		lv_obj_set_style_shadow_width(row, 0, 0);
		lv_obj_set_style_pad_hor(row, 14, 0);
		lv_obj_set_style_pad_ver(row, 12, 0);
		lv_obj_set_style_pad_column(row, 12, 0);
		lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_event_bubble(row, true);
		lv_obj_add_event_cb(row, lifetime_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		lifetime_rank_labels[i] = lv_label_create(row);
		lv_obj_set_width(lifetime_rank_labels[i], 22);
		lv_obj_set_style_text_font(lifetime_rank_labels[i], &font_ui_20_bold, 0);

		lv_obj_t *mid = make_clean_box(row);
		lv_obj_set_flex_grow(mid, 1);
		lv_obj_set_height(mid, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_row(mid, 2, 0);
		lv_obj_set_clickable(mid, false);

		lifetime_title_labels[i] = lv_label_create(mid);
		lv_obj_set_width(lifetime_title_labels[i], lv_pct(100));
		lv_label_set_long_mode(lifetime_title_labels[i], LV_LABEL_LONG_WRAP);
		lv_obj_add_style(lifetime_title_labels[i], &theme_style_text, 0);
		lv_obj_set_style_text_font(lifetime_title_labels[i], &font_ui_22, 0);
		lv_obj_set_clickable(lifetime_title_labels[i], false);

		lifetime_artist_labels[i] = lv_label_create(mid);
		lv_obj_set_width(lifetime_artist_labels[i], lv_pct(100));
		lv_label_set_long_mode(lifetime_artist_labels[i], LV_LABEL_LONG_DOT);
		lv_obj_add_style(lifetime_artist_labels[i], &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(lifetime_artist_labels[i], &font_ui_18, 0);
		lv_obj_set_clickable(lifetime_artist_labels[i], false);

		lifetime_count_labels[i] = lv_label_create(row);
		lv_obj_add_style(lifetime_count_labels[i], &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(lifetime_count_labels[i], &font_ui_18, 0);
		lv_obj_set_clickable(lifetime_count_labels[i], false);

		lifetime_rows[i] = row;
	}

	// 4. Listener privacy & data controls
	settingsrow_toggle(summary_container, "stats_pause_collection", &pause_switch, pause_toggle_cb);
	clear_recap_row = settingsrow_action(summary_container, "stats_clear_recap", clear_recap_ask_cb, NULL);

	lv_obj_add_event_cb(listeningstats_screen, summary_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(listeningstats_screen, summary_unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	switcher_attach_back_gesture(listeningstats_screen);
}

static void build_recap_screen(gui_config_t *cfg) {
	listeningrecap_screen = lv_obj_create(NULL);
	lv_obj_set_scrollable(listeningrecap_screen, false);
	back_btn_hide_on_screen(listeningrecap_screen, true);

	// Static half-res RGB565 Ribbon wallpaper stretched cleanly to panel
	recap_wallpaper = lv_image_create(listeningrecap_screen);
	lv_image_set_src(recap_wallpaper, &ribbon_midnight);
	lv_obj_set_pos(recap_wallpaper, 0, 0);
	lv_obj_set_size(recap_wallpaper, cfg->screen_width, theme_wallpaper_height(cfg->screen_height));
	lv_image_set_inner_align(recap_wallpaper, LV_IMAGE_ALIGN_STRETCH);
	lv_obj_set_clickable(recap_wallpaper, false);

	// Story swipe surface starts at x = 28 so left-edge x < 28 stays owned by
	// system swipe-back, and does NOT bubble to Now Playing sheet drag.
	recap_surface = lv_obj_create(listeningrecap_screen);
	lv_obj_remove_style_all(recap_surface);
	lv_obj_set_pos(recap_surface, 28, cfg->top_bar_height);
	lv_obj_set_size(recap_surface, cfg->screen_width - 28, cfg->screen_height - cfg->top_bar_height);
	lv_obj_set_scrollable(recap_surface, false);
	lv_obj_set_clickable(recap_surface, true);
	lv_obj_set_event_bubble(recap_surface, false);
	lv_obj_add_event_cb(recap_surface, recap_surface_gesture_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(recap_surface, recap_surface_gesture_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(recap_surface, recap_surface_gesture_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(recap_surface, recap_surface_gesture_cb, LV_EVENT_PRESS_LOST, NULL);

	int pad = 20;
	int content_w = cfg->screen_width - 2 * pad;
	int seg_y = cfg->top_bar_height + 6;

	// Segmented progress bar
	recap_seg_row = make_clean_box(listeningrecap_screen);
	lv_obj_set_pos(recap_seg_row, pad, seg_y);
	lv_obj_set_size(recap_seg_row, content_w, 4);
	lv_obj_set_flex_flow(recap_seg_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(recap_seg_row, 6, 0);
	lv_obj_set_clickable(recap_seg_row, false);
	for (int i = 0; i < LISTENING_STORY_COUNT; i++) {
		recap_segs[i] = make_clean_box(recap_seg_row);
		lv_obj_set_height(recap_segs[i], 4);
		lv_obj_set_flex_grow(recap_segs[i], 1);
		lv_obj_set_style_bg_opa(recap_segs[i], LV_OPA_COVER, 0);
		lv_obj_set_style_radius(recap_segs[i], 2, 0);
		lv_obj_set_clickable(recap_segs[i], false);
	}

	// Period + tracked range header
	recap_period_label = lv_label_create(listeningrecap_screen);
	lv_obj_set_pos(recap_period_label, pad, seg_y + 18);
	lv_obj_set_width(recap_period_label, content_w);
	lv_label_set_long_mode(recap_period_label, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(recap_period_label, &font_ui_18, 0);
	lv_obj_set_clickable(recap_period_label, false);

	int body_top = seg_y + 62;
	int body_h = cfg->screen_height - body_top - 84;

	// --- Story 1: Your listening time ---
	story_time_box = make_clean_box(listeningrecap_screen);
	lv_obj_set_pos(story_time_box, pad, body_top + 10);
	lv_obj_set_size(story_time_box, content_w, body_h - 10);
	lv_obj_set_flex_flow(story_time_box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(story_time_box, 8, 0);
	lv_obj_set_clickable(story_time_box, false);

	story_time_heading = lv_label_create(story_time_box);
	lv_obj_set_width(story_time_heading, content_w);
	lv_label_set_long_mode(story_time_heading, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_time_heading, &font_ui_28_bold, 0);
	lv_obj_set_clickable(story_time_heading, false);

	story_time_numeral = lv_label_create(story_time_box);
	lv_obj_set_width(story_time_numeral, content_w);
	lv_label_set_long_mode(story_time_numeral, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_time_numeral, &font_ui_72, 0);
	lv_obj_set_style_pad_top(story_time_numeral, 4, 0);
	lv_obj_set_clickable(story_time_numeral, false);

	story_time_unit = lv_label_create(story_time_box);
	lv_obj_set_width(story_time_unit, content_w);
	lv_label_set_long_mode(story_time_unit, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_time_unit, &font_ui_28, 0);
	lv_obj_set_clickable(story_time_unit, false);

	story_time_days = lv_label_create(story_time_box);
	lv_obj_set_width(story_time_days, content_w);
	lv_label_set_long_mode(story_time_days, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_time_days, &font_ui_20, 0);
	lv_obj_set_style_pad_top(story_time_days, 12, 0);
	lv_obj_set_clickable(story_time_days, false);

	// --- Story 2: Your top artist ---
	story_artist_box = lv_obj_create(listeningrecap_screen);
	lv_obj_remove_style_all(story_artist_box);
	lv_obj_set_pos(story_artist_box, pad, body_top + 6);
	lv_obj_set_size(story_artist_box, content_w, body_h - 6);
	lv_obj_set_flex_flow(story_artist_box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(story_artist_box, 8, 0);
	lv_obj_set_scroll_dir(story_artist_box, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(story_artist_box, LV_SCROLLBAR_MODE_AUTO);
	lv_obj_set_event_bubble(story_artist_box, false);
	lv_obj_add_event_cb(story_artist_box, recap_surface_gesture_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(story_artist_box, recap_surface_gesture_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(story_artist_box, recap_surface_gesture_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(story_artist_box, recap_surface_gesture_cb, LV_EVENT_PRESS_LOST, NULL);

	story_artist_heading = lv_label_create(story_artist_box);
	lv_obj_set_width(story_artist_heading, content_w);
	lv_label_set_long_mode(story_artist_heading, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_artist_heading, &font_ui_28_bold, 0);

	story_artist_art_frame = make_clean_box(story_artist_box);
	lv_obj_set_size(story_artist_art_frame, 88, 88);
	lv_obj_set_style_radius(story_artist_art_frame, 14, 0);
	lv_obj_set_style_clip_corner(story_artist_art_frame, true, 0);
	lv_obj_set_clickable(story_artist_art_frame, false);

	story_artist_art_fallback = lv_image_create(story_artist_art_frame);
	lv_obj_set_size(story_artist_art_fallback, 88, 88);
	theme_bind_artwork(story_artist_art_fallback, &icon_atelier_record);
	lv_image_set_inner_align(story_artist_art_fallback, LV_IMAGE_ALIGN_CONTAIN);
	lv_obj_set_clickable(story_artist_art_fallback, false);

	story_artist_art_img = lv_image_create(story_artist_art_frame);
	lv_obj_set_size(story_artist_art_img, 88, 88);
	lv_image_set_inner_align(story_artist_art_img, LV_IMAGE_ALIGN_STRETCH);
	lv_obj_set_clickable(story_artist_art_img, false);
	lv_obj_set_hidden(story_artist_art_img, true);

	story_artist_name = lv_label_create(story_artist_box);
	lv_obj_set_width(story_artist_name, content_w);
	lv_label_set_long_mode(story_artist_name, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_artist_name, &font_ui_64_bold, 0);

	story_artist_minutes = lv_label_create(story_artist_box);
	lv_obj_set_width(story_artist_minutes, content_w);
	lv_label_set_long_mode(story_artist_minutes, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_artist_minutes, &font_ui_28_bold, 0);
	lv_obj_set_style_pad_top(story_artist_minutes, 6, 0);

	story_artist_share = lv_label_create(story_artist_box);
	lv_obj_set_width(story_artist_share, content_w);
	lv_label_set_long_mode(story_artist_share, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_artist_share, &font_ui_20, 0);

	story_artist_runner = lv_label_create(story_artist_box);
	lv_obj_set_width(story_artist_runner, content_w);
	lv_label_set_long_mode(story_artist_runner, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_artist_runner, &font_ui_18, 0);
	lv_obj_set_style_pad_top(story_artist_runner, 6, 0);

	// --- Story 3: On repeat ---
	story_repeat_box = make_clean_box(listeningrecap_screen);
	lv_obj_set_pos(story_repeat_box, pad, body_top);
	lv_obj_set_size(story_repeat_box, content_w, body_h);
	lv_obj_set_flex_flow(story_repeat_box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(story_repeat_box, 6, 0);
	lv_obj_set_clickable(story_repeat_box, false);

	story_repeat_heading = lv_label_create(story_repeat_box);
	lv_obj_set_width(story_repeat_heading, content_w);
	lv_label_set_long_mode(story_repeat_heading, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_repeat_heading, &font_ui_36_bold, 0);
	lv_obj_set_clickable(story_repeat_heading, false);

	story_repeat_sub = lv_label_create(story_repeat_box);
	lv_obj_set_width(story_repeat_sub, content_w);
	lv_label_set_long_mode(story_repeat_sub, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_repeat_sub, &font_ui_20, 0);
	lv_obj_set_style_pad_bottom(story_repeat_sub, 8, 0);
	lv_obj_set_clickable(story_repeat_sub, false);

	story_repeat_list = lv_obj_create(story_repeat_box);
	lv_obj_remove_style_all(story_repeat_list);
	lv_obj_set_width(story_repeat_list, content_w);
	lv_obj_set_flex_grow(story_repeat_list, 1);
	lv_obj_set_flex_flow(story_repeat_list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_scroll_dir(story_repeat_list, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(story_repeat_list, LV_SCROLLBAR_MODE_AUTO);
	lv_obj_set_event_bubble(story_repeat_list, false);
	lv_obj_add_event_cb(story_repeat_list, recap_surface_gesture_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(story_repeat_list, recap_surface_gesture_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(story_repeat_list, recap_surface_gesture_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(story_repeat_list, recap_surface_gesture_cb, LV_EVENT_PRESS_LOST, NULL);

	for (int i = 0; i < LIBRARY_STATS_TOP_TRACKS_MAX; i++) {
		repeat_divs[i] = make_clean_box(story_repeat_list);
		lv_obj_set_size(repeat_divs[i], content_w, 1);
		lv_obj_set_style_bg_opa(repeat_divs[i], LV_OPA_COVER, 0);
		lv_obj_set_clickable(repeat_divs[i], false);

		lv_obj_t *row = lv_btn_create(story_repeat_list);
		lv_obj_remove_style_all(row);
		lv_obj_set_size(row, content_w, LV_SIZE_CONTENT);
		lv_obj_set_style_pad_ver(row, 12, 0);
		lv_obj_set_style_pad_column(row, 12, 0);
		lv_obj_set_style_opa(row, LV_OPA_70, LV_STATE_PRESSED);
		lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_event_bubble(row, true);
		lv_obj_add_event_cb(row, repeat_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		repeat_ranks[i] = lv_label_create(row);
		lv_obj_set_width(repeat_ranks[i], 22);
		lv_obj_set_style_text_font(repeat_ranks[i], &font_ui_20, 0);
		lv_obj_set_clickable(repeat_ranks[i], false);

		lv_obj_t *mid = make_clean_box(row);
		lv_obj_set_flex_grow(mid, 1);
		lv_obj_set_height(mid, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_style_pad_row(mid, 2, 0);
		lv_obj_set_clickable(mid, false);

		repeat_titles[i] = lv_label_create(mid);
		lv_obj_set_width(repeat_titles[i], lv_pct(100));
		lv_label_set_long_mode(repeat_titles[i], LV_LABEL_LONG_WRAP);
		lv_obj_set_style_text_font(repeat_titles[i], &font_ui_22_bold, 0);
		lv_obj_set_clickable(repeat_titles[i], false);

		repeat_artists[i] = lv_label_create(mid);
		lv_obj_set_width(repeat_artists[i], lv_pct(100));
		lv_label_set_long_mode(repeat_artists[i], LV_LABEL_LONG_WRAP);
		lv_obj_set_style_text_font(repeat_artists[i], &font_ui_18, 0);
		lv_obj_set_clickable(repeat_artists[i], false);

		repeat_counts[i] = lv_label_create(row);
		lv_obj_set_style_text_font(repeat_counts[i], &font_ui_24_bold, 0);
		lv_obj_set_clickable(repeat_counts[i], false);

		repeat_rows[i] = row;
	}

	// --- Story 4: Your rhythm ---
	story_rhythm_box = make_clean_box(listeningrecap_screen);
	lv_obj_set_pos(story_rhythm_box, pad, body_top);
	lv_obj_set_size(story_rhythm_box, content_w, body_h);
	lv_obj_set_flex_flow(story_rhythm_box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(story_rhythm_box, 6, 0);
	lv_obj_set_clickable(story_rhythm_box, false);

	story_rhythm_heading = lv_label_create(story_rhythm_box);
	lv_obj_set_width(story_rhythm_heading, content_w);
	lv_label_set_long_mode(story_rhythm_heading, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_rhythm_heading, &font_ui_36_bold, 0);
	lv_obj_set_clickable(story_rhythm_heading, false);

	story_rhythm_sub = lv_label_create(story_rhythm_box);
	lv_obj_set_width(story_rhythm_sub, content_w);
	lv_label_set_long_mode(story_rhythm_sub, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(story_rhythm_sub, &font_ui_20, 0);
	lv_obj_set_style_pad_bottom(story_rhythm_sub, 8, 0);
	lv_obj_set_clickable(story_rhythm_sub, false);

	story_rhythm_scroll = lv_obj_create(story_rhythm_box);
	lv_obj_remove_style_all(story_rhythm_scroll);
	lv_obj_set_width(story_rhythm_scroll, content_w);
	lv_obj_set_flex_grow(story_rhythm_scroll, 1);
	lv_obj_set_flex_flow(story_rhythm_scroll, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(story_rhythm_scroll, 14, 0);
	lv_obj_set_scroll_dir(story_rhythm_scroll, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(story_rhythm_scroll, LV_SCROLLBAR_MODE_AUTO);
	lv_obj_set_event_bubble(story_rhythm_scroll, false);
	lv_obj_add_event_cb(story_rhythm_scroll, recap_surface_gesture_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(story_rhythm_scroll, recap_surface_gesture_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(story_rhythm_scroll, recap_surface_gesture_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(story_rhythm_scroll, recap_surface_gesture_cb, LV_EVENT_PRESS_LOST, NULL);

	for (int i = 0; i < LIBRARY_STATS_MAX_BUCKETS; i++) {
		lv_obj_t *rrow = make_clean_box(story_rhythm_scroll);
		lv_obj_set_size(rrow, content_w, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(rrow, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(rrow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_style_pad_column(rrow, 10, 0);

		rhythm_labels[i] = lv_label_create(rrow);
		lv_obj_set_width(rhythm_labels[i], 118);
		lv_label_set_long_mode(rhythm_labels[i], LV_LABEL_LONG_DOT);
		lv_obj_set_style_text_font(rhythm_labels[i], &font_ui_16, 0);
		lv_obj_set_clickable(rhythm_labels[i], false);

		rhythm_tracks[i] = make_clean_box(rrow);
		lv_obj_set_size(rhythm_tracks[i], 220, 14);
		lv_obj_set_style_bg_opa(rhythm_tracks[i], LV_OPA_COVER, 0);
		lv_obj_set_style_radius(rhythm_tracks[i], 4, 0);
		lv_obj_set_clickable(rhythm_tracks[i], false);

		rhythm_bars[i] = make_clean_box(rhythm_tracks[i]);
		lv_obj_set_pos(rhythm_bars[i], 0, 0);
		lv_obj_set_height(rhythm_bars[i], 14);
		lv_obj_set_style_bg_opa(rhythm_bars[i], LV_OPA_COVER, 0);
		lv_obj_set_style_radius(rhythm_bars[i], 4, 0);
		lv_obj_set_style_clip_corner(rhythm_bars[i], true, 0);
		lv_obj_set_clickable(rhythm_bars[i], false);

		rhythm_caps[i] = make_clean_box(rhythm_bars[i]);
		lv_obj_set_size(rhythm_caps[i], 4, 14);
		lv_obj_set_style_bg_opa(rhythm_caps[i], LV_OPA_COVER, 0);
		lv_obj_set_clickable(rhythm_caps[i], false);

		rhythm_vals[i] = lv_label_create(rrow);
		lv_obj_set_width(rhythm_vals[i], 62);
		lv_obj_set_style_text_align(rhythm_vals[i], LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_style_text_font(rhythm_vals[i], &font_ui_18, 0);
		lv_obj_set_clickable(rhythm_vals[i], false);

		rhythm_rows[i] = rrow;
	}

	rhythm_divider = make_clean_box(story_rhythm_scroll);
	lv_obj_set_size(rhythm_divider, content_w, 1);
	lv_obj_set_style_bg_opa(rhythm_divider, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_top(rhythm_divider, 6, 0);
	lv_obj_set_clickable(rhythm_divider, false);

	lv_obj_t *busiest_box = make_clean_box(story_rhythm_scroll);
	lv_obj_set_size(busiest_box, content_w, LV_SIZE_CONTENT);
	lv_obj_set_flex_flow(busiest_box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(busiest_box, 4, 0);
	lv_obj_set_clickable(busiest_box, false);

	rhythm_busiest_caption = lv_label_create(busiest_box);
	lv_obj_set_width(rhythm_busiest_caption, content_w);
	lv_label_set_long_mode(rhythm_busiest_caption, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(rhythm_busiest_caption, &font_ui_18, 0);
	lv_obj_set_clickable(rhythm_busiest_caption, false);

	rhythm_busiest_value = lv_label_create(busiest_box);
	lv_obj_set_width(rhythm_busiest_value, content_w);
	lv_label_set_long_mode(rhythm_busiest_value, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_font(rhythm_busiest_value, &font_ui_28_bold, 0);
	lv_obj_set_clickable(rhythm_busiest_value, false);

	// Left-edge system back-gesture strip (x < 28): sits above story boxes so a
	// left-edge pull smoothly drags the recap screen back without losing pointer
	// capture to recap_surface, while keeping x >= 28 exclusively for story swipes.
	recap_back_edge = lv_obj_create(listeningrecap_screen);
	lv_obj_remove_style_all(recap_back_edge);
	lv_obj_set_pos(recap_back_edge, 0, cfg->top_bar_height);
	lv_obj_set_size(recap_back_edge, 28, cfg->screen_height - cfg->top_bar_height - 84);
	lv_obj_set_scrollable(recap_back_edge, false);
	lv_obj_set_event_bubble(recap_back_edge, false);
	lv_obj_add_event_cb(recap_back_edge, recap_edge_capture_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(recap_back_edge, recap_edge_capture_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(recap_back_edge, recap_edge_capture_cb, LV_EVENT_PRESS_LOST, NULL);
	switcher_attach_back_gesture(recap_back_edge);

	// --- Bottom Back & Next/Done controls ---
	recap_nav_row = make_clean_box(listeningrecap_screen);
	lv_obj_set_size(recap_nav_row, content_w, 48);
	lv_obj_align(recap_nav_row, LV_ALIGN_BOTTOM_MID, 0, -18);
	lv_obj_set_flex_flow(recap_nav_row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(recap_nav_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_clickable(recap_nav_row, false);

	recap_back_btn = lv_btn_create(recap_nav_row);
	lv_obj_set_size(recap_back_btn, 108, 48);
	lv_obj_set_style_bg_opa(recap_back_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(recap_back_btn, THEME_RADIUS_CONTROL, 0);
	lv_obj_set_style_border_width(recap_back_btn, 0, 0);
	lv_obj_set_style_shadow_width(recap_back_btn, 0, 0);
	lv_obj_set_style_opa(recap_back_btn, LV_OPA_80, LV_STATE_PRESSED);
	lv_obj_set_event_bubble(recap_back_btn, false);
	lv_obj_add_event_cb(recap_back_btn, recap_back_cb, LV_EVENT_CLICKED, NULL);

	recap_back_label = lv_label_create(recap_back_btn);
	lv_obj_set_style_text_font(recap_back_label, &font_ui_20_bold, 0);
	lv_obj_center(recap_back_label);

	recap_next_btn = lv_btn_create(recap_nav_row);
	lv_obj_set_size(recap_next_btn, 108, 48);
	lv_obj_set_style_bg_opa(recap_next_btn, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(recap_next_btn, THEME_RADIUS_CONTROL, 0);
	lv_obj_set_style_border_width(recap_next_btn, 0, 0);
	lv_obj_set_style_shadow_width(recap_next_btn, 0, 0);
	lv_obj_set_style_opa(recap_next_btn, LV_OPA_80, LV_STATE_PRESSED);
	lv_obj_set_event_bubble(recap_next_btn, false);
	lv_obj_add_event_cb(recap_next_btn, recap_next_cb, LV_EVENT_CLICKED, NULL);

	recap_next_label = lv_label_create(recap_next_btn);
	lv_obj_set_style_text_font(recap_next_label, &font_ui_20_bold, 0);
	lv_obj_center(recap_next_label);

	lv_obj_add_event_cb(listeningrecap_screen, recap_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(listeningrecap_screen, recap_unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	switcher_attach_back_gesture(listeningrecap_screen);
}

void listeningstats_page_init(gui_config_t *cfg) {
	page_cfg = cfg;
	listeningstats_init();
	build_summary_screen(cfg);
	build_recap_screen(cfg);
	theme_register_refresh(paint_summary_accents);
	fonts_register_change(on_fonts_changed);
}

void listeningstats_page_open(void) {
	if (!listeningstats_screen) {
		return;
	}
	switch_screen(listeningstats_screen);
}
