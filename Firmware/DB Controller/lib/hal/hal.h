/*
 * hal.h: everything the firmware asks of the hardware, in one place.
 *
 * Two versions: the Teensy's and the Mac's (devsim). Nothing outside them
 * includes an Arduino header. Only loop() and the loaders call these: the
 * machine's cycles never do (lib/machine/machine.h says how they reach the
 * world instead).
 *
 * This holds files and folders on the SD card, the three USB serial ports, the
 * clock chip, PSRAM, the time, the USB keyboard and joysticks, and the network.
 * The pins and the cycle timer are lib/bus's (bus_hw.h).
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

/* The clock chip: seconds since 1970 in the machine's own time, as a DS1511's
 * is whatever it was set to. The Teensy Loader app sets it to the computer's
 * local time at each upload (PJRC's command-line loader doesn't), the 6502
 * sets it through the RTC Card, and the board's battery keeps it. */
uint32_t    hal_clock_get(void);
void        hal_clock_set(uint32_t unix_seconds);

/* PSRAM: its size in bytes, 0 with no chip, and memory from it. hal_psram_pads
 * gives the MB on each of the Teensy's footprints: [0] the smaller pads, [1]
 * the larger. */
uint32_t    hal_psram_size(void);
void        hal_psram_pads(uint8_t mb[2]);
void       *hal_psram_alloc(uint32_t size);   /* NULL with no chip or no room */
void        hal_psram_free(void *memory);

/* The heap's bytes in use (malloc's). The network's buffers come from it
 * (QNEthernet's lwIP has MEM_LIBC_MALLOC), so memory the network loses shows
 * here as a figure that keeps rising. */
uint32_t    hal_heap_used(void);

/* Milliseconds and microseconds since power-on. */
uint32_t    hal_millis(void);
uint32_t    hal_micros(void);

/* The CPU's clock and the peripheral bus's, in Hz: 600 and 150 MHz on the
 * Teensy, or PHI2's timer and the cycle counter disagree (selftest checks). */
uint32_t    hal_cpu_hz(void);
uint32_t    hal_bus_hz(void);

/* What the USB keyboard and joysticks did, an event at a time, for the GPIO
 * Card: kind is one of INPUT_KEY_DOWN, INPUT_KEY_UP and INPUT_JOYSTICK
 * (machine.h), value a USB HID keycode or the joystick's buttons. False when
 * there is none. On the Mac, there never is. */
bool        hal_input_next(uint8_t *kind, uint8_t *value);

/* loop()'s housekeeping, once a pass: USB host's work, on the Teensy. */
void        hal_poll(void);

/* The DEV Board's own buttons, each press once, debounced: a mask of these. */
enum { HAL_BUTTON_RUN = 1, HAL_BUTTON_STEP = 2, HAL_BUTTON_CLOCK = 4, HAL_BUTTON_RESET = 8 };
uint8_t     hal_buttons(void);

/* The network: TCP, as a server, and nothing else. On the Teensy each call is
 * one or two of QNEthernet's, none of them one that waits; on the Mac they are
 * sockets on 127.0.0.1. Only lib/net calls them, and only from loop().
 *
 * A connection is a number from 0 to HAL_NET_CONNECTIONS - 1, until it is
 * closed. On the Teensy, what each does:
 *
 *   hal_net_begin      Ethernet.begin(): DHCP started, not waited for
 *   hal_net_poll       Ethernet.loop()
 *   hal_net_address    Ethernet.localIP(), 0 without a link
 *   hal_net_listen     EthernetServer::beginWithReuse(port): SO_REUSEADDR, as on the Mac
 *   hal_net_unlisten   EthernetServer::end()
 *   hal_net_accept     EthernetServer::accept(), kept in a free slot
 *   hal_net_read       available(), then read(); -1 once !connected() and empty
 *   hal_net_write      write() of what availableForWrite() allows, then flush()
 *   hal_net_shutdown   closeOutput()
 *   hal_net_close      close(), never stop(), which waits
 *   hal_net_renew      Ethernet.renewDHCP(): a DHCP renewal asked for now
 *   hal_net_renewed    renewals the DHCP server has answered, from lwIP's
 *                      DHCP state (RENEWING or REBINDING, then BOUND again) */
#define HAL_NET_CONNECTIONS 4

bool        hal_net_begin(void);               /* false if there is no network hardware */
void        hal_net_poll(void);
uint32_t    hal_net_address(void);             /* IPv4, a.b.c.d as 0xaabbccdd; 0 while there is none */
uint16_t    hal_net_listen(uint16_t port);       /* the port listened on (on the Mac, 0 asks for any), or 0 if it can't */
void        hal_net_unlisten(void);
int         hal_net_accept(void);              /* a new connection, or -1 */
int32_t     hal_net_read(int c, uint8_t *buffer, uint32_t length);         /* bytes, 0 if none yet, -1 if it has ended */
int32_t     hal_net_write(int c, const uint8_t *buffer, uint32_t length);  /* bytes taken, -1 if it has ended */
void        hal_net_shutdown(int c);           /* nothing more will be sent */
void        hal_net_close(int c);
bool        hal_net_renew(void);               /* false with no lease to renew, or if it couldn't be sent */
uint32_t    hal_net_renewed(void);             /* since power-on: ours, and DHCP's own at half the lease when seen */

#ifdef __cplusplus
}
#endif

#endif
