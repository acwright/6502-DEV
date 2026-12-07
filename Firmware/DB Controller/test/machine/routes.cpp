// The router: every address, read and written, under every combination of the
// switches, with and without a cart, goes where DEV.md's address map says.
// And the lines: RDY holds only an external cycle, IRQB and NMIB from the bus
// reach the core, and RESB reaches the bus.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../../lib/machine/machine.h"
#include "../../lib/hal/hal.h"
#include "../../lib/hal/mac/hal_mac.h"

static long failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { if (failures++ < 20) { printf("FAIL: " __VA_ARGS__); printf("\n"); } } } while (0)

// Counts what reaches the bus.
class RecordingBus : public ExternalBus {
  public:
    long accesses = 0, idles = 0;
    uint16_t lastAddress = 0;
    uint8_t lastCtrl = 0, lastData = 0;
    uint8_t readValue = 0xA5;
    uint8_t heldLines = W65C02_IRQB | W65C02_NMIB | W65C02_RDY;
    uint8_t access(uint16_t address, uint8_t data, uint8_t ctrl) override {
      accesses++; lastAddress = address; lastCtrl = ctrl; lastData = data; return readValue;
    }
    void idle(uint8_t ctrl) override { idles++; lastCtrl = ctrl; }
    uint8_t lines() override { return heldLines; }
};

enum Where { BUS, RAM, ROM, CART, CARD };

// DEV.md, "The address map", written out again here rather than taken from the
// router.
static Where expected(uint16_t a, const MachineConfig &c, bool cart, int &slot) {
  slot = -1;
  if (a < 0x8000) return c.ram ? RAM : BUS;
  if (a < 0xA000) {
    slot = (a - 0x8000) / 0x400;            // IO 1 is 0
    bool in[8] = { c.ramCard, c.ramCard, c.rtc, c.storage, c.serial, c.gpio, false, false };
    return in[slot] ? CARD : BUS;
  }
  if (a >= 0xC000 && cart) return CART;
  return c.rom ? ROM : BUS;
}

static void walk(Machine &m, RecordingBus &bus, const MachineConfig &c, bool cart) {
  for (uint32_t a = 0; a < 0x10000; a++) {
    int slot;
    Where where = expected((uint16_t)a, c, cart, slot);
    Route route = m.routeOf((uint16_t)a);
    Where got = route == ROUTE_BUS ? BUS : route == ROUTE_RAM ? RAM : route == ROUTE_ROM ? ROM
              : route == ROUTE_CART ? CART : CARD;
    CHECK(got == where, "route of $%04X is %d, not %d", a, got, where);
    if (where == CARD) CHECK(route == ROUTE_SLOT + slot, "$%04X goes to slot %d, not %d", a, route - ROUTE_SLOT, slot);

    for (int write = 0; write < 2; write++) {
      long accesses = bus.accesses, idles = bus.idles;
      uint8_t before = 0;
      if (where == RAM) before = m.ram[a];
      if (where == ROM) before = m.rom[a - 0x8000];
      m.pins.addr = (uint16_t)a;
      m.pins.data = 0x5A;
      m.pins.ctrl = (uint8_t)(write ? 0 : W65C02_RWB);
      m.cycle();
      if (where == BUS) {
        CHECK(bus.accesses == accesses + 1 && bus.idles == idles, "$%04X %s: not on the bus", a, write ? "write" : "read");
        CHECK(bus.lastAddress == a, "$%04X: the bus saw $%04X", a, bus.lastAddress);
        CHECK(((bus.lastCtrl & W65C02_RWB) != 0) == !write, "$%04X: RWB wrong on the bus", a);
        if (write) CHECK(bus.lastData == 0x5A, "$%04X: the bus got $%02X", a, bus.lastData);
      } else {
        CHECK(bus.accesses == accesses && bus.idles == idles + 1, "$%04X %s: reached the bus", a, write ? "write" : "read");
      }
      if (where == RAM && write) { CHECK(m.ram[a] == 0x5A, "$%04X: RAM not written", a); m.ram[a] = before; }
      if (where == ROM) CHECK(m.rom[a - 0x8000] == before, "$%04X: ROM written", a);
    }
  }
}

