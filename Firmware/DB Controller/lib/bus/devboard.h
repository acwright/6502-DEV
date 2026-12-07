/*
 * devboard.h: where the DEV Board's bus lines are on the Teensy 4.1's fast GPIO
 * ports. Rev 1.0 and Rev 1.1 are wired the same.
 *
 * From the netlist: each line goes through an SN74LVC4245A, its OE tied low.
 *
 *   U1, U2  A0-A15                  Teensy to bus (DIR low)
 *   U3      PHI2, RESB, RWB, SYNC   Teensy to bus (DIR low)
 *   U5      D0-D7                   DIR is the bus's RWB: high, bus to Teensy;
 *                                   low, Teensy to bus
 *   U6      IRQB, NMIB, RDY, BE     bus to Teensy (DIR high); each has a 10k
 *                                   pull-up on the bus side. RESB has none.
 *
 * Teensy pin to port bit, from the Teensy core's core_pins.h (Teensy 4.1), with
 * GPIO6-9 the fast ports the core's start-up selects:
 *
 *   A0  0 6.3    A4  5 9.8    A8   9 7.11   A12 24 6.12   D0-D7 19 18 14 15 40 41 17 16
 *   A1  2 9.4    A5  6 7.10   A9  10 7.0    A13 25 6.13         = 6.16 to 6.23, in order
 *   A2  3 9.5    A6  7 7.17   A10 11 7.2    A14 30 8.23   RESB 38 6.28   RWB  32 7.12
 *   A3  4 9.6    A7  8 7.16   A11 12 7.1    A15 31 8.22   SYNC 37 7.19   PHI2 13 7.3
 *   IRQB 33 9.7  NMIB 34 7.29  RDY 36 7.18  BE 35 7.28
 *
 * PHI2's pin is QuadTimer 2's output while the clock runs, and a GPIO held low
 * while it is stopped.
 */
#ifndef _DEVBOARD_H
#define _DEVBOARD_H

#include <stdint.h>

// The ports, in the order the pin code keeps them.
enum BusPort : uint8_t { BUS_GPIO6 = 0, BUS_GPIO7, BUS_GPIO8, BUS_GPIO9, BUS_PORTS };

struct BusBit {
  uint8_t port;
  uint8_t bit;
};

static const BusBit DEV_ADDRESS[16] = {
  {BUS_GPIO6, 3},  {BUS_GPIO9, 4},  {BUS_GPIO9, 5},  {BUS_GPIO9, 6},   // A0-A3
  {BUS_GPIO9, 8},  {BUS_GPIO7, 10}, {BUS_GPIO7, 17}, {BUS_GPIO7, 16},  // A4-A7
  {BUS_GPIO7, 11}, {BUS_GPIO7, 0},  {BUS_GPIO7, 2},  {BUS_GPIO7, 1},   // A8-A11
  {BUS_GPIO6, 12}, {BUS_GPIO6, 13}, {BUS_GPIO8, 23}, {BUS_GPIO8, 22},  // A12-A15
};

#define DEV_DATA_SHIFT 16                       // D0-D7 are GPIO6 bits 16-23
#define DEV_DATA_MASK  (0xFFu << DEV_DATA_SHIFT)
#define DEV_RESB_MASK  (1u << 28)               // GPIO6
#define DEV_RWB_MASK   (1u << 12)               // GPIO7
#define DEV_SYNC_MASK  (1u << 19)               // GPIO7
#define DEV_PHI2_MASK  (1u << 3)                // GPIO7
#define DEV_RDY_MASK   (1u << 18)               // GPIO7, in
#define DEV_BE_MASK    (1u << 28)               // GPIO7, in
#define DEV_NMIB_MASK  (1u << 29)               // GPIO7, in
#define DEV_IRQB_MASK  (1u << 7)                // GPIO9, in

#endif
