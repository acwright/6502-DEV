/*
 * hal_mac.h: what devsim and the tests set in the Mac's hardware layer.
 */
#ifndef HAL_MAC_H
#define HAL_MAC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The folder that stands for the SD card; NULL for no card. */
void hal_mac_set_sd(const char *folder);
/* PSRAM's size in bytes: 8 MB unless set, 0 for a Teensy with no chip. */
void hal_mac_set_psram(uint32_t bytes);
/* The clock chip: from the Mac's clock, unless fixed here (0 lets it run). A
 * fixed clock still moves when hal_mac_advance_clock() says so. */
void hal_mac_fix_clock(uint32_t unix_seconds);
void hal_mac_advance_clock(uint32_t seconds);

#ifdef __cplusplus
}
#endif

#endif
