/*
 * machine.h: the AC6502 the DEV Board is, but for the cards on the real bus.
 *
 * The core, RAM, ROM, the cart, the stand-in cards and the slot table, run one
 * clock cycle at a time. Each cycle is routed by its address: internal (RAM,
 * ROM, the cart or a stand-in), or external, to the cards on the bus through
 * ExternalBus. An internal cycle still clocks the bus, as an idle cycle.
 *
 * NO HARDWARE IN THE CYCLE
 *
 * Nothing here calls the hardware layer while cycles run. What the machine
 * exchanges with the world waits in mailboxes, and loop() moves it:
 *
 *   serialIn, serialOut   the Serial Card's bytes, to and from its USB port
 *   events                keys and joystick moves for the GPIO Card
 *   service()             the Storage Card's sector requests, and the clock
 *                         chip's time to and from the RTC Card (this one does
 *                         call the hardware layer, from loop())
 *
 * So on the Teensy, no USB, SD or library code runs inside a batch of cycles,
 * and the same code runs on a desktop with no hardware layer at all.
 *
 * THE ADDRESS MAP
 *
 *   $0000-$7FFF  RAM, internal unless switched off
 *   $8000-$9FFF  eight I/O windows of 1 KB: a stand-in, or the bus
 *   $A000-$FFFF  ROM, internal unless switched off
 *   $C000-$FFFF  a loaded cart instead, always internal
 *
 * IO 1 and IO 2 are the RAM Card's two windows and are switched together. IO 7
 * and IO 8 (sound and video) are always the bus.
 */
#ifndef _MACHINE_H
#define _MACHINE_H

#include <stdint.h>

#include "../w65c02/w65c02.h"
#include "ring.h"
#include "cart/Cart.h"
#include "cards/GPIOCard.h"
#include "cards/RAMCard.h"
#include "cards/RTCCard.h"
#include "cards/SerialCard.h"
#include "cards/StorageCard.h"
#include "cards/gpio/GPIOJoystickAttachment.h"
#include "cards/gpio/GPIOKeyboardEncoderAttachment.h"
#include "cards/gpio/GPIOKeyboardMatrixAttachment.h"

#define MACHINE_RAM_SIZE   0x8000
#define MACHINE_ROM_SIZE   0x8000      // a ROM image covers $8000-$FFFF; $A000 up is seen
#define MACHINE_ROM_BASE   0x8000
#define MACHINE_ROM_SEEN   0xA000
#define MACHINE_IO_BASE    0x8000
#define MACHINE_IO_END     0x9FFF
#define MACHINE_CART_BASE  0xC000
#define MACHINE_PROGRAM    0x0800      // where a program is loaded
#define MACHINE_SLOTS      8
#define MACHINE_TRACE      64          // cycles kept for the log, a power of two

// One cycle, as the log keeps it: the address, the byte read or written, and
// RWB and SYNC (the W65C02_ bits).
struct TraceEntry {
  uint16_t address;
  uint8_t data;
  uint8_t ctrl;
};

// The I/O windows, by number from 0: IO 1 is slot 0.
enum Slot : uint8_t {
  SLOT_RAMCARD1 = 0,  // IO 1, $8000
  SLOT_RAMCARD2 = 1,  // IO 2, $8400
  SLOT_RTC      = 2,  // IO 3, $8800
  SLOT_STORAGE  = 3,  // IO 4, $8C00
  SLOT_SERIAL   = 4,  // IO 5, $9000
  SLOT_GPIO     = 5,  // IO 6, $9400
  SLOT_SOUND    = 6,  // IO 7, $9800: always the bus
  SLOT_VIDEO    = 7   // IO 8, $9C00: always the bus
};

// Where a cycle goes.
enum Route : uint8_t {
  ROUTE_BUS = 0,
  ROUTE_RAM,
  ROUTE_ROM,
  ROUTE_CART,
  ROUTE_SLOT   // + the slot number
};

// What is switched on. The defaults are the DEV as shipped: everything
// internal that can be.
struct MachineConfig {
  bool ram = true;        // RAM internal; off, the bus (the COB Memory Card)
  bool rom = true;        // ROM internal; off, the bus
  bool ramCard = true;    // IO 1 and IO 2
  bool rtc = true;        // IO 3
  bool storage = true;    // IO 4
  bool serial = true;     // IO 5
  bool gpio = true;       // IO 6
};

// The cards on the real bus, as the machine sees them. Each cycle is exactly
// one call of access() or idle(), then lines(). ctrl holds the cycle's RWB,
// SYNC and RESB as levels, with the W65C02_ bits.
class ExternalBus {
  public:
    virtual ~ExternalBus() = default;

    // An external cycle. On a read (RWB high) it returns the byte the bus
    // gave; on a write, data is the byte written, and what it returns is not
    // used.
    virtual uint8_t access(uint16_t address, uint8_t data, uint8_t ctrl) = 0;
    // An internal cycle: the bus is idle, but PHI2 and RESB are still there.
    virtual void idle(uint8_t ctrl) = 0;
    // IRQB, NMIB and RDY as the bus holds them at the end of the cycle, as
    // W65C02_ bits: set is high.
    virtual uint8_t lines() = 0;
};

