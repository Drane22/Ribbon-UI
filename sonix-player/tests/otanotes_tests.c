// Host tests for the update card's release-notes digest (otanotes.c).

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "src/system/device/otanotes.h"

static char out[4096];

static void expect(const char *md, int items, const char *want) {
	int got = ota_notes_digest(md, out, sizeof(out));
	if (got != items || strcmp(out, want) != 0) {
		fprintf(stderr, "digest mismatch\n-- got %d:\n%s\n-- want %d:\n%s\n", got, out, items, want);
		assert(0);
	}
}

// Shaped like the GitHub releases: a blockquote, an HTML image table, the
// list, a Markdown table and an install paragraph.
static void test_release_page(void) {
	expect("> **Coming from v1.4.0?** Install from the SD card.\n"
		   "\n"
		   "<table>\n<tr>\n"
		   "<td align=\"center\"><img src=\"x.png\" width=\"200\"><br><sub><b>Level meter</b></sub></td>\n"
		   "</tr>\n</table>\n"
		   "\n"
		   "## What's new\n"
		   "\n"
		   "- **Level meter.** Turn it on in Settings. Tap it to switch styles.\n"
		   "  - nested detail that stays out\n"
		   "- **Wi-Fi.** **Add network** joins a hidden network.\n"
		   "\n"
		   "## Downloads\n"
		   "\n"
		   "| Download | Device |\n| --- | --- |\n| `r1.upt` | HiBy R1 |\n"
		   "- not new\n",
		   2,
		   "- **Level meter.** Turn it on in Settings.\n"
		   "- **Wi-Fi.** **Add network** joins a hidden network.");
}

static void test_no_heading_takes_every_bullet(void) {
	expect("Intro line.\n* one. Two\n+ three\n", 2, "- one.\n- three");
}

static void test_no_bullets_takes_first_paragraph(void) {
	expect("<!-- hidden\nacross lines -->\n<p align=\"center\"></p>\nFixes a crash at boot. More words.\n", 1,
		   "Fixes a crash at boot.");
}

static void test_caps_items_and_length(void) {
	char md[2048] = "## Changes\n";
	for (int i = 0; i < 9; i++) strcat(md, "- item\n");
	assert(ota_notes_digest(md, out, sizeof(out)) == OTA_DIGEST_ITEMS);

	// One long sentence: cut at a space, an ellipsis, and the bold closed.
	char long_md[512] = "## New\n- **Lead** ";
	for (int i = 0; i < 40; i++) strcat(long_md, "word ");
	assert(ota_notes_digest(long_md, out, sizeof(out)) == 1);
	assert(strlen(out) <= 2 + OTA_DIGEST_ITEM_MAX + 3);
	assert(strcmp(out + strlen(out) - 3, "\xE2\x80\xA6") == 0);
}

static void test_abbreviation_is_not_a_sentence_end(void) {
	expect("## Fixes\n- Formats, e.g. exFAT, now mount. Rest.\n", 1, "- Formats, e.g. exFAT, now mount.");
}

static void test_tabs_and_empty(void) {
	expect("## What's new\n-\tTabbed\tbullet\n", 0, ""); // "-\t" is not a list item
	expect("## What's new\n- \tTabbed\tbullet\n", 1, "- Tabbed bullet");
	expect("", 0, "");
	assert(ota_notes_digest(NULL, out, sizeof(out)) == 0 && out[0] == '\0');
}

static void test_small_buffer_stays_terminated(void) {
	char tiny[8];
	ota_notes_digest("## New\n- a long enough item\n", tiny, sizeof(tiny));
	assert(strlen(tiny) < sizeof(tiny));
}

int main(void) {
	test_release_page();
	test_no_heading_takes_every_bullet();
	test_no_bullets_takes_first_paragraph();
	test_caps_items_and_length();
	test_abbreviation_is_not_a_sentence_end();
	test_tabs_and_empty();
	test_small_buffer_stays_terminated();
	puts("otanotes tests passed");
	return 0;
}
