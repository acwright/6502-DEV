#include "BusPins.h"

#include <string.h>

#include "../w65c02/w65c02.h"

void BusPins::begin() {
  memset(low, 0, sizeof(low));
  memset(high, 0, sizeof(high));
  memset(addressMask, 0, sizeof(addressMask));
  for (int b = 0; b < 16; b++) {
    const uint8_t port = DEV_ADDRESS[b].port;
    const uint32_t mask = 1u << DEV_ADDRESS[b].bit;
    addressMask[port] |= mask;
    for (int v = 0; v < 256; v++) {
      if (b < 8 && ((v >> b) & 1)) low[port][v] |= mask;
      if (b >= 8 && ((v >> (b - 8)) & 1)) high[port][v] |= mask;
    }
  }

  busPadsInit();

  // The idle bus's levels, with RESB and PHI2 low, into the output registers
  // first, while every pin is still an input.
  for (int p = 0; p < BUS_PORTS; p++) {
    dr[p] = low[p][0xFF] | high[p][0xFF];
    gdir[p] = 0;
  }
  dr[BUS_GPIO7] |= DEV_RWB_MASK;
  busWriteDR(BUS_GPIO6, dr[BUS_GPIO6]);

  // RESB first: its pin floats until now, and nothing must run before it is low.
  gdir[BUS_GPIO6] = DEV_RESB_MASK;
  busWriteGDIR(BUS_GPIO6, gdir[BUS_GPIO6]);

  // PHI2 low, so the cards never see a floating clock.
  busWriteDR(BUS_GPIO7, dr[BUS_GPIO7]);
  gdir[BUS_GPIO7] = DEV_PHI2_MASK;
  busWriteGDIR(BUS_GPIO7, gdir[BUS_GPIO7]);

  // Then the address, RWB (high) and SYNC (low). The data pins stay inputs.
  busWriteDR(BUS_GPIO8, dr[BUS_GPIO8]);
  busWriteDR(BUS_GPIO9, dr[BUS_GPIO9]);
  gdir[BUS_GPIO6] |= addressMask[BUS_GPIO6];
  gdir[BUS_GPIO7] |= addressMask[BUS_GPIO7] | DEV_RWB_MASK | DEV_SYNC_MASK;
  gdir[BUS_GPIO8] |= addressMask[BUS_GPIO8];
  gdir[BUS_GPIO9] |= addressMask[BUS_GPIO9];
  for (int p = 0; p < BUS_PORTS; p++) busWriteGDIR((uint8_t)p, gdir[p]);
  dataOut = false;

  busNmiEdgeInit();
  (void)busNmiEdge();
}

// Each port's next state straight from the tables, and one write a port: no
// loop and no branches. On the board the old loop cost about 100 clocks before
// it wrote anything, which put a late cycle's address out as PHI2 rose
// (sitting 1, 2026-12-07).
FASTRUN void BusPins::put(uint16_t address, bool read, bool sync, uint8_t data, bool resb) {
  busSpendPinCode();
  const uint32_t lo = address & 0xFFu, hi = address >> 8;
  // The byte does nothing while the data pins are inputs. PHI2's own bit (its
  // pad is the timer's while it runs) stays as it was.
  const uint32_t v6 = low[BUS_GPIO6][lo] | high[BUS_GPIO6][hi] | ((uint32_t)data << DEV_DATA_SHIFT) | ((uint32_t)resb * DEV_RESB_MASK);
  const uint32_t v7 = low[BUS_GPIO7][lo] | high[BUS_GPIO7][hi] | ((uint32_t)read * DEV_RWB_MASK) | ((uint32_t)sync * DEV_SYNC_MASK) |
                      (dr[BUS_GPIO7] & DEV_PHI2_MASK);
  const uint32_t v8 = low[BUS_GPIO8][lo] | high[BUS_GPIO8][hi];
  const uint32_t v9 = low[BUS_GPIO9][lo] | high[BUS_GPIO9][hi];
  busWritePort(BUS_GPIO6, dr[BUS_GPIO6], v6);
  busWritePort(BUS_GPIO7, dr[BUS_GPIO7], v7);
  busWritePort(BUS_GPIO8, dr[BUS_GPIO8], v8);
  busWritePort(BUS_GPIO9, dr[BUS_GPIO9], v9);
  dr[BUS_GPIO6] = v6;
  dr[BUS_GPIO7] = v7;
  dr[BUS_GPIO8] = v8;
  dr[BUS_GPIO9] = v9;
}

FASTRUN void BusPins::dataPinsIn() {
  if (!dataOut) return;
  gdir[BUS_GPIO6] &= ~DEV_DATA_MASK;
  busWriteGDIR(BUS_GPIO6, gdir[BUS_GPIO6]);
  dataOut = false;
}

FASTRUN void BusPins::putAccess(uint16_t address, uint8_t ctrl, uint8_t data) {
  const bool read = (ctrl & W65C02_RWB) != 0;
  const bool resb = (ctrl & W65C02_RESB) != 0;
  if (read) {
    dataPinsIn();                                    // in before RWB may rise
    put(address, true, (ctrl & W65C02_SYNC) != 0, 0, resb);
  } else {
    put(address, false, false, data, resb);          // RWB low and the byte in the register...
    if (!dataOut) {                                  // ...then the pins out
      gdir[BUS_GPIO6] |= DEV_DATA_MASK;
      busWriteGDIR(BUS_GPIO6, gdir[BUS_GPIO6]);
      dataOut = true;
    }
  }
}

FASTRUN void BusPins::putIdle() {
  dataPinsIn();
  put(0xFFFF, true, false, 0, resbHigh());
}

void BusPins::putResb(bool high) {
  const uint32_t v = (dr[BUS_GPIO6] & ~DEV_RESB_MASK) | (high ? DEV_RESB_MASK : 0);
  if (v != dr[BUS_GPIO6]) {
    dr[BUS_GPIO6] = v;
    busWriteDR(BUS_GPIO6, v);
  }
}

FASTRUN bool BusPins::latch(uint8_t &data) {
  data = (uint8_t)(busReadPSR(BUS_GPIO6) >> DEV_DATA_SHIFT);
  return (busReadPSR(BUS_GPIO7) & DEV_RDY_MASK) != 0;
}

// IRQB is a level, read as it stands. NMIB is given to the core low for one
// cycle for each falling edge the pin has latched, so the core sees each edge
// once, however short the pulse and whenever it came.
FASTRUN uint8_t BusPins::lines() {
  const uint32_t p9 = busReadPSR(BUS_GPIO9);
  return (uint8_t)(((p9 & DEV_IRQB_MASK) ? W65C02_IRQB : 0) | (busNmiEdge() ? 0 : W65C02_NMIB) | W65C02_RDY);
}
