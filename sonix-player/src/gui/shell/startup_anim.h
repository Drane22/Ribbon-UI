#ifndef STARTUP_ANIM_H
#define STARTUP_ANIM_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

bool startup_anim_enabled(void);
void startup_anim_set_enabled(bool enabled);

void startup_anim_start(const gui_config_t *cfg);

#endif // STARTUP_ANIM_H
