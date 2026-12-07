/*
 * DevBoard.h: a model of the DEV Board, with cards on its bus, for the pin code
 * to drive on the Mac. It is lib/bus's hardware there (bus_hw_mac.h).
 *
 * WHAT IT MODELS
 *
 * The Teensy's four fast GPIO ports and the five transceivers from the netlist,
 * with its own map of which pin is which line (the netlist's Teensy pins, and
 * the Teensy core's pin table), so a wrong map in the firmware shows. U1 to U3
 * carry the address, PHI2, RESB, RWB and SYNC out; U5 carries the data, in the
 * direction the bus's RWB gives it; U6 brings IRQB, NMIB, RDY and BE in, each
 * pulled up. A Teensy pin that is not an output leaves its line floating.
 *
 * PHI2 is the timer's: a period of P clocks, low then high, started and stopped
 * by the pin code. The model keeps the time in clocks of the 600 MHz CPU. Every
 * register access costs what it was measured to on a Teensy, and the pin code
 * tells the model when the core has run a cycle, which costs what the test sets. A test
 * can also make things late: a batch's interrupt, each register access, and an
 * internal cycle's PSRAM miss, each by as much as the Teensy can be.
 *
 * As PHI2 rises, the cards see the bus as it stands: a card in an I/O window,
 * or the COB Memory Card's RAM and ROM, answers. A read's byte is on the data
 * lines from BOARD_ACCESS after the rise until the fall; a write is taken as
 * PHI2 falls. Every card is clocked at each fall. A card can hold RDY low.
 *
 * WHAT IT CHECKS, as it happens. Each is a rule the pin code must keep:
 *
 *   FIGHT     the Teensy drives the data pins while U5 drives them too: only
 *             with the bus's RWB driven low may the data pins be outputs
 *   HIGH      the address, RWB or SYNC changes while PHI2 is high
 *   SETUP     ... or less than BOARD_SETUP before PHI2 rises
 *   HOLD      ... or less than BOARD_HOLD after PHI2 falls (write data too)
 *   WRITE     a write's byte isn't on the bus as PHI2 falls, or changes while
 *             PHI2 is high
 *   LATCH     a read's byte is taken while PHI2 is low, or before the card has
 *             had BOARD_ACCESS to drive it
 *   RESB      a line is driven before RESB is driven low, PHI2 runs with RESB
 *             floating, or the first cycle runs with RESB high
 *   FLOAT     PHI2 runs with a bus line floating
 *   IDLE      a period no cycle claimed shows anything but the idle bus
 *             ($FFFF, RWB high, SYNC low): a card would see an access no cycle
 *             made, or one access twice
 *   CLAIM     a period an external cycle claimed doesn't show its access
 *   RDY       RDY was low as PHI2 fell, and the next period isn't the same
 *             access (the CPU must hold it)
 *   PERIOD    the core's cycles and PHI2's periods disagree: a cycle shares a
 *             period, a gap isn't a traced move, a cycle runs while PHI2 is
 *             stopped or further than BUS_LEAD ahead, or PHI2 stops with
 *             periods to spare
 *   MOVE      a cycle moved when it needn't have, or further than it needed
 *   PHI2      PHI2 started while running, stopped while high, or its pin
 *             wasn't driven low while stopped
 */
#ifndef _DEV_BOARD_H
#define _DEV_BOARD_H

#include <stdint.h>
#include <string>
#include <vector>

#include "../../lib/bus/mac/bus_hw_mac.h"
#include "../cards/TestCard.h"

// The model's own figures, in CPU clocks (1.67 ns). Stand-ins for the data
// sheets' until the scope gives the real ones; they test the schedule's order.
#define BOARD_SETUP  30u    // address, RWB, SYNC steady before PHI2 rises (50 ns)
#define BOARD_HOLD   12u    // address, RWB, SYNC and write data held after PHI2 falls (20 ns)
#define BOARD_ACCESS 200u   // a card's byte on the bus after PHI2 rises (333 ns)

enum BoardRule : uint8_t {
  RULE_FIGHT, RULE_HIGH, RULE_SETUP, RULE_HOLD, RULE_WRITE, RULE_LATCH, RULE_RESB, RULE_FLOAT,
  RULE_IDLE, RULE_CLAIM, RULE_RDY, RULE_PERIOD, RULE_MOVE, RULE_PHI2, RULE_COUNT
};

// The COB Memory Card: RAM at $0000-$7FFF and ROM at $A000-$FFFF, each
// answering only with PHI2 high.
struct MemoryCard {
  bool ramOn = true;
  bool romOn = true;
  uint8_t ram[0x8000];
  uint8_t rom[0x8000];      // an image for $8000-$FFFF, as the ROM files are
};

class DevBoard : public BusHardware {
  public:
    DevBoard();

    // The far side of the bus.
    TestCard *slots[8] = {};         // IO 1 to IO 8
    MemoryCard *memory = nullptr;
    uint32_t frequency = 1000000;    // for the cards' tick()
    bool pullIrq = false;            // IRQB and NMIB pulled low by the test
    bool pullNmi = false;
    int rdyWindow = -1;              // an access to this I/O window (0 = IO 1)...
    uint32_t rdyPeriods = 0;         // ...holds RDY low for this many periods
    // Called at every fall, after the cards are clocked, with the period that
    // ended: for tests that pull lines at a given moment.
    void (*onFall)(DevBoard &board, uint64_t period) = nullptr;