int main() {
  char sd[] = "/tmp/devcontroller-routes-XXXXXX";
  if (!mkdtemp(sd)) { perror("mkdtemp"); return 1; }
  hal_mac_set_sd(sd);
  hal_mac_fix_clock(1765000000u);

  // A flat 32 KB cart, to switch in.
  char path[256];
  snprintf(path, sizeof(path), "%s/Flat.crt", sd);
  FILE *f = fopen(path, "wb");
  for (int i = 0; i < 0x8000; i++) fputc(0xEA, f);
  fclose(f);

  Machine *m = new Machine();
  if (!m->begin()) { printf("FAIL: begin\n"); return 1; }
  RecordingBus bus;
  m->setBus(&bus);
  m->powerOn(1765000000u);

  for (int cart = 0; cart < 2; cart++) {
    if (cart) CHECK(m->loadCart("/Flat.crt") == CART_OK, "the cart didn't load");
    for (int bits = 0; bits < 128; bits++) {
      MachineConfig c;
      c.ram = bits & 1; c.rom = bits & 2; c.ramCard = bits & 4; c.rtc = bits & 8;
      c.storage = bits & 16; c.serial = bits & 32; c.gpio = bits & 64;
      m->configure(c);
      walk(*m, bus, c, cart);
    }
  }
  m->unloadCart();
  MachineConfig all;
  m->configure(all);
  printf("routes: 256 configurations, every address read and written\n");

  // RDY low holds an external cycle, and only an external one: a program
  // that reads IO 8 (the bus) from RAM.
  bus.heldLines = W65C02_IRQB | W65C02_NMIB | W65C02_RDY;
  memset(m->ram, 0xEA, sizeof(m->ram));               // NOPs
  m->rom[0x7FFC] = 0x00; m->rom[0x7FFD] = 0x02;       // reset to $0200
  // LDA $9C00 at $0200, then NOPs
  m->ram[0x200] = 0xAD; m->ram[0x201] = 0x00; m->ram[0x202] = 0x9C;
  m->reset(2);
  for (int i = 0; i < 12 && !(m->pins.addr == 0x0200 && (m->pins.ctrl & W65C02_SYNC)); i++) m->cycle();
  CHECK(m->pins.addr == 0x0200, "the reset didn't reach $0200 (at $%04X)", m->pins.addr);
  bus.heldLines = W65C02_IRQB | W65C02_NMIB;          // RDY low from here
  for (int i = 0; i < 3; i++) m->cycle();             // opcode, two operands: internal, not held
  CHECK(m->pins.addr == 0x9C00, "RDY held an internal cycle (at $%04X)", m->pins.addr);
  long seen = bus.accesses;
  for (int i = 0; i < 5; i++) m->cycle();
  CHECK(m->pins.addr == 0x9C00 && bus.accesses == seen + 5, "RDY low didn't hold the external read");
  bus.heldLines = W65C02_IRQB | W65C02_NMIB | W65C02_RDY;
  m->cycle();
  CHECK(m->pins.addr == 0x0203, "the read didn't finish when RDY rose (at $%04X)", m->pins.addr);

  // IRQB from the bus is taken (I is clear after CLI at $0203).
  m->ram[0x203] = 0x58;                               // CLI
  m->ram[0x0300] = 0xEA;
  m->rom[0x7FFE] = 0x00; m->rom[0x7FFF] = 0x03;       // IRQ to $0300
  bus.heldLines = W65C02_NMIB | W65C02_RDY;           // IRQB low
  bool vectored = false;
  for (int i = 0; i < 30 && !vectored; i++) { m->cycle(); vectored = (m->pins.ctrl & W65C02_VPB) == 0; }
  CHECK(vectored, "IRQB from the bus wasn't taken");

  // NMIB from the bus is taken.
  bus.heldLines = W65C02_IRQB | W65C02_NMIB | W65C02_RDY;
  m->rom[0x7FFA] = 0x00; m->rom[0x7FFB] = 0x03;
  for (int i = 0; i < 10; i++) m->cycle();
  bus.heldLines = W65C02_IRQB | W65C02_RDY;           // NMIB falls
  bool nmi = false;
  for (int i = 0; i < 30 && !nmi; i++) { m->cycle(); nmi = (m->pins.ctrl & W65C02_VPB) == 0 && m->pins.addr == 0xFFFA; }
  CHECK(nmi, "NMIB from the bus wasn't taken");
  bus.heldLines = W65C02_IRQB | W65C02_NMIB | W65C02_RDY;

  // RESB reaches the bus, low for the cycles asked, on idle cycles too.
  m->reset(5);
  int low = 0;
  for (int i = 0; i < 10; i++) { m->cycle(); if (!(bus.lastCtrl & W65C02_RESB)) low++; }
  CHECK(low == 5, "RESB was low on the bus for %d cycles, not 5", low);

  delete m;
  char rm[300];
  snprintf(rm, sizeof(rm), "rm -rf '%s'", sd);
  if (system(rm) != 0) printf("couldn't remove %s\n", sd);

  printf("machine: %ld checks, %ld failures\n", checks, failures);
  return failures ? 1 : 0;
}
