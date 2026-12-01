#ifndef SOUNDPROFILE_H
#define SOUNDPROFILE_H
#include <stdbool.h>
#include "src/system/audio/alsa-controls.h"

void soundprofile_init(void);
bool soundprofile_enabled(void);
void soundprofile_set_enabled(bool on);
void soundprofile_switch_output(volume_output_t leaving, volume_output_t entering);
// Makes `out` the output whose sound is live: the live settings are kept as
// the output they belonged to, and `out`'s are applied. Called once at boot,
// when the routing is known, as well as on every switch.
void soundprofile_sync_output(volume_output_t out);
void soundprofile_persist_current(void);
#endif
