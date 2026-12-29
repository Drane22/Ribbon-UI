#ifndef BROWSER_H
#define BROWSER_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

#include <stdbool.h>

extern lv_obj_t *browser_screen;

void browser_init(gui_config_t *cfg);

// Re-reads what is playing and moves the accent mark onto its row. Called
// from the player at every track change.
void browser_notify_now_playing(void);

// Re-reads the directory currently shown. The player may well have started
// before the OS finished mounting the card -- in which case the first listing
// saw whatever happened to be sitting in the empty mount point -- so the
// browser refreshes itself every time the page is opened.
void browser_refresh(void);

// Goes up one directory. Returns false when already at the SD card root, which
// is the caller's cue to leave the browser entirely (see back_btn_cb): the
// floating chevron is the only way back, there is no ".." row in the list.
bool browser_go_up(void);
bool browser_can_go_up(void); // true when the chevron/swipe walks up a folder instead of leaving

// Turns the music under `folder` into playlists, in the background with a card
// that says so: one, named after the folder, with everything in it; or, with
// `per_subfolder`, one for each folder inside it, plus one named after `folder`
// for tracks lying loose in it. A playlist already called that is replaced.
void browser_playlist_from_folder(const char *folder, bool per_subfolder);

// Opens a directory directly. Only the soak test uses this; the player itself
// navigates through the rows and the back button.
void browser_open_dir_public(const char *path);

#endif /* BROWSER_H */
