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
/* The three serial ports as pseudo-terminals, with links to them in `folder`
 * named menu, console and agent, which a terminal or a script opens as it would
 * the board's ports. False if they couldn't be made. Without it, the ports read
 * nothing and take everything written. */
bool hal_mac_open_ports(const char *folder);
/* A test's own stand-in for a port, instead: reads come from `input`, writes go
 * to `output`; either may be NULL. */
typedef int32_t (*hal_mac_port_fn)(int port, uint8_t *buffer, uint32_t length);
void hal_mac_hook_ports(hal_mac_port_fn input, hal_mac_port_fn output);
/* The network: sockets on 127.0.0.1. The address comes `ms` after
 * hal_net_begin(), as DHCP's would (0 unless set), and a renewal's answer
 * `ms` after hal_net_renew(). */
void hal_mac_net_delay(uint32_t ms);
/* Connections open now, for the tests: none may be left behind. */
int hal_mac_net_open(void);
/* Writes take nothing while set, as from a client that has stopped reading. */
void hal_mac_net_stall_writes(bool stalled);

#ifdef __cplusplus
}
#endif

#endif
