/*
 * timing.h: the external cycle's schedule, in clocks of the Teensy's 600 MHz
 * CPU, measured from the start of the cycle's PHI2 period (PHI2 falls, and the
 * low half begins). PHI2 rises at P/2 and falls again at P.
 *
 *   PHI2  ‾‾‾‾\______________________/‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾‾\_______
 *             0  ADDR_AT     ADDR_BY  P/2            LATCH_AT  P  P+ADDR_AT
 *                address, RWB, SYNC   (cards answer)  byte,    next cycle's
 *                and write data out                   RDY in   address, or idle
 *
 * The figures come from a prototype of this scheme run on a Teensy 4.1, and from
 * the DEV Board itself (sitting 1, 2026-12-07: the pin code's own cost, measured
 * with the diagnostic build). Every clock count here is a CPU clock (1.67 ns); P
 * is 600 at 1 MHz.
 */
#ifndef _BUS_TIMING_H
#define _BUS_TIMING_H

#include <stdint.h>

#define BUS_CPU_HZ 600000000u

// The address, RWB, SYNC and a write's data go out no sooner than this after
// PHI2 falls, so the last cycle's are held past the fall...
#define BUS_ADDR_AT 40u
// The longest putting the bus in a new state takes (BusPins::putAccess or
// putIdle), from the call to the last pin written. Measured on the DEV Board's
// Teensy (pinbench, 2026-12-07): the idle with nothing to change 58, an access
// with every address line changing about 85, a write with its data pins turned
// out about 100. Before the pin code was made one write a port it was 180, and a
// late cycle's address was still going out as PHI2 rose.
#define BUS_PUT_MAX 120u
// The address, RWB and SYNC steady at the cards before PHI2 rises: the
// transceivers, a card's decoding (a 74HC138) and its chip's own set-up.
#define BUS_SETUP 50u      // 83 ns
// ...so a cycle's pin writes must start by this, or the cycle moves to the next
// period, as RDY would hold a CPU: it is never put out half in time.
static inline uint32_t busAddrBy(uint32_t period) { return period / 2 - BUS_PUT_MAX - BUS_SETUP; }
// A read's byte, then RDY, are taken from this long before PHI2 falls. IRQB
// and NMIB are read earlier, while the cycle waits for this.
static inline uint32_t busLatchAt(uint32_t period) { return period - 50u; }
// After an external cycle the bus goes idle (address $FFFF, RWB high) no sooner
// than ADDR_AT after PHI2 falls, and its pin writes must start this long before
// PHI2 rises again, so no card sees the access twice.
#define BUS_IDLE_SETUP (BUS_PUT_MAX + BUS_SETUP)

// The longest the core and the stand-ins take to end a cycle (measured on a
// Teensy: the core's worst was 168). Between an external read's byte and the next decision
// about the bus there is only that and a little bookkeeping: at 1 MHz the byte
// and RDY are in by about 580 and the next address is due by 800, so back-to-back
// external cycles keep their periods. If the time left is shorter than this,
// the idle goes out before the cycle ends.
#define BUS_END_MAX 200u

// The core runs no further ahead of PHI2 than this: 12 cycles at 1 MHz. Each
// batch runs about half of it, so each costs its entry and the PIT's setting
// once for six cycles (on the board, with 6 cycles of lead, those took a
// tenth of the CPU). A real card's IRQB or NMIB is seen up to this early.
#define BUS_LEAD 7200u
// A batch is woken this long before an external cycle's period begins: the
// interrupt can be up to 240 clocks late with USB busy (measured on a Teensy).
#define BUS_MARGIN 500u
// A batch never waits longer than this for a moment to come: it ends, and the
// next is woken in time for it. So slow clocks never hold the CPU.
#define BUS_WAIT_MAX 1200u
// The longest an internal cycle can take: the core, the stand-ins, and a PSRAM
// store miss (measured: about 1,200). With the bus owed an idle sooner than
// this, the idle is put out before the internal cycle runs.
#define BUS_INTERNAL_MAX 1500u
// PHI2 is stopped in the low half after a fall, no later than this before the
// rise.
#define BUS_STOP_SETUP 100u
// A batch that has run this long ends at the next safe moment, and the next
// starts BUS_YIELD later, so loop() always gets a share: with every cycle
// external (RAM switched off) a batch would otherwise never end. The core falls
// behind meanwhile, and its next external cycles move.
#define BUS_BATCH_MAX 60000u    // 100 us
#define BUS_YIELD 12000u        // 20 us
// The furthest the core may fall behind PHI2 (a long lock from loop(), or a
// core slower than the clock): past it, its next cycle moves to the period
// under way, as if RDY had held it, and the periods between are idle ones.
// Far less than the 2^31 clocks (3.6 s) at which the counter's arithmetic
// would turn behind into ahead.
#define BUS_BEHIND_MAX 30000000u   // 50 ms

// A start puts the first period this far ahead, to set up in.
#define BUS_START_DELAY 2000u

#endif