    // Costs, in CPU clocks, at or above what the DEV Board's Teensy measured
    // (pinbench, 2026-12-07): a register access, and the pin code's own work
    // for each change of the bus. A put that changes nothing measured 58, one
    // that changes every address line about 85, a write about 100: the model
    // charges 60 + 4 x 8, and 8 more for a turn of the data pins.
    uint32_t costWrite = 8, costRead = 13, costNow = 1;
    uint32_t costPinCode = 60;
    uint32_t costCycle = 100;        // the core and the stand-ins, a cycle...
    uint32_t jitterCycle = 0;        // ...plus up to this, at random
    // Lateness, at random, from a seed: a batch woken up to `entry` late, each
    // register access up to `access` late, and an internal cycle's PSRAM miss
    // (`psram` clocks) once in `psramOneIn` (0: never).
    void lateness(uint32_t seed, uint32_t entry, uint32_t access, uint32_t psramOneIn, uint32_t psram = 1200);
    // Or one delay, at one place the Teensy can be late: the points are
    // counted, each batch's start and each internal cycle one.
    uint64_t points = 0;
    uint64_t latePoint = UINT64_MAX;
    uint32_t lateClocks = 0;

    // The harness: power the cards on, and wake a batch at t (plus lateness).
    void powerOn();
    void wakeAt(uint32_t t);
    uint64_t time() const { return T; }
    void advance(uint64_t clocks);

    // What happened.
    uint64_t periods = 0;            // PHI2 periods made (rises)
    uint64_t accesses = 0;           // periods with a new access a card saw
    uint64_t continued = 0;          // periods a held access went on
    uint64_t cyclesTraced = 0, movesTraced = 0, stops = 0;
    uint64_t movesStop = 0;          // of movesTraced, idle periods PHI2 ran before a stop too late for its period
    uint64_t faults[RULE_COUNT] = {};
    std::vector<std::string> messages;  // the first few faults, in words
    uint64_t totalFaults() const;
    std::string report() const;
    static const char *ruleName(BoardRule rule);

    // BusHardware
    uint32_t now() override;
    void waitUntil(uint32_t t) override;
    void writeDR(uint8_t port, uint32_t value) override;
    void writeGDIR(uint8_t port, uint32_t value) override;
    uint32_t readPSR(uint8_t port) override;
    void phi2Start(uint32_t period, uint32_t at) override;
    void phi2Stop() override;
    void nmiEdgeInit() override { nmiLatching = true; nmiLatched = false; }
    bool nmiEdge() override;
    bool phi2High() override { step(0); return high; }
    void traceCycle(uint32_t period, bool external) override;
    void traceClaim(uint32_t period, uint16_t address, uint8_t ctrl, uint8_t data) override;
    void traceMove(uint32_t from, uint32_t to, uint8_t why) override;
    void traceStop(uint32_t period) override;
    void spendCycle() override;
    void spendPinCode() override { step(costPinCode); }

  private:
    uint64_t T = 0;
    uint32_t dr[4] = {}, gdir[4] = {};

    // PHI2
    bool running = false, high = false;
    uint32_t P = 600;
    uint64_t segAt = 0;              // when this run's first period began
    uint64_t segBase = 0;            // its number
    uint64_t nextEdge = 0;
    uint64_t lastFall = 0, lastRise = 0;
    bool fallen = false;             // PHI2 has fallen at least once

    // The bus as the cards saw it at the last rise.
    struct Access {
      bool valid = false;            // a card or the Memory Card answers
      uint16_t address = 0xFFFF;
      bool read = true, sync = false, resb = false;
      int window = -1;               // I/O window, or -1
      bool ram = false, rom = false;
      uint8_t data = 0xFF;           // the byte driven on a read
    } now_;
    int curClaimData = -1;           // the byte claimed for this period's write
    bool writeDataChanged = false;
    uint32_t holdLeft = 0;           // RDY low until this many more falls
    bool rdyLowAtFall = false;       // the last fall saw RDY low
    uint64_t lastBusChange = 0;      // address, RWB or SYNC
    bool lastWasWrite = false;
    bool resbSeenLow = false;
    int irq = 0;
    bool nmiLatching = false, nmiLatched = false, nmiWasLow = false;
    void watchNmi();

    // What the pin code meant.
    struct Claim { uint64_t period; uint16_t address; uint8_t ctrl; uint8_t data; };
    std::vector<Claim> claims;
    uint64_t lastCycle = UINT64_MAX;
    uint64_t lastClaim = UINT64_MAX;
    uint64_t movesSinceCycle = 0;
    bool lastTracedExternal = false;
    bool firstCycleChecked = false;

    // Lateness
    uint64_t rng = 0;
    uint32_t lateEntry = 0, lateAccess = 0, psramOneIn = 0, psramCost = 1200;
    uint32_t random(uint32_t below);

    uint64_t full(uint32_t t) const { return T + (uint64_t)(int64_t)(int32_t)(t - (uint32_t)T); }
    uint64_t startOf(uint64_t period) const { return segAt + (period - segBase) * P; }
    uint64_t periodNow() const;      // the period whose low or high half is now
    void step(uint64_t clocks);
    void rise();
    void fall();
    void fault(BoardRule rule, const char *what, ...);

    // Lines as the bus sees them: -1 floating, 0 low, 1 high.
    int line(int teensyPin) const;
    int address() const;             // -1 if any address line floats
    int dataDriven() const;          // the Teensy's byte on the bus, or -1
    bool teensyDrivesData() const;
    void busChanged(uint32_t oldDr[4], uint32_t oldGdir[4]);
};

#endif
