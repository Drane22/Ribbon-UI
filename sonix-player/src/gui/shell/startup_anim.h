#ifndef STARTUP_ANIM_H
#define STARTUP_ANIM_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

bool startup_anim_enabled(void);
void startup_anim_set_enabled(bool enabled);

// Shows the start-up mark over Home and dissolves it. `splash_reached` is
// where the boot splash left the animation (bootsplash_finish()), 0 when it
// did not run.
void startup_anim_start(const gui_config_t *cfg, float splash_reached);

#endif // STARTUP_ANIM_H
