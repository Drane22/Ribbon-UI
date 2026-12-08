#ifndef FWUPDATE_H
#define FWUPDATE_H

// The "Update firmware" card: from the internet (ota.h) or from the card
// (firmware.h), over a dimmed page.
//
//   choice      Via internet / From SD / Cancel
//   internet    checking -> the newest release, its notes and an Update
//               button, or why there is none -> the download with a progress
//               bar -> recovery, exactly as from the card
//   from SD     the file on the card, or a notice that there is none
//
// The screen stays on while the card is open.

#include <stdbool.h>

#include "lvgl/lvgl.h"

// True when the battery is >= 30% or charging (or unreadable on host).
bool fwupdate_battery_ok(void);

void fwupdate_show(void);

// Puts a dot in the accent colour on a row leading to the update (Settings'
// System row, the System page's Update row), shown while a newer release is
// known. `beside_chevron` keeps it clear of the row's chevron.
void fwupdate_add_badge(lv_obj_t *row, bool beside_chevron);

// Looks for a release without showing anything, at most once a day and only
// on Wi-Fi; the badges show what it found.
void fwupdate_check_in_background(void);

#endif /* FWUPDATE_H */
