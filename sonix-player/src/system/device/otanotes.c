#include "otanotes.h"

#include <ctype.h>
#include <stdbool.h>
#include <string.h>

typedef enum { LINE_BLANK, LINE_SKIP, LINE_HEADING, LINE_BULLET, LINE_TEXT } line_kind_t;

typedef struct {
	char *out;
	size_t size;
	size_t used;
	int items;
} sink_t;

// One source line with the markup that never belongs on the card taken out:
// leading "> " marks, HTML tags, runs of spaces. Markdown's own inline marks
// stay for the renderer. The kind says what the line was.
static line_kind_t clean_line(const char *p, const char *end, char *buf, size_t size, int *indent) {
	int spaces = 0;
	while (p < end && (*p == ' ' || *p == '\t')) {
		spaces += *p == '\t' ? 2 : 1;
		p++;
	}
	*indent = spaces;
	while (p < end && *p == '>') { // blockquote, any depth
		p++;
		while (p < end && *p == ' ') p++;
	}
	while (end > p && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) end--;
	if (p == end) {
		return LINE_BLANK;
	}
	if (*p == '|') {
		return LINE_SKIP; // a table row or its rule
	}

	line_kind_t kind = LINE_TEXT;
	if (*p == '#') {
		while (p < end && *p == '#') p++;
		kind = LINE_HEADING;
	} else if (end - p >= 2 && (*p == '-' || *p == '*' || *p == '+') && p[1] == ' ') {
		p += 2;
		kind = LINE_BULLET;
	}

	size_t o = 0;
	bool space = true; // drops leading spaces and collapses runs
	while (p < end && o + 1 < size) {
		if (*p == '<' && end - p >= 2 && (isalpha((unsigned char)p[1]) || p[1] == '/' || p[1] == '!')) {
			const char *close = memchr(p, '>', (size_t)(end - p));
			if (close) {
				p = close + 1;
				continue;
			}
		}
		char c = *p == '\t' ? ' ' : *p;
		p++;
		if (c == ' ') {
			if (space) continue;
			space = true;
		} else {
			space = false;
		}
		buf[o++] = c;
	}
	while (o > 0 && buf[o - 1] == ' ') o--;
	buf[o] = '\0';
	if (o == 0) {
		return LINE_SKIP; // nothing but tags: the image table
	}
	return kind;
}

static bool heading_matches(const char *text) {
	static const char *const WORDS[] = {"new", "change", "fix", "highlight", "improve"};
	char low[128];
	size_t n = 0;
	for (; text[n] && n + 1 < sizeof(low); n++) low[n] = (char)tolower((unsigned char)text[n]);
	low[n] = '\0';
	for (size_t i = 0; i < sizeof(WORDS) / sizeof(WORDS[0]); i++) {
		if (strstr(low, WORDS[i])) return true;
	}
	return false;
}

// Where the first sentence after `p` ends: a '.', '!' or '?' followed by the
// end or by a space and something that is not lower case ("e.g. this").
static const char *sentence_end(const char *p) {
	for (; *p; p++) {
		if (*p != '.' && *p != '!' && *p != '?') continue;
		const char *n = p + 1;
		while (*n == '*') n++; // a sentence that ends inside bold
		if (*n == '\0') return n;
		if (*n == ' ' && !islower((unsigned char)n[1])) return n;
	}
	return p;
}

static void put(sink_t *s, const char *text, size_t len) {
	if (s->used >= s->size) return;
	size_t room = s->size - 1 - s->used;
	if (len > room) len = room;
	memcpy(s->out + s->used, text, len);
	s->used += len;
	s->out[s->used] = '\0';
}

