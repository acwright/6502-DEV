// startup.cpp: RESB and PHI2 driven low within milliseconds of power-on, before
// the core's 300 ms wait for USB, as lib/hal/teensy/startup.cpp does for the
// release (without its PSRAM search: the core build has no PSRAM).
#include <Arduino.h>

// RESB (pin 38, GPIO6 bit 28) and PHI2 (pin 13, GPIO7 bit 3): GPIO, low, out.
extern "C" FLASHMEM void startup_middle_hook(void) {
  static const uint8_t pins[2] = { 38, 13 };
  for (uint8_t pin : pins) {
    const struct digital_pin_bitband_and_config_table_struct *p = digital_pin_to_info_PGM + pin;
    *p->pad = IOMUXC_PAD_DSE(7) | IOMUXC_PAD_SPEED(2);
    *p->mux = 5 | 0x10;
    *(p->reg + 34) = p->mask;     // DR_CLEAR: low first...
    *(p->reg + 1) |= p->mask;     // ...then out (GDIR)
  }
}
