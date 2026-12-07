/*
 * BusPins.h: the DEV Board's bus, as register writes.
 *
 * Each call puts the whole bus in one state with one write to each port (a
 * toggle of the bits that change), from copies of the registers, so nothing is
 * read back.
 * The data pins are turned round in the only safe order (U5 follows the bus's
 * RWB): in before RWB rises, and out only after RWB is low.
 *
 * No waiting here: BusRunner says when.
 */
#ifndef _BUS_PINS_H
#define _BUS_PINS_H

#include <stdint.h>

#include "bus_hw.h"
#include "../machine/platform.h"

class BusPins {
  public:
    // Power-on, in this order: RESB driven low before any other line; PHI2's
    // pin driven low; the bus idle (address $FFFF, RWB high, SYNC low) with
    // the data pins left as inputs.
    void begin();

    // An access: the address, RWB, SYNC and RESB from ctrl (the W65C02_ bits),
    // and on a write the byte. Call while PHI2 is low.
    void putAccess(uint16_t address, uint8_t ctrl, uint8_t data);
    // The idle bus: address $FFFF, RWB high, SYNC low. RESB as it was.
    void putIdle();
    // RESB alone.
    void putResb(bool high);

    // A read's byte, then RDY (true: high), taken before PHI2 falls.
    bool latch(uint8_t &data);
    // The data pins as they stand, for the diagnostic build's record.
    uint8_t dataNow() { return (uint8_t)(busReadPSR(BUS_GPIO6) >> DEV_DATA_SHIFT); }
    // IRQB and NMIB, for an internal cycle; RDY reads high.
    uint8_t lines();

    bool resbHigh() const { return (dr[BUS_GPIO6] & DEV_RESB_MASK) != 0; }

  private:
    uint32_t low[BUS_PORTS][256];    // each port's address bits for A0-A7, by byte
    uint32_t high[BUS_PORTS][256];   // and for A8-A15
    uint32_t addressMask[BUS_PORTS];
    uint32_t dr[BUS_PORTS];          // the output registers as written
    uint32_t gdir[BUS_PORTS];        // the direction registers as written
    bool dataOut = false;

    void put(uint16_t address, bool read, bool sync, uint8_t data, bool resb);
    void dataPinsIn();
};

#endif
