// psram.h: the PSRAM chips, wherever a Teensy 4.1 has them (psram.cpp).
// Identical in the DB Controller (lib/hal/teensy/) and the DB Emulator (src/).
#ifndef PSRAM_H
#define PSRAM_H

#include <stdint.h>

// From startup_middle_hook: finds the chips the Teensy core missed, and maps
// the chips and nothing past them.
void psramFind(void);

// MB on each footprint once psramFind() has run: [0] the smaller pads, [1] the
// larger. The core's external_psram_size is their total.
extern uint8_t psramMb[2];

#endif
