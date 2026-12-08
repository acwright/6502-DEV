// hal_core.cpp: the hardware layer for the core build, which has none of it.
// No SD card, no PSRAM, no files: lib/machine is built whole, but the core
// build routes nothing to the stand-ins or the cart, so none of these is ever
// asked for anything that matters. The clock chip is the only real one.
#include <Arduino.h>

#include "../lib/hal/hal.h"

// The SD rung (DBC_CORE_SD) has the release's own SD card code instead
// (lib/hal/teensy/hal_sd_teensy.cpp).
#ifndef DBC_CORE_SD
bool hal_sd_present(void) { return false; }
hal_file_t *hal_open(const char *, int) { return nullptr; }
int32_t hal_read(hal_file_t *, void *, uint32_t) { return -1; }
int32_t hal_write(hal_file_t *, const void *, uint32_t) { return -1; }
bool hal_seek(hal_file_t *, uint32_t) { return false; }
uint32_t hal_size(hal_file_t *) { return 0; }
void hal_close(hal_file_t *) {}
bool hal_exists(const char *) { return false; }
bool hal_remove(const char *) { return false; }
bool hal_make_zeroed(const char *, uint32_t) { return false; }
#endif

// The ports rung (DBC_CORE_PORTS) has the release's hal_teensy.cpp, these with it.
#ifndef DBC_CORE_PORTS
uint32_t hal_clock_get(void) { return (uint32_t)rtc_get(); }
void hal_clock_set(uint32_t unix_seconds) { rtc_set(unix_seconds); }

uint32_t hal_psram_size(void) { return 0; }
void hal_psram_pads(uint8_t mb[2]) { mb[0] = mb[1] = 0; }
void *hal_psram_alloc(uint32_t) { return nullptr; }
void hal_psram_free(void *) {}

uint32_t hal_millis(void) { return millis(); }
uint32_t hal_micros(void) { return micros(); }
#endif
