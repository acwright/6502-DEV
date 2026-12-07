/*
 * BusRunner.h: the machine on the DEV Board's pins, run ahead of PHI2.
 *
 * PHI2 comes from a hardware timer and never waits for anything (ruling 24).
 * The core runs in batches, each woken by a timer interrupt (the PIT on the
 * Teensy), up to BUS_LEAD ahead of PHI2. Every core cycle has its own PHI2
 * period, B, counted from power-on: periods = cycles run + cycles moved.
 *
 * AN INTERNAL CYCLE takes no real time and touches no pin: the bus stays idle
 * (address $FFFF, RWB high). Only a change of RESB waits for its period.
 *
 * AN EXTERNAL CYCLE waits for its own period, B:
 *   - its address, RWB, SYNC and a write's byte go out at BUS_ADDR_AT after
 *     PHI2 falls, and by busAddrBy(P);
 *   - its byte (on a read) and RDY are taken at busLatchAt(P), before PHI2 falls;
 *   - after the fall the bus goes idle again, or carries the next external
 *     cycle, before PHI2 rises again: no card sees an access twice.
 * If the core reaches an external cycle after its address deadline, the cycle
 * MOVES to the first period it can make, with the bus idle meanwhile, as a
 * real CPU held one cycle by RDY would look to the cards. It is never cut short.
 * A cycle that RDY held repeats with its access left on the bus.
 *
 * Between an external cycle's byte and the next decision about the bus, the
 * code runs only the core and the stand-ins: no PSRAM, no waiting. Before an
 * internal cycle, which may take a PSRAM miss, an owed idle is put out first.
 *
 * Nothing waits longer than BUS_WAIT_MAX: a batch ends, and asks to be woken in
 * time for whatever comes next. So a slow clock never holds the CPU. And no
 * batch runs longer than BUS_BATCH_MAX: with every cycle external (RAM off) it
 * would never end, so it stops, the bus idle, and loop() has BUS_YIELD before
 * the next; the core's next external cycles move meanwhile.
 *
 * THE LINES: IRQB is read when the core reaches each cycle, up to BUS_LEAD
 * early. NMIB is an edge, latched by the pin's GPIO, so none is missed between
 * batches; the core sees it low for one cycle. RDY counts only on an external
 * cycle, read with its byte, on a write as well as a read.
 *
 * RUN, STOP AND STEP: run() starts PHI2 and the core; it stops after a number
 * of cycles, or before the next opcode fetch, or on stop(). Stopping lets PHI2
 * finish the periods of the cycles already run and stops it in the low half,
 * so the core is never ahead of a stopped PHI2. A start goes on from the same
 * period count.
 */
#ifndef _BUS_RUNNER_H
#define _BUS_RUNNER_H

#include <stdint.h>

#include "BusPins.h"
#include "timing.h"
#include "../machine/machine.h"

#define BUS_FOREVER UINT64_MAX

class BusRunner {
  public:
    explicit BusRunner(Machine &machine) : machine(machine) {}

    // Power-on: the pins (RESB low first) and PHI2 stopped low.
    void begin();
    // PHI2's frequency, 1 Hz to 1 MHz. Only while stopped.
    void setFrequency(uint32_t hertz);
    uint32_t period() const { return P; }

    // From loop(): start PHI2 and the core, to stop after `cycles` cycles, or
    // before the next opcode fetch once one cycle has run (an instruction
    // step); and stop. The next batch takes each.
    void run(uint64_t cycles = BUS_FOREVER, bool toInstruction = false);
    void stop() { stopWanted = true; }
    bool stopped() const { return state == STOPPED && !startWanted; }

    // One batch, from the timer's interrupt. Returns the cycle counter's time
    // to be woken at.
    uint32_t batch();

    // The PHI2 period the core's next cycle goes on.
    uint32_t nextPeriod() const { return B; }

    // What happened, for selftest and the tests.
    uint64_t cyclesRun = 0;
    uint64_t externals = 0;     // external accesses put on the bus
    uint64_t moves = 0;         // periods a cycle moved by
    uint64_t lateIdles = 0;     // an idle put out after PHI2 rose: never, if the margins hold
    uint64_t lateLatches = 0;   // a byte taken after PHI2 fell: the same
    uint64_t batches = 0;
    uint64_t yields = 0;        // batches ended to give loop() its turn

  private:
    Machine &machine;
    BusPins pins;

    enum : uint8_t { STOPPED, RUNNING } state = STOPPED;
    volatile bool startWanted = false;
    volatile bool stopWanted = false;
    uint64_t budget = 0;            // cycles left in this run
    bool toInstruction = false;
    bool ranOne = false;

    uint32_t P = 600;               // PHI2's period, in CPU clocks
    uint32_t addrBy = 200, latchAt = 550;
    uint32_t t0 = 0;                // when period 0 began (PHI2 fell), wrapping
    uint32_t B = 0;                 // the period of the core's next cycle

    // An external cycle with its access out, waiting for its byte.
    bool extOpen = false;
    uint32_t extStart = 0;          // its period's start
    uint32_t extB = 0;              // its period
    bool extLinesTaken = false;     // IRQB and NMIB read for it...
    uint8_t extLines = 0;           // ...as these
    // The last external access, still on the bus until the idle is put out.
    bool owed = false;
    uint32_t idleAt = 0, idleBy = 0;
    bool held = false;              // RDY was low: the same access repeats
    uint16_t onAddress = 0;
    uint8_t onCtrl = 0, onData = 0;

    uint32_t start(uint32_t b) const { return t0 + P * b; }
    static int32_t until(uint32_t t) { return (int32_t)(t - busNow()); }
    uint32_t wake(uint32_t t) const;
    void idleNow();
    void endCycle(uint8_t data, uint8_t lines, bool external);
    bool stopDue() const;
};

#endif