// The bold lead-in and the first sentence after it, at most
// OTA_DIGEST_ITEM_MAX bytes, cut at a space with an ellipsis when longer.
static void add_item(sink_t *s, const char *text, bool bullet) {
	char item[OTA_DIGEST_ITEM_MAX + 8];
	const char *body = text;
	if (strncmp(text, "**", 2) == 0) {
		const char *close = strstr(text + 2, "**");
		if (close) body = close + 2;
	}
	while (*body == ' ') body++;
	const char *stop = sentence_end(body);
	size_t len = (size_t)(stop - text);
	bool cut = false;
	if (len > OTA_DIGEST_ITEM_MAX) {
		len = OTA_DIGEST_ITEM_MAX;
		while (len > 0 && text[len] != ' ') len--;
		if (len == 0) len = OTA_DIGEST_ITEM_MAX;
		while (len > 0 && (text[len - 1] == ' ' || text[len - 1] == ',')) len--;
		cut = true;
	}
	// Never in the middle of a UTF-8 sequence.
	while (len > 0 && len < strlen(text) && ((unsigned char)text[len] & 0xC0) == 0x80) len--;
	memcpy(item, text, len);
	item[len] = '\0';

	// A bold run the cut left open is closed, so the rest is not swallowed.
	int marks = 0;
	for (const char *m = item; (m = strstr(m, "**")) != NULL; m += 2) marks++;

	if (s->items > 0) put(s, "\n", 1);
	if (bullet) put(s, "- ", 2);
	put(s, item, strlen(item));
	if (marks % 2) put(s, "**", 2);
	if (cut) put(s, "\xE2\x80\xA6", 3); // U+2026
	s->items++;
}

typedef enum { PICK_SECTION, PICK_ALL_BULLETS, PICK_PARAGRAPH } pick_t;

// One pass over the notes. Returns whether a matching heading was seen, so
// the first pass can choose how the second one picks.
static bool walk(const char *md, pick_t pick, sink_t *sink) {
	char buf[1024];
	bool in_section = false;
	bool seen_section = false;
	const char *p = md;
	while (*p && (!sink || sink->items < OTA_DIGEST_ITEMS)) {
		if (strncmp(p, "<!--", 4) == 0) {
			const char *close = strstr(p, "-->");
			p = close ? close + 3 : p + strlen(p);
			continue;
		}
		const char *eol = strchr(p, '\n');
		const char *end = eol ? eol : p + strlen(p);
		int indent = 0;
		line_kind_t kind = clean_line(p, end, buf, sizeof(buf), &indent);
		p = eol ? eol + 1 : end;

		if (kind == LINE_HEADING) {
			in_section = heading_matches(buf);
			seen_section |= in_section;
			continue;
		}
		if (!sink) continue;
		if (kind == LINE_BULLET && indent < 2 && pick != PICK_PARAGRAPH &&
			(pick == PICK_ALL_BULLETS || in_section)) {
			add_item(sink, buf, true);
		} else if (kind == LINE_TEXT && pick == PICK_PARAGRAPH) {
			add_item(sink, buf, false);
			break; // one paragraph is the whole digest
		}
	}
	return seen_section;
}

static bool has_bullets(const char *md) {
	for (const char *p = md; *p;) {
		while (*p == ' ' || *p == '\t' || *p == '>') p++;
		if ((*p == '-' || *p == '*' || *p == '+') && p[1] == ' ') return true;
		const char *eol = strchr(p, '\n');
		if (!eol) break;
		p = eol + 1;
	}
	return false;
}

int ota_notes_digest(const char *md, char *out, size_t size) {
	if (!out || size == 0) return 0;
	out[0] = '\0';
	if (!md) return 0;
	sink_t sink = {out, size, 0, 0};
	pick_t pick = walk(md, PICK_SECTION, NULL) ? PICK_SECTION
				  : has_bullets(md)			? PICK_ALL_BULLETS
											: PICK_PARAGRAPH;
	walk(md, pick, &sink);
	if (sink.items == 0 && pick == PICK_SECTION) {
		walk(md, PICK_ALL_BULLETS, &sink); // the heading was there, its list was not
	}
	return sink.items;
}
