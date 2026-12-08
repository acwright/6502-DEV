// startup.cpp: before the C++ constructors, from the core's
// startup_middle_hook: the bus's RESB and PHI2 driven low, and the PSRAM chips
// found and mapped (psram.cpp).
//
// RESB and PHI2: the core's start-up waits about 300 ms for USB after this
// hook, and the pins float until something drives them. Here they are low
// within a few milliseconds of power-on; BusPins::begin() takes them over in
// setup(). The fast GPIO ports are already chosen (the core does it just
// before this hook).

#include <Arduino.h>
#include "psram.h"

// RESB (pin 38, GPIO6 bit 28) and PHI2 (pin 13, GPIO7 bit 3): GPIO, low, out.
FLASHMEM static void busLinesLow() {
  static const uint8_t pins[2] = { 38, 13 };
  for (uint8_t pin : pins) {
    const struct digital_pin_bitband_and_config_table_struct *p = digital_pin_to_info_PGM + pin;
    *p->pad = IOMUXC_PAD_DSE(7) | IOMUXC_PAD_SPEED(2);
    *p->mux = 5 | 0x10;
    *(p->reg + 34) = p->mask;     // DR_CLEAR: low first...
    *(p->reg + 1) |= p->mask;     // ...then out (GDIR)
  }
}

extern "C" FLASHMEM void startup_middle_hook(void) {
  busLinesLow();
#ifndef DBC_NO_PSRAM
  psramFind();   // not in a diagnostic build (devboard_nopsram), which leaves the chips as the core found them
#endif
}
