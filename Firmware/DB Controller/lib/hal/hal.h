/*
 * hal.h: everything the firmware asks of the hardware, in one place.
 *
 * Two versions: the Teensy's and the Mac's (devsim). Nothing outside them
 * includes an Arduino header. Only loop() and the loaders call these: the
 * machine's cycles never do (lib/machine/machine.h says how they reach the
 * world instead).
 *
 * This holds files and folders on the SD card, the three USB serial ports, the
 * clock chip, PSRAM and the time. The pins and the cycle timer are lib/bus's
 * (bus_hw.h); USB host and the network join with the work that uses them.
 */
#ifndef HAL_H
#define HAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Files on the SD card. Paths start at the card's root: "/ROMs/BIOS.bin". A
 * few may be open at once (HAL_MAX_FILES); hal_open() returns NULL past that. */
typedef struct hal_file hal_file_t;

#define HAL_MAX_FILES 4

enum {
  HAL_READ   = 0,  /* an existing file, read only */
  HAL_UPDATE = 1,  /* an existing file, read and written in place */
  HAL_CREATE = 2   /* a new, empty file, replacing any there; written */
};

bool        hal_sd_present(void);
hal_file_t *hal_open(const char *path, int mode);
int32_t     hal_read(hal_file_t *file, void *buffer, uint32_t length);   /* bytes read, or -1 */
int32_t     hal_write(hal_file_t *file, const void *buffer, uint32_t length);  /* bytes written, or -1 */
bool        hal_seek(hal_file_t *file, uint32_t position);
uint32_t    hal_size(hal_file_t *file);
void        hal_close(hal_file_t *file);
bool        hal_exists(const char *path);
bool        hal_remove(const char *path);
/* A new file of `size` bytes, every one zero: the Storage Card's image. Slow on
 * the Teensy, once; immediate on the Mac. */
bool        hal_make_zeroed(const char *path, uint32_t size);

/* Folders, and a file's name changed (replacing any file of the new name). */
bool        hal_mkdir(const char *path);
bool        hal_rename(const char *from, const char *to);

/* A folder's files, one at a time, in no set order: names only, no folders and
 * no names starting with a dot. */
typedef struct hal_dir hal_dir_t;
hal_dir_t  *hal_dir_open(const char *path);
bool        hal_dir_next(hal_dir_t *dir, char *name, uint32_t size);
void        hal_dir_close(hal_dir_t *dir);

/* The Teensy's three USB serial ports: the menu (Serial), the Serial Card's
 * console (SerialUSB1) and the agent port (SerialUSB2). Neither call waits:
 * a read takes what has come, a write what there is room for. */
enum { HAL_PORT_MENU = 0, HAL_PORT_CONSOLE = 1, HAL_PORT_AGENT = 2, HAL_PORTS = 3 };
int32_t     hal_port_read(int port, uint8_t *buffer, uint32_t length);         /* bytes read, 0 if none */
int32_t     hal_port_write(int port, const uint8_t *buffer, uint32_t length);  /* bytes taken */

/* The clock chip: seconds since 1970, UTC. On the Teensy it is set at each
 * upload and kept by the board's battery. */
uint32_t    hal_clock_get(void);
void        hal_clock_set(uint32_t unix_seconds);

/* PSRAM: its size in bytes, 0 with no chip, and memory from it. */
uint32_t    hal_psram_size(void);
void       *hal_psram_alloc(uint32_t size);   /* NULL with no chip or no room */
void        hal_psram_free(void *memory);

/* Milliseconds since power-on. */
uint32_t    hal_millis(void);

#ifdef __cplusplus
}
#endif

#endif
