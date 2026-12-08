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
 *     PHI2 falls, their pin writes begun by busAddrBy(P), which leaves room for
 *     the longest put (BUS_PUT_MAX) and the cards' set-up (BUS_SETUP);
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

#ifdef DBC_BUSLOG
// What loop() is doing, step by step, for a batch that stalls to record.
extern volatile uint8_t dbcStage;
#define DBC_STAGE(n) (dbcStage = (n))
#else
#define DBC_STAGE(n) ((void)0)
#endif

#ifdef DBC_BUSLOG
// A diagnostic build's record of the external cycles (DBC_BUSLOG; never in the
// release): each one's timing against its period's start and the PHI2 pin
// itself, kept in a ring until a write to BUSLOG_MARKER freezes it.
#define BUSLOG_SIZE   64
#define BUSLOG_MARKER 0x9FFF
enum : uint8_t {
  BUSLOG_PHI2_BEFORE_PUT  = 1,    // PHI2 high just before the access went out (should be low)
  BUSLOG_PHI2_AFTER_PUT   = 2,    // ...and just after (low)
  BUSLOG_PHI2_BEFORE_LATCH = 4,   // PHI2 high just before the byte was taken (high)
  BUSLOG_PHI2_AFTER_LATCH = 8,    // ...and just after (high)
  BUSLOG_HELD             = 16,   // a cycle RDY held, claimed again with its access left on the bus
  BUSLOG_IDLE_FIRST       = 32,   // the idle went out before the cycle ended
  BUSLOG_RDY_LOW          = 64,
};
struct BusLogEntry {
  uint32_t period;
  uint16_t address;
  uint8_t ctrl, data;             // data: the byte written, or taken
  uint8_t early, late;            // the data pins 67 ns before the byte was taken, and just after
  uint8_t flags;
  int16_t ahead;                  // the core's lead on the period's start when it reached the cycle
  int16_t put, latch, idle;       // clocks from the period's start (the fall); idle -1 until it goes out
  int16_t putFrom, idleFrom;      // when the pin writes began (put and idle end when they were done)
  int16_t latchFrom;              // when the latch's pin reads began (latch: when they were done)
  uint16_t wakeLate;              // how late this batch began
};
#endif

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

    // loop()'s changes to the machine (a reset, a load, the switches) are made
    // between batches: lock() masks them, once no access is left on the bus,
    // so PHI2 never clocks one twice while they wait. It waits for that at most
    // a period or two of PHI2; the machine falls behind while locked, and its
    // next external cycles move. unlock() lets the batches go on.
    void lock();
    void unlock();

    // Where PHI2 falls, against the schedule: the cycle counter at a fall, less
    // the start of its period, in CPU clocks (0 is on time). For selftest;
    // waits for a fall at most 2 ms with interrupts off. INT32_MIN if PHI2
    // isn't running, or is slower than 1 kHz.
    int32_t phi2Phase();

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
    // For selftest, cleared by clearWorst(): the clocks spent in batches, the
    // latest a batch began after the time it asked for, the core's lowest lead
    // on PHI2 at an internal cycle (negative: behind, as after a yield), and
    // the longest from an external byte to the next decision about the bus,
    // which BUS_END_MAX must cover.
    uint64_t busyClocks = 0;
    uint32_t worstWakeLate = 0;
    int32_t lowestLead = INT32_MAX;
    uint32_t worstEnd = 0;
    void clearWorst() { worstWakeLate = 0; lowestLead = INT32_MAX; worstEnd = 0; }
    // What ending a cycle is allowed, learnt as it runs: BUS_END_MAX to start
    // with, and a quarter more than the longest seen. An idle that a cycle's
    // end could run past goes out first, so a slow core spaces back-to-back
    // bus cycles out rather than leave an access on the bus as PHI2 rises.
    uint32_t endBudget = BUS_END_MAX;