// The bus with nothing on it: reads $FF, never pulls a line.
class EmptyBus : public ExternalBus {
  public:
    uint8_t access(uint16_t, uint8_t, uint8_t) override { return 0xFF; }
    void idle(uint8_t) override {}
    uint8_t lines() override { return W65C02_IRQB | W65C02_NMIB | W65C02_RDY; }
};

// A key or a joystick, for the GPIO Card.
struct InputEvent {
  uint8_t kind;   // INPUT_KEY_DOWN, INPUT_KEY_UP, INPUT_JOYSTICK
  uint8_t value;  // a USB HID keycode, or the joystick's buttons (bit 0 A ... bit 7 right)
};
enum : uint8_t { INPUT_KEY_DOWN, INPUT_KEY_UP, INPUT_JOYSTICK };
typedef Ring<InputEvent, 64> InputRing;

class Machine {
  public:
    Machine();
    ~Machine();
    Machine(const Machine &) = delete;
    Machine &operator=(const Machine &) = delete;

    // Once, at start-up: the RAM Card's memory, from PSRAM when there is
    // some. False if neither PSRAM nor the heap could give it.
    bool begin();

    // Power-on: RAM, the RAM Card and every card cleared, the RTC Card on the
    // clock chip's time, and RESB held low, as on a cold start.
    void powerOn(uint32_t unixSeconds);
    // The reset button: RESB low for `cycles` cycles, then the reset sequence.
    // Every card is reset; memory, the RAM Card and the RTC's time are kept.
    void reset(uint32_t cycles = 2);

    // Runs one clock cycle, through the ExternalBus set by setBus().
    void cycle();

    // The same cycle in two halves, for a bus that answers later: the pins,
    // which may end a batch with an external cycle half done. Before the
    // cycle: where it goes, and its RWB, SYNC and RESB as cycle() would give
    // them to the bus. endCycle() then ends it with the bus's byte (read on an
    // external read; ignored otherwise) and IRQB, NMIB and RDY as the bus held
    // them (RDY counts only on an external cycle). The ExternalBus is not used.
    bool cycleExternal() const { return routes[pins.addr >> 8] == ROUTE_BUS; }
    uint8_t cycleCtrl() const {
      return (uint8_t)((pins.ctrl & (W65C02_RWB | W65C02_SYNC)) | (resetHold ? 0 : W65C02_RESB));
    }
    void endCycle(uint8_t busData, uint8_t busLines);
    // Runs `count` clock cycles, taking the input events first.
    void run(uint32_t count);
    // The input events, from their ring to the GPIO Card: run() does it, and
    // the pins' batches do it as they start.
    void takeEvents();

    // loop()'s share: the Storage Card's request, and the clock chip's time,
    // in and out. Calls the hardware layer.
    void service();

    // The switches. A change takes effect at the next cycle.
    const MachineConfig &config() const { return cfg; }
    void configure(const MachineConfig &config);

    // Where a cycle at this address goes now.
    Route routeOf(uint16_t address) const { return (Route)routes[address >> 8]; }

    // Loading. Each stops nothing and resets nothing, as before: the caller
    // decides. ROM and program loads return false on a missing or empty file.
    bool loadROM(const char *path);
    bool loadProgram(const char *path);
    CartStatus loadCart(const char *path);   // saves the old cart's data first
    void unloadCart();                       // saves the cart's data first
    bool cartLoaded() const { return hasCart; }

    void setBus(ExternalBus *bus) { this->bus = bus ? bus : &emptyBus; }
    void setFrequency(uint32_t hertz) { frequency = hertz; }
    uint32_t getFrequency() const { return frequency; }

    // The mailboxes (see the top of this file).
    SerialRing serialIn;
    SerialRing serialOut;
    InputRing events;

    // Inside, for the commands, the tests and the stand-ins' loop() side.
    w65c02_t cpu;
    w65c02_pins_t pins;
    uint64_t cycles = 0;
    uint8_t ram[MACHINE_RAM_SIZE];
    uint8_t rom[MACHINE_ROM_SIZE];
    Cart cart;
    RAMCard ramCard1, ramCard2;
    RTCCard rtc;
    StorageCard storage;
    SerialCard serial;
    GPIOCard gpio;
    TraceEntry trace[MACHINE_TRACE];  // the last cycles; the newest is trace[(traceNext - 1) % MACHINE_TRACE]
    uint32_t traceNext = 0;
    uint8_t *ramCardMemory = nullptr;
    uint16_t ramCardBanks = 0;       // per window: RC_BANKS_PSRAM or RC_BANKS_SMALL

  private:
    MachineConfig cfg;
    uint8_t routes[256];
    bool hasCart = false;
    uint32_t resetHold = 0;
    uint32_t frequency = 1000000;
    ExternalBus *bus;
    EmptyBus emptyBus;
    IO *slotCard[MACHINE_SLOTS];

    GPIOKeyboardMatrixAttachment keyboardMatrix{10};
    GPIOKeyboardEncoderAttachment keyboardEncoder{20};
    GPIOJoystickAttachment joystickA{true, 100};
    GPIOJoystickAttachment joystickB{false, 100};

    void buildRoutes();
    void resetCards();
    void serviceStorage();
};

#endif
