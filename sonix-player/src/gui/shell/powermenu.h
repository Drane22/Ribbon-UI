#ifndef POWERMENU_H
#define POWERMENU_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

// The power menu: Power off and Restart over the dimmed page, opened by holding
// the power key. Tapping beside the card closes it.
//
// Either choice plays the goodbye before the power goes: the start-up mark
// (bootmark.h) comes up whole and its dots go out from the end back to the
// beginning, leaving the boot logo's own picture on the panel.

void powermenu_init(gui_config_t *cfg);

void powermenu_show(void);
void powermenu_close(void); // no animation; does nothing when it is not open
bool powermenu_visible(void);

// The goodbye, then power_shutdown() or power_restart(). Asking again while it
// plays does nothing.
void powermenu_goodbye(bool restart);

#endif // POWERMENU_H
