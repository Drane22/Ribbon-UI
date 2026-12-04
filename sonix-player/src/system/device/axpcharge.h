#ifndef AXPCHARGE_H
#define AXPCHARGE_H

#include <stdbool.h>
#include <stdint.h>

// Charging on a player whose AXP2101 PMIC is also its charger: the R1, which
// has no MP2731. The percentage limit in power.c needs the MP2731's node, so on
// this player there are two switches instead, both written to the PMIC over
// I2C (bus 0, address 0x34):
//
//   * the charge limit: a lower target voltage than the stock 4.40 V (REG64h),
//     4.20 V for about 80 % or 4.10 V for about 70 %. The charge tapers off and
//     ends on its own at the lower ceiling; the charger itself is never
//     switched off.
//   * the current limit: charge current at most 500 mA (REG62h). Never raises
//     a current that is already lower.
//
// Switching either off writes back what was there before. Both are asserted
// again every few seconds from the power tick.

// True on a player charged by the PMIC alone: by the model table when
// system-info.json names one, otherwise by the MP2731's node being absent.
// Decides which controls the Power page shows.
bool axpcharge_applies(void);

// The charge levels the voltage cap offers, in percent: 100 is no cap.
#define AXPCHARGE_LEVEL_FULL 100
#define AXPCHARGE_LEVEL_80 80
#define AXPCHARGE_LEVEL_70 70

// The level saved in the config ([power] axp_charge_level), always one of the
// three above. A config from before there were three levels has only the 80 %
// switch ([power] charge_limit_80), which is read in its place.
int axpcharge_saved_level(void);

// Saves a level (snapped to one of the three), keeping the old 80 % switch
// in step so an older build reading the same config still caps the charge.
// Does not apply it.
void axpcharge_save_level(int level);

// Applies both at once: the level, and the 500 mA current cap. Does nothing
// where axpcharge_applies() is false.
void axpcharge_set(int level, bool limit_current);

// Re-asserts the switches, at most every few seconds. Called from the power
// tick.
void axpcharge_tick(void);

// True while the voltage cap is on and the PMIC reports the charge as done:
// the cable is in and nothing more goes into the battery. As of the last tick.
bool axpcharge_holding(void);

// One register of the PMIC, read or written over the same bus. Both players
// have the AXP2101, whichever of them charges. False when it does not answer,
// and always on the host.
bool axpcharge_reg_read(uint8_t reg, uint8_t *value);
bool axpcharge_reg_write(uint8_t reg, uint8_t value);

#endif /* AXPCHARGE_H */