#ifdef DBC_BUSLOG
    BusLogEntry busLog[BUSLOG_SIZE];
    uint32_t busLogNext = 0;          // entries written, ever; the newest is busLog[(busLogNext - 1) % BUSLOG_SIZE]
    volatile bool busLogFrozen = false;
    void busLogClear() { busLogFrozen = false; busLogNext = 0; logFreezeNext = false; }
    // The longest batch, and the furthest ahead a batch asked to be woken, with
    // the return it came from (its number in batchInner) and the state then.
    uint32_t statLongBatch = 0, statFarWake = 0;
    uint8_t statLongSite = 0, statFarSite = 0;
    uint32_t statFarB = 0;
    int32_t statFarS = 0;              // start(B) - now, when the far wake was asked for
    uint8_t site = 0;
    // Checkpoints through a batch: the longest time between two, and which two.
    uint32_t markAt = 0, statMaxGap = 0;
    uint8_t markId = 0, statGapFrom = 0, statGapTo = 0;
    uint16_t statEventsAtGap = 0;
    uint8_t statStageAtGap = 0;
    uint32_t statRtcAtGap = 0;       // the 32,768 Hz RTC's ticks across that gap
    uint32_t statStallAt = 0;        // the cycle counter when the first stall at the batch's start began
    void mark(uint8_t id) {
      const uint32_t now = busNow(), gap = now - markAt;
      if (gap > statMaxGap) { statMaxGap = gap; statGapFrom = markId; statGapTo = id; }
      markAt = now;
      markId = id;
    }
    uint32_t statLongEnd = 0;          // the longest endCycle, and the cycle it ended
    uint16_t statLongEndAddr = 0;
    uint8_t statLongEndCtrl = 0;
    bool statLongEndExternal = false;
    void statsClear() { statStageAtGap = 0; statMaxGap = 0; statGapFrom = statGapTo = 0; statLongBatch = statFarWake = 0; statLongSite = statFarSite = 0; statFarB = 0; statFarS = 0; statLongEnd = 0; }
    // The real pin code, timed with the bus idle (from loop(), locked): clocks
    // for putIdle with nothing to change, putIdle after a read of $0000 (every
    // address line changes), the data pins out and back in.
    void benchPins(uint32_t clocks[3]);
#endif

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

    uint32_t wantedAt = 0;          // the time the last batch asked to be woken at
    uint8_t lines = 0;              // IRQB and NMIB as last read, for internal cycles
    uint8_t linesAge = 0;           // internal cycles since
    uint32_t latchedAt = 0;         // when the last external byte was taken
#ifdef DBC_MOVELOG
  public:
    // A diagnostic build's record of moved cycles (DBC_MOVELOG; never in the
    // release): each time a cycle goes to a later period, why, and how late
    // the core and its batch were. A write to MOVELOG_MARKER stops the record.
    struct MoveLogEntry {
      uint32_t period;       // the period the cycle was due in
      uint16_t address;      // the access's address (0 for an internal cycle)
      uint8_t reason;        // BUS_MOVE_*
      uint8_t skip;          // periods moved
      int32_t past;          // clocks past the period's start when the move was decided
      uint32_t batchLate;    // how late the batch began, after the time it asked for
      uint32_t sinceEntry;   // clocks since the batch began
      uint32_t pc;           // the code the batch interrupted (guarded builds; 0 otherwise)
    };
    static const uint32_t MOVELOG_SIZE = 32;
    static const uint16_t MOVELOG_MARKER = 0x9FFF;
    MoveLogEntry moveLog[MOVELOG_SIZE];
    uint32_t moveLogNext = 0;         // entries written, ever
    volatile bool moveLogFrozen = false;
    void moveLogClear() { moveLogFrozen = false; moveLogNext = 0; }
  private:
    uint32_t moveEntered = 0, moveBatchLate = 0;
    void moveLogAdd(uint8_t reason, uint32_t skip, uint16_t address, int32_t past);
#endif
#ifdef DBC_BUSLOG
    BusLogEntry logOpen;             // the external cycle under way
    int32_t logIdleSlot = -1;        // the entry whose access the next idle takes off
    bool logFreezeNext = false;
    uint32_t batchLate = 0;
#endif
    volatile bool locked = false;

    uint32_t batchInner();
    uint32_t start(uint32_t b) const { return t0 + P * b; }
    static int32_t until(uint32_t t) { return (int32_t)(t - busNow()); }
    uint32_t wake(uint32_t t) const;
    void idleNow();
    void endCycle(uint8_t data, uint8_t lines, bool external);
    bool stopDue() const;
};

#endif
