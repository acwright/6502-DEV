/*
 * page.h: the web page, gzipped, built into the firmware by html/build.py from
 * html/page.html (lib/net/page.c). On the Teensy it stays in flash: it needs
 * no SD card and no RAM, and always matches the firmware it came with.
 */
#ifndef DBC_PAGE_H
#define DBC_PAGE_H

#include <stdint.h>

#if defined(__IMXRT1062__)
#define DBC_PAGE_IN_FLASH __attribute__((section(".progmem")))
#else
#define DBC_PAGE_IN_FLASH
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern const uint8_t DBC_PAGE[];
extern const uint32_t DBC_PAGE_LENGTH;
extern const char DBC_PAGE_ETAG[];   /* quoted, as an ETag is sent */

#ifdef __cplusplus
}
#endif

#endif
