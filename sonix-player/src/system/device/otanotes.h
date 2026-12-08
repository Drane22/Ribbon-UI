#ifndef OTANOTES_H
#define OTANOTES_H

#include <stddef.h>

// Release notes are written for the GitHub page: HTML image tables, Markdown
// tables, blockquotes, long paragraphs. On a 480 px card that reads as markup
// soup, so the update card shows a digest instead.
//
// The digest is Markdown again -- "- " lines, **bold** kept -- made of the
// bullets under the notes' "What's new" heading (any heading naming new,
// changes, fixes or highlights; all bullets when there is no such heading).
// Each bullet keeps its bold lead-in and its first sentence, at most
// OTA_DIGEST_ITEMS of them. With no bullets at all, the first paragraph
// stands in. HTML tags and comments, table rows and "> " marks never reach
// it.
//
// Returns the number of items written; `out` is always terminated.
#define OTA_DIGEST_ITEMS 6
#define OTA_DIGEST_ITEM_MAX 100 // bytes of text per item, before the ellipsis

int ota_notes_digest(const char *md, char *out, size_t size);

#endif /* OTANOTES_H */
