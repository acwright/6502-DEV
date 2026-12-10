// The pin code (lib/bus) against the model of the DEV Board (devsim/board),
// with cards on the bus. Every program runs twice: through the pins, and
// straight through the machine with the same cards and no pins at all (the
// reference). The core must end in the same state, the cards must have seen the
// same accesses, and the model must have found no rule broken.
//
// Lateness is put in where the Teensy can be late: a batch's interrupt (up to
// 400 clocks; 240 was measured on a Teensy), every register access (up to 4
// more; writes were measured at 2 to 4), and an internal cycle's PSRAM miss
// (1,200). The core and the stand-ins take 100 to 160 clocks a cycle. Then a sweep puts one delay at each of
// those places in turn.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "../../lib/bus/BusRunner.h"
#include "../../lib/hal/mac/hal_mac.h"
#include "../../lib/machine/machine.h"
#include "../../devsim/board/DevBoard.h"
#include "../../devsim/board/IOCard.h"
#include "../../devsim/cards/SID.h"

static long failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { if (failures++ < 30) { printf("FAIL: " __VA_ARGS__); printf("\n"); } } } while (0)

//
// Cards
//

// 1 KB of RAM that counts what it sees.
class RegisterCard : public TestCard {
  public:
    uint8_t mem[1024] = {};
    long reads = 0, writes = 0;
    uint8_t read(uint16_t a) override { reads++; return mem[a]; }
    void write(uint16_t a, uint8_t v) override { writes++; mem[a] = v; }
    uint8_t tick(uint32_t) override { return 0; }
    void reset(bool) override {}
};

// The reference: the same cards and Memory Card, one call a cycle, no pins.
// RDY is held for an access to rdyWindow as the model holds it; NMIB is pulled
// at the cycles nmiAt() gives.
class DirectBus : public ExternalBus {
  public:
    TestCard *slots[8] = {};
    MemoryCard *memory = nullptr;
    int rdyWindow = -1;
    uint32_t rdyPeriods = 0;
    bool (*nmiAt)(uint64_t cycle) = nullptr;
    uint64_t cycle = 0;

    uint8_t access(uint16_t a, uint8_t data, uint8_t ctrl) override {
      resb(ctrl);
      const bool read = (ctrl & W65C02_RWB) != 0;
      const bool repeat = holding && a == lastAddress;
      uint8_t value = 0xFF;
      if (repeat) {
        value = lastValue;
      } else if (a >= 0x8000 && a <= 0x9FFF) {
        const int w = (a - 0x8000) >> 10;
        if (slots[w]) {
          if (read) value = slots[w]->read(a & 0x3FF);
          if (w == rdyWindow) holdLeft = rdyPeriods;
        }
      } else if (memory && a < 0x8000 && memory->ramOn) {
        if (read) value = memory->ram[a];
      } else if (memory && a >= 0xA000 && memory->romOn && read) {
        value = memory->rom[a - 0x8000];
      }
      rdyLow = holdLeft > 0;
      if (holdLeft) holdLeft--;
      // A write is taken when the access ends.
      if (!read && !rdyLow) {
        if (a >= 0x8000 && a <= 0x9FFF) { if (slots[(a - 0x8000) >> 10]) slots[(a - 0x8000) >> 10]->write(a & 0x3FF, data); }
        else if (memory && a < 0x8000 && memory->ramOn) memory->ram[a] = data;
      }
      holding = rdyLow;
      lastAddress = a;
      lastValue = value;
      clock();
      return value;
    }
    void idle(uint8_t ctrl) override { resb(ctrl); rdyLow = false; holding = false; clock(); }
    uint8_t lines() override {
      return (uint8_t)((irq ? 0 : W65C02_IRQB) | (nmi ? 0 : W65C02_NMIB) | (rdyLow ? 0 : W65C02_RDY));
    }

  private:
    bool irq = false, nmi = false, rdyLow = false, holding = false, inReset = true;
    void resb(uint8_t ctrl) {
      const bool low = (ctrl & W65C02_RESB) == 0;
      if (low && !inReset) for (TestCard *c : slots) if (c) c->reset(false);
      inReset = low;
    }
    uint32_t holdLeft = 0;
    uint16_t lastAddress = 0;
    uint8_t lastValue = 0;
    void clock() {
      int pulled = 0;
      for (TestCard *c : slots) if (c) pulled |= c->tick(1000000);
      irq = (pulled & 0x80) != 0;
      nmi = nmiAt && nmiAt(cycle);
      cycle++;
    }
};

//
// A program, and the machine and cards it runs on
//

struct Program {
  const char *name;
  MachineConfig config;
  bool memoryCard = false;      // the COB Memory Card on the bus (RAM off)
  bool via = false;             // the GPIO Card's 65C22 at IO 6, a real card
  bool registers = false;       // a RegisterCard at IO 7
  bool sid = false;             // or the SID test card there
  int rdyWindow = -1;
  uint32_t rdyPeriods = 0;
  bool (*nmiAt)(uint64_t) = nullptr;
  void (*load)(uint8_t *ram, uint8_t *rom);   // 64 KB of RAM as the program sees it, and the ROM image
};

struct State {
  w65c02_t cpu;
  uint8_t ram[0x8000];
  uint8_t cardRam[1024];
  long cardReads, cardWrites;
  uint64_t cycles;
};

static bool sameState(const State &a, const State &b, const char *what) {
  bool same = true;
  if (a.cpu.pc != b.cpu.pc || a.cpu.a != b.cpu.a || a.cpu.x != b.cpu.x || a.cpu.y != b.cpu.y || a.cpu.s != b.cpu.s ||
      a.cpu.p != b.cpu.p) {
    printf("FAIL: %s: registers PC %04X A %02X X %02X Y %02X S %02X P %02X, the reference's PC %04X A %02X X %02X Y %02X S %02X P %02X\n",
           what, a.cpu.pc, a.cpu.a, a.cpu.x, a.cpu.y, a.cpu.s, a.cpu.p, b.cpu.pc, b.cpu.a, b.cpu.x, b.cpu.y, b.cpu.s, b.cpu.p);
    same = false;
  }
  if (memcmp(a.ram, b.ram, sizeof(a.ram)) != 0) {
    for (int i = 0; i < 0x8000; i++) if (a.ram[i] != b.ram[i]) { printf("FAIL: %s: RAM $%04X is $%02X, the reference's $%02X\n", what, i, a.ram[i], b.ram[i]); break; }
    same = false;
  }
  if (memcmp(a.cardRam, b.cardRam, sizeof(a.cardRam)) != 0 || a.cardReads != b.cardReads || a.cardWrites != b.cardWrites) {
    printf("FAIL: %s: the card saw %ld reads and %ld writes, the reference's %ld and %ld%s\n", what, a.cardReads,
           a.cardWrites, b.cardReads, b.cardWrites, memcmp(a.cardRam, b.cardRam, sizeof(a.cardRam)) ? ", and its RAM differs" : "");
    same = false;
  }
  if (a.cycles != b.cycles) { printf("FAIL: %s: %llu cycles, the reference's %llu\n", what, (unsigned long long)a.cycles, (unsigned long long)b.cycles); same = false; }
  checks++;
  if (!same) failures++;
  return same;
}

// The parts shared by both runs.
struct Bench {
  Machine *m;
  MemoryCard memory;
  RegisterCard registers;
  GPIOCard gpio;
  IOCard via{gpio};
  SID sid;
  const Program &p;

  explicit Bench(const Program &program) : p(program) {
    m = new Machine();
    m->begin();
    m->configure(p.config);
    m->powerOn(0);
    gpio.reset();
    memset(memory.ram, 0, sizeof(memory.ram));
    memset(memory.rom, 0xFF, sizeof(memory.rom));
    static uint8_t ram[0x10000];
    memset(ram, 0, sizeof(ram));
    p.load(ram, m->rom);
    memcpy(p.memoryCard ? memory.ram : m->ram, ram, 0x8000);
    memcpy(memory.rom, m->rom, sizeof(memory.rom));
    memory.ramOn = p.memoryCard && !p.config.ram;
    memory.romOn = p.memoryCard && !p.config.rom;
  }
  ~Bench() { delete m; }

  void fit(TestCard **slots) {
    if (p.via) slots[SLOT_GPIO] = &via;
    if (p.registers) slots[SLOT_SOUND] = &registers;
    if (p.sid) slots[SLOT_SOUND] = &sid;
  }

  State state() const {
    State s;
    s.cpu = m->cpu;
    memcpy(s.ram, p.memoryCard ? memory.ram : m->ram, sizeof(s.ram));
    memcpy(s.cardRam, registers.mem, sizeof(s.cardRam));
    s.cardReads = registers.reads;
    s.cardWrites = registers.writes;
    s.cycles = m->cycles;
    return s;
  }
};

static State reference(const Program &p, uint64_t cycles, uint64_t resetAt = 0, uint32_t hold = 0) {
  Bench bench(p);
  DirectBus bus;
  bench.fit(bus.slots);
  bus.memory = p.memoryCard ? &bench.memory : nullptr;
  bus.rdyWindow = p.rdyWindow;
  bus.rdyPeriods = p.rdyPeriods;
  bus.nmiAt = p.nmiAt;
  bench.m->setBus(&bus);
  if (resetAt) {
    bench.m->run((uint32_t)resetAt);
    bench.m->reset(hold);
    cycles -= resetAt;
  }
  bench.m->run((uint32_t)cycles);
  return bench.state();
}

// The pins' run: the harness wakes each batch when it asks, as the PIT would.
struct PinRun {
  Bench bench;
  DevBoard board;
  BusRunner runner;
  uint64_t longestBatch = 0;

  explicit PinRun(const Program &p) : bench(p), runner(*bench.m) {
    busUseHardware(&board);
    bench.fit(board.slots);
    board.memory = p.memoryCard ? &bench.memory : nullptr;
    board.rdyWindow = p.rdyWindow;
    board.rdyPeriods = p.rdyPeriods;
    runner.begin();
    board.powerOn();
  }

  // Runs until the runner has stopped; `stopAfter` batches in, asks it to.
  void go(int stopAfter = -1) {
    uint32_t wake = busNow();
    for (int n = 0; !runner.stopped(); n++) {
      if (n == stopAfter) runner.stop();
      board.wakeAt(wake);
      const uint64_t t = board.time();
      wake = runner.batch();
      if (board.time() - t > longestBatch) longestBatch = board.time() - t;
    }
  }
  void run(uint64_t cycles, bool instruction = false) {
    runner.run(cycles, instruction);
    go();
  }

  bool clean(const char *what) {
    checks++;
    const bool ok = board.totalFaults() == 0 && runner.lateIdles == 0 && runner.lateLatches == 0 &&
                    runner.moves == board.movesTraced && board.cyclesTraced == runner.cyclesRun;
    if (!ok) {
      failures++;
      printf("FAIL: %s: the model found faults (late idles %llu, late bytes %llu, moves %llu/%llu, cycles %llu/%llu)\n%s",
             what, (unsigned long long)runner.lateIdles, (unsigned long long)runner.lateLatches,
             (unsigned long long)runner.moves, (unsigned long long)board.movesTraced, (unsigned long long)runner.cyclesRun,
             (unsigned long long)board.cyclesTraced, board.report().c_str());
    }
    // No batch keeps loop() out for long: BUS_BATCH_MAX, and the cycle it ends on.
    checks++;
    if (longestBatch > BUS_BATCH_MAX + 5000) {
      failures++;
      printf("FAIL: %s: a batch held the CPU for %llu clocks\n", what, (unsigned long long)longestBatch);
      return false;
    }
    return ok;
  }
};

static void nmiOnFall(DevBoard &board, uint64_t period) {
  board.pullNmi = (period % 10000) >= 5000 && (period % 10000) < 5003;
}
static bool nmiAtCycle(uint64_t cycle) { return (cycle % 10000) >= 5000 && (cycle % 10000) < 5003; }

//
// The programs, assembled by hand
//

static void vectors(uint8_t *rom, uint16_t reset, uint16_t nmi, uint16_t irq) {
  rom[0x7FFA] = (uint8_t)nmi; rom[0x7FFB] = (uint8_t)(nmi >> 8);
  rom[0x7FFC] = (uint8_t)reset; rom[0x7FFD] = (uint8_t)(reset >> 8);
  rom[0x7FFE] = (uint8_t)irq; rom[0x7FFF] = (uint8_t)(irq >> 8);
}

// A mix of every kind of access: table reads, zero page, read-modify-write,
// the stack, indirect, page crossing. `t` is the page of its three tables.
static void loadMix(uint8_t *ram, uint8_t *rom, uint8_t t) {
  static const uint8_t code[] = {
    0xA2, 0x00,              // $0800 LDX #0
    0xBD, 0x00, 0x00,        // $0802 LDA t+0,X
    0x45, 0x10,              //       EOR $10
    0x85, 0x10,              //       STA $10
    0xFE, 0x00, 0x00,        // $0809 INC t+1,X
    0x26, 0x11,              //       ROL $11
    0x48, 0x68,              //       PHA PLA
    0x9D, 0x00, 0x00,        // $0810 STA t+2,X
    0xB1, 0x20,              //       LDA ($20),Y
    0x7D, 0x00, 0x00,        // $0815 ADC t+2,X
    0x91, 0x20,              //       STA ($20),Y
    0xC8, 0xE8,              //       INY INX
    0xD0, 0xE4,              //       BNE $0802
    0xE6, 0x21,              //       INC $21
    0xA5, 0x21, 0x29, 0x03, 0x09, 0x0C, 0x85, 0x21,   // keep ($20) in $0C00-$0FFF
    0x4C, 0x02, 0x08,        //       JMP $0802
  };
  memcpy(ram + 0x0800, code, sizeof(code));
  ram[0x0804] = t; ram[0x080B] = (uint8_t)(t + 1); ram[0x0812] = (uint8_t)(t + 2); ram[0x0817] = (uint8_t)(t + 2);
  ram[0x20] = 0x00; ram[0x21] = 0x0C;
  for (int i = 0; i < 256; i++) ram[(t << 8) + i] = (uint8_t)(i * 7 + 3);
  vectors(rom, 0x0800, 0x0800, 0x0800);
}
static void loadMixInRam(uint8_t *ram, uint8_t *rom) { loadMix(ram, rom, 0x09); }
static void loadMixOnCard(uint8_t *ram, uint8_t *rom) { loadMix(ram, rom, 0x98); }   // IO 7

// The 65C22's timer 1, free-running, read twice 8 cycles apart, 256 times; and
// the register card at IO 7 written and read back.
static void loadTimer(uint8_t *ram, uint8_t *rom) {
  static const uint8_t code[] = {
    0xA9, 0x40, 0x8D, 0x0B, 0x94,        // $0800 LDA #$40 STA ACR: T1 free-running
    0xA9, 0xFF, 0x8D, 0x06, 0x94,        //       LDA #$FF STA T1LL
    0x8D, 0x07, 0x94, 0x8D, 0x05, 0x94,  //       STA T1LH STA T1CH: start
    0xA0, 0x00,                          // $0810 LDY #0
    0xAD, 0x04, 0x94,                    // $0812 LDA T1CL
    0xEA, 0xEA,                          //       NOP NOP
    0xAE, 0x04, 0x94,                    //       LDX T1CL: 8 cycles after
    0x99, 0x00, 0x02,                    //       STA $0200,Y
    0x8A, 0x99, 0x00, 0x03,              //       TXA STA $0300,Y
    0x99, 0x00, 0x98,                    //       STA $9800,Y
    0xB9, 0x00, 0x98, 0x99, 0x00, 0x04,  //       LDA $9800,Y STA $0400,Y
    0xC8, 0xD0, 0xE5,                    //       INY BNE $0812
    0xDB,                                //       STP
  };
  memcpy(ram + 0x0800, code, sizeof(code));
  vectors(rom, 0x0800, 0x0800, 0x0800);
}

// Timer 1's interrupt every 256 cycles, and NMIs from the bus: each counted.
static void loadInterrupts(uint8_t *ram, uint8_t *rom) {
  static const uint8_t code[] = {
    0xA9, 0x40, 0x8D, 0x0B, 0x94,        // $0800 T1 free-running
    0xA9, 0x00, 0x8D, 0x06, 0x94,        //       T1LL = $00
    0xA9, 0x01, 0x8D, 0x05, 0x94,        //       T1CH = $01: start, $0100 cycles
    0xA9, 0xC0, 0x8D, 0x0E, 0x94,        //       IER = $C0: T1
    0x58,                                //       CLI
    0xE6, 0xF2, 0x4C, 0x15, 0x08,        // $0815 INC $F2 JMP $0815
  };
  static const uint8_t nmi[] = { 0xE6, 0xF0, 0x40 };                                     // $0900 INC $F0 RTI
  static const uint8_t irq[] = { 0x48, 0xAD, 0x04, 0x94, 0xE6, 0xF1, 0x68, 0x40 };      // $0910 PHA LDA T1CL INC $F1 PLA RTI
  memcpy(ram + 0x0800, code, sizeof(code));
  memcpy(ram + 0x0900, nmi, sizeof(nmi));
  memcpy(ram + 0x0910, irq, sizeof(irq));
  vectors(rom, 0x0800, 0x0900, 0x0910);
}

// Every 65C22 register that reads back what was written, with all 256 values:
// the mismatches counted at $F0, the passes at $F1.
static void loadViaRegisters(uint8_t *ram, uint8_t *rom) {
  static const uint8_t regs[] = { 0x03, 0x02, 0x06, 0x07, 0x0C };   // DDRA DDRB T1LL T1LH PCR
  uint16_t a = 0x0800;
  ram[a++] = 0xA2; ram[a++] = 0x00;                                         // LDX #0
  const uint16_t loop = a;
  for (uint8_t r : regs) {
    ram[a++] = 0x8E; ram[a++] = r; ram[a++] = 0x94;                         // STX $94rr
    ram[a++] = 0xEC; ram[a++] = r; ram[a++] = 0x94;                         // CPX $94rr
    ram[a++] = 0xF0; ram[a++] = 0x02;                                       // BEQ +2
    ram[a++] = 0xE6; ram[a++] = 0xF0;                                       // INC $F0
  }
  ram[a++] = 0xE8;                                                          // INX
  ram[a++] = 0xD0; ram[a] = (uint8_t)(loop - (a + 1)); a++;                 // BNE loop
  ram[a++] = 0xE6; ram[a++] = 0xF1;                                         // INC $F1
  ram[a++] = 0x4C; ram[a++] = 0x00; ram[a++] = 0x08;                        // JMP $0800
  vectors(rom, 0x0800, 0x0800, 0x0800);
}

// The SID: registers 0-24 written, then voice 3 a sawtooth, its OSC3 read 256
// times into $0200.
static void loadSid(uint8_t *ram, uint8_t *rom) {
  static const uint8_t code[] = {
    0xA2, 0x00, 0x8A, 0x9D, 0x00, 0x98, 0xE8, 0xE0, 0x19, 0xD0, 0xF7,   // $0800 registers 0-24 = their number
    0xA9, 0xFF, 0x8D, 0x0E, 0x98, 0x8D, 0x0F, 0x98,                     //       voice 3 at full frequency
    0xA9, 0x20, 0x8D, 0x12, 0x98,                                       //       sawtooth
    0xA0, 0x00, 0xAD, 0x1B, 0x98, 0x99, 0x00, 0x02, 0xC8, 0xD0, 0xF7,   // $0818 OSC3 into $0200,Y
    0xDB,                                                               //       STP
  };
  memcpy(ram + 0x0800, code, sizeof(code));
  vectors(rom, 0x0800, 0x0800, 0x0800);
}

static MachineConfig configWith(bool ram, bool gpio) {
  MachineConfig c;
  c.ram = ram;
  c.gpio = gpio;
  return c;
}

//
// The tests
//

// Through the pins and straight through, with lateness as the seed says.
static void same(const Program &p, uint64_t cycles, uint32_t seed, uint32_t entry, uint32_t access, uint32_t psram,
                 uint32_t hertz = 1000000) {
  char what[200];
  if (hertz == 1000000) snprintf(what, sizeof(what), "%s, seed %u", p.name, seed);
  else snprintf(what, sizeof(what), "%s at %u kHz, seed %u", p.name, hertz / 1000, seed);
  const State ref = reference(p, cycles);
  PinRun run(p);
  run.runner.setFrequency(hertz);
  run.board.lateness(seed, entry, access, psram);
  run.board.jitterCycle = 60;    // the core and the stand-ins: 100 to 160 clocks a cycle, inside BUS_END_MAX
  if (p.nmiAt) run.board.onFall = nmiOnFall;
  run.run(cycles);
  run.clean(what);
  sameState(run.bench.state(), ref, what);
  if (p.load == loadViaRegisters) {
    checks++;
    if (run.bench.m->ram[0xF0] != 0 || run.bench.m->ram[0xF1] == 0) {
      failures++;
      printf("FAIL: %s: %d registers read back wrong, in %d passes\n", what, run.bench.m->ram[0xF0], run.bench.m->ram[0xF1]);
    }
  }
  printf("  %-40s %8llu cycles, %7llu external, %5llu moved, %4llu yields\n", what, (unsigned long long)cycles,
         (unsigned long long)run.runner.externals, (unsigned long long)run.runner.moves, (unsigned long long)run.runner.yields);
}

static const Program MIX_RAM_OFF = { "mix, RAM off (Memory Card)", configWith(false, true), true, false, false, false, -1, 0, nullptr, loadMixInRam };
static const Program MIX_ON_CARD = { "mix, tables on a card at IO 7", configWith(true, true), false, false, true, false, -1, 0, nullptr, loadMixOnCard };
static const Program TIMER = { "65C22 timer and a card", configWith(true, false), false, true, true, false, -1, 0, nullptr, loadTimer };
static const Program TIMER_RDY = { "65C22 timer, the card holding RDY", configWith(true, false), false, true, true, false, SLOT_SOUND, 2, nullptr, loadTimer };
static const Program INTERRUPTS = { "IRQ from the 65C22, NMI from the bus", configWith(true, false), false, true, false, false, -1, 0, nmiAtCycle, loadInterrupts };
static const Program VIA_REGISTERS = { "65C22 registers, 256 values each", configWith(true, false), false, true, false, false, -1, 0, nullptr, loadViaRegisters };
static const Program SID_CARD = { "the SID: registers and OSC3", configWith(true, true), false, false, false, true, -1, 0, nullptr, loadSid };

// The 65C22 counts PHI2, so with lateness its timer sees the moves: each read
// pair, 8 cycles apart, must differ by 8 and the periods moved between them.
class MoveStamps : public TestCard {
  public:
    MoveStamps(TestCard &card, const BusRunner &runner) : card(card), runner(runner) {}
    std::vector<uint64_t> stamps;   // the runner's moves at each read of T1CL
    uint8_t read(uint16_t a) override { if (a == 4) stamps.push_back(runner.moves); return card.read(a); }
    void write(uint16_t a, uint8_t v) override { card.write(a, v); }
    uint8_t tick(uint32_t f) override { return card.tick(f); }
    void reset(bool on) override { card.reset(on); }
  private:
    TestCard &card;
    const BusRunner &runner;
};

static void timerUnderLateness(const Program &p, uint32_t seed) {
  char what[200];
  snprintf(what, sizeof(what), "%s, seed %u", p.name, seed);
  PinRun run(p);
  MoveStamps stamps(run.bench.via, run.runner);
  run.board.slots[SLOT_GPIO] = &stamps;
  run.board.lateness(seed, 400, 4, 50);
  run.board.jitterCycle = 60;
  run.run(14000);
  run.clean(what);
  const uint8_t *ram = run.bench.m->ram;
  int wrong = 0;
  checks++;
  if (stamps.stamps.size() != 512) {
    printf("FAIL: %s: timer 1 read %zu times\n", what, stamps.stamps.size());
    failures++;
    return;
  }
  for (int i = 0; i < 256; i++) {
    const uint64_t moved = stamps.stamps[2 * i + 1] - stamps.stamps[2 * i];
    const uint8_t delta = (uint8_t)(ram[0x0200 + i] - ram[0x0300 + i]);
    if (delta != 8 + moved && wrong++ < 3) printf("FAIL: %s: read pair %d differs by %u, with %llu moves between\n", what, i, delta, (unsigned long long)moved);
    if (ram[0x0400 + i] != ram[0x0300 + i] && wrong++ < 3) printf("FAIL: %s: the card gave back $%02X for $%02X\n", what, ram[0x0400 + i], ram[0x0300 + i]);
  }
  if (run.bench.registers.reads != 256 || run.bench.registers.writes != 256) {
    printf("FAIL: %s: the card saw %ld reads and %ld writes, not 256 of each\n", what, run.bench.registers.reads, run.bench.registers.writes);
    wrong++;
  }
  if (wrong) failures++;
  printf("  %-40s %8llu cycles, %7llu external, %5llu moved\n", what, (unsigned long long)run.bench.m->cycles,
         (unsigned long long)run.runner.externals, (unsigned long long)run.runner.moves);
}

static void testPrograms() {
  printf("Programs, through the pins and straight through:\n");
  same(MIX_RAM_OFF, 300000, 0, 0, 0, 0);
  same(MIX_ON_CARD, 300000, 0, 0, 0, 0);
  same(TIMER, 12000, 0, 0, 0, 0);
  same(TIMER_RDY, 14000, 0, 0, 0, 0);
  same(VIA_REGISTERS, 200000, 0, 0, 0, 0);
  same(SID_CARD, 3000, 0, 0, 0, 0);
  {
    PinRun sid(SID_CARD);
    sid.run(3000);
    checks++;
    bool right = sid.bench.sid.writes == 28;
    for (int r = 0; r < 25; r++) {
      const uint8_t want = r == 14 || r == 15 ? 0xFF : r == 18 ? 0x20 : (uint8_t)r;
      if (sid.bench.sid.registers[r] != want) right = false;
    }
    int changes = 0;
    for (int i = 1; i < 256; i++) changes += sid.bench.m->ram[0x0200 + i] != sid.bench.m->ram[0x01FF + i];
    if (!right || changes < 100) { failures++; printf("FAIL: the SID's registers aren't what was written, or OSC3 didn't move (%d changes)\n", changes); }
  }
  printf("The same, late where the Teensy can be:\n");
  for (uint32_t seed = 1; seed <= 4; seed++) {
    same(MIX_RAM_OFF, 200000, seed, 400, 4, 50);
    same(MIX_ON_CARD, 200000, seed, 400, 4, 50);
    same(VIA_REGISTERS, 100000, seed, 400, 4, 50);
    timerUnderLateness(TIMER, seed);
    timerUnderLateness(TIMER_RDY, seed);
  }
  // At 500 kHz there is time for one external cycle straight after another,
  // with no idle between: a read after a write turns the data pins round with
  // the access still on the bus. At 1 MHz the idle always goes out between.
  printf("At 500 kHz:\n");
  for (uint32_t seed = 0; seed <= 2; seed++) {
    same(MIX_RAM_OFF, 200000, seed, seed ? 400 : 0, seed ? 4 : 0, seed ? 50 : 0, 500000);
    same(MIX_ON_CARD, 200000, seed, seed ? 400 : 0, seed ? 4 : 0, seed ? 50 : 0, 500000);
  }
}

// IRQB from the 65C22 behind the pins, NMIB pulled from the bus. The core takes
// a bus line when it reaches the cycle, up to BUS_LEAD early, so the handlers
// run a few cycles off the reference's; the counts must agree.
static void testInterrupts() {
  printf("Interrupts from the cards' side:\n");
  for (uint32_t seed = 0; seed <= 2; seed++) {
    char what[100];
    snprintf(what, sizeof(what), "IRQ and NMI, seed %u", seed);
    const uint64_t cycles = 100000;
    const State ref = reference(INTERRUPTS, cycles);
    PinRun run(INTERRUPTS);
    run.board.onFall = nmiOnFall;
    if (seed) run.board.lateness(seed, 400, 4, 50);
    run.run(cycles);
    run.clean(what);
    const State got = run.bench.state();
    const int nmi = got.ram[0xF0], irq = got.ram[0xF1], refIrq = ref.ram[0xF1];
    checks++;
    if (nmi != 10 || ref.ram[0xF0] != 10 || irq < refIrq - 1 - (int)run.runner.moves / 256 || irq > refIrq + 1 || irq < 100) {
      failures++;
      printf("FAIL: %s: %d NMIs and %d IRQs; the reference %d and %d\n", what, nmi, irq, ref.ram[0xF0], refIrq);
    }
    printf("  %-40s %d NMIs, %d IRQs (the reference %d), %llu moved\n", what, nmi, irq, refIrq,
           (unsigned long long)run.runner.moves);
  }
}

// RESET pressed part way, from loop() while stopped: RESB low for its cycles
// on the bus, the cards reset as it falls, and the program starts again.
static void testReset() {
  printf("RESET part way:\n");
  const State ref = reference(TIMER, 12000, 5000, 10);
  PinRun run(TIMER);
  run.run(5000);
  run.bench.m->reset(10);
  run.run(7000);
  run.clean("RESET part way");
  if (sameState(run.bench.state(), ref, "RESET part way")) printf("  the same as the reference after 12,000 cycles\n");
}

// Run, stop and step at any cycle, against one straight run. Up to 500 kHz PHI2
// stops with the core, so the 65C22 counts the same and the program ends the
// same (the design's promise: "1 Hz to 500 kHz, Run/Stop and Step on any cycle"). At
// 1 MHz a stop decided just after a card's access is too late for that period's
// low half (on the board the core and the stand-ins end a cycle in ~390 of the
// 600 clocks), so PHI2 runs one idle period first, as RDY holding a CPU would
// look: the 65C22 counts it. There every rule must still hold, and every period
// moved must be such a stop's.
static void testRunStopStep() {
  printf("Run, stop and step:\n");
  const uint64_t N = 10000;   // the program reaches STP at about 10,800
  for (uint32_t hertz : { 500000u, 1000000u }) {
    PinRun straight(TIMER);
    straight.runner.setFrequency(hertz);
    straight.run(N);
    straight.clean("one run");
    checks++;
    if (straight.runner.moves) { failures++; printf("FAIL: one run at %u Hz moved %llu periods\n", hertz, (unsigned long long)straight.runner.moves); }
    for (uint32_t seed = 1; seed <= 3; seed++) {
      char what[100];
      snprintf(what, sizeof(what), "run, stop and step at %u Hz, seed %u", hertz, seed);
      PinRun pieces(TIMER);
      pieces.runner.setFrequency(hertz);
      uint64_t rng = seed * 0x9E3779B97F4A7C15ull, stops = 0, steps = 0, instructions = 0, interrupted = 0;
      auto rand = [&rng](uint32_t below) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng % below); };
      Machine &m = *pieces.bench.m;
      while (m.cycles < N - 3000) {
        const uint32_t r = rand(10);
        const uint64_t before = m.cycles;
        if (r < 3) {
          pieces.run(1);
          steps++;
          checks++;
          if (m.cycles != before + 1) { failures++; printf("FAIL: %s: a cycle step ran %llu cycles\n", what, (unsigned long long)(m.cycles - before)); }
        } else if (r < 6) {
          pieces.run(BUS_FOREVER, true);
          instructions++;
          checks++;
          if (!(m.pins.ctrl & W65C02_SYNC) || m.cycles == before || m.cycles > before + 8) {
            failures++;
            printf("FAIL: %s: an instruction step ran %llu cycles and stopped %s an opcode fetch\n", what,
                   (unsigned long long)(m.cycles - before), (m.pins.ctrl & W65C02_SYNC) ? "before" : "away from");
          }
        } else if (r < 8) {
          pieces.run(1 + rand(400));
        } else {
          pieces.runner.run();
          pieces.go(1 + (int)rand(20));   // stopped from loop() after a few batches
          interrupted++;
        }
        stops++;
      }
      pieces.run(N - m.cycles);
      stops++;
      pieces.clean(what);
      checks++;
      if (pieces.board.stops != stops) { failures++; printf("FAIL: %s: PHI2 stopped %llu times, not %llu\n", what, (unsigned long long)pieces.board.stops, (unsigned long long)stops); }
      if (hertz <= 500000) {
        checks++;
        if (pieces.runner.moves) { failures++; printf("FAIL: %s: %llu periods moved\n", what, (unsigned long long)pieces.runner.moves); }
        sameState(pieces.bench.state(), straight.bench.state(), what);
      } else {
        checks++;
        if (pieces.runner.moves != pieces.board.movesStop) {
          failures++;
          printf("FAIL: %s: %llu periods moved, only %llu of them a stop's\n", what, (unsigned long long)pieces.runner.moves, (unsigned long long)pieces.board.movesStop);
        }
      }
      printf("  %-40s %llu stops: %llu cycle steps, %llu instruction steps, %llu stopped while running; %llu moved\n", what,
             (unsigned long long)stops, (unsigned long long)steps, (unsigned long long)instructions, (unsigned long long)interrupted,
             (unsigned long long)pieces.runner.moves);
    }
  }
}

// Slow clocks: the same program, the same end; and no batch holds the CPU.
static void testSlowClocks() {
  printf("Slow clocks:\n");
  const uint32_t hertz[] = { 500000, 100000, 1000, 10, 1 };
  for (uint32_t f : hertz) {
    const uint64_t cycles = f >= 1000 ? 6000 : 300;
    char what[100];
    snprintf(what, sizeof(what), "%u Hz", f);
    PinRun fast(TIMER);
    fast.run(cycles);
    PinRun slow(TIMER);
    slow.runner.setFrequency(f);
    slow.board.lateness(f, 400, 4, 50);
    slow.board.jitterCycle = 60;
    slow.run(cycles);
    slow.clean(what);
    // The timer counts periods, so it sees the moves: compare what doesn't.
    State a = slow.bench.state(), b = fast.bench.state();
    if (slow.runner.moves) {
      memcpy(a.ram + 0x0200, b.ram + 0x0200, 0x200);
      a.cpu.a = b.cpu.a;
      a.cpu.x = b.cpu.x;
      a.cpu.p = b.cpu.p;
      memcpy(a.cardRam, b.cardRam, sizeof(a.cardRam));
    }
    sameState(a, b, what);
    checks++;
    if (slow.longestBatch > 20000) { failures++; printf("FAIL: %s: a batch held the CPU for %llu clocks\n", what, (unsigned long long)slow.longestBatch); }
    printf("  %-40s %llu cycles, %llu moved, the longest batch %llu clocks\n", what, (unsigned long long)cycles,
           (unsigned long long)slow.runner.moves, (unsigned long long)slow.longestBatch);
  }
}

// One delay at each place the Teensy can be late, in turn: each batch's start
// and each internal cycle, by up to four periods. Each run must be clean, and
// end where the reference does.
static void testEveryPoint() {
  printf("One delay at every point:\n");
  const uint64_t cycles = 600;
  const State ref = reference(MIX_ON_CARD, cycles);
  PinRun probe(MIX_ON_CARD);
  probe.run(cycles);
  const uint64_t points = probe.board.points;
  const uint32_t delays[] = { 150, 450, 900, 2500 };
  for (uint32_t d : delays) {
    uint64_t runs = 0, moved = 0, bad = 0;
    for (uint64_t k = 0; k < points; k++) {
      PinRun run(MIX_ON_CARD);
      run.board.latePoint = k;
      run.board.lateClocks = d;
      run.run(cycles);
      char what[100];
      snprintf(what, sizeof(what), "a %u-clock delay at point %llu", d, (unsigned long long)k);
      const long before = failures;
      run.clean(what);
      sameState(run.bench.state(), ref, what);
      if (failures != before) bad++;
      runs++;
      moved += run.runner.moves;
    }
    printf("  %4u clocks late, at each of %llu points: %llu runs failed, %llu periods moved in all\n", d,
           (unsigned long long)runs, (unsigned long long)bad, (unsigned long long)moved);
  }
}

// Klaus Dormann's functional test with RAM switched off: every cycle on the
// bus, through the Memory Card, every opcode's dummy cycles included.
static char klausPath[1024];
static void loadKlaus(uint8_t *ram, uint8_t *rom) {
  FILE *f = fopen(klausPath, "rb");
  static uint8_t image[0x10000];
  if (!f || fread(image, 1, sizeof(image), f) != sizeof(image)) { printf("FAIL: can't read %s\n", klausPath); exit(1); }
  fclose(f);
  memcpy(ram, image, 0x8000);
  memcpy(rom, image + 0x8000, 0x8000);
  vectors(rom, 0x0400, image[0xFFFA] | (image[0xFFFB] << 8), image[0xFFFE] | (image[0xFFFF] << 8));
}
static void testKlaus(const char *suites, bool whole) {
  snprintf(klausPath, sizeof(klausPath), "%s/klaus/6502_functional_test.bin", suites);
  printf("Klaus Dormann's functional test, RAM off:\n");
  const Program klaus = { "Klaus's functional test", configWith(false, true), true, false, false, false, -1, 0, nullptr, loadKlaus };
  if (!whole) {
    same(klaus, 4000000, 7, 400, 4, 50);
    return;
  }
  // To its end: the success trap, a JMP to itself at $3469.
  PinRun run(klaus);
  run.board.lateness(7, 400, 4, 50);
  run.board.jitterCycle = 60;
  uint64_t trapped = 0;
  while (!trapped && run.bench.m->cycles < 150000000) {
    run.run(1000000);
    if (run.bench.m->cpu.pc == 0x346B || run.bench.m->pins.addr == 0x3469) trapped = run.bench.m->cycles;
  }
  run.clean("Klaus's functional test, to the end");
  checks++;
  const uint16_t pc = run.bench.m->pins.addr;
  if (pc < 0x3469 || pc > 0x346B) { failures++; printf("FAIL: Klaus's functional test ended at $%04X, not the success trap $3469\n", pc); }
  printf("  to the success trap: %llu cycles, %llu external, %llu moved, %llu yields\n",
         (unsigned long long)run.bench.m->cycles, (unsigned long long)run.runner.externals,
         (unsigned long long)run.runner.moves, (unsigned long long)run.runner.yields);
}

// A core slower than PHI2 (1,000 clocks a cycle against 600), as the first
// Teensy build was: it falls behind, and each time it is BUS_BEHIND_MAX behind
// it moves to the period under way, the periods between idle. Every rule
// holds and the program ends as the reference does; without the catch-up the
// counter's arithmetic turned 3.6 s behind into ahead, and the core slept.
static const Program MIX_INTERNAL = { "mix, every access internal", configWith(true, true), false, false, false, false, -1, 0, nullptr, loadMixInRam };

static void testSlowCore() {
  printf("A core slower than PHI2:\n");
  // The last two at 500 kHz: there a cycle's byte leaves time to end the cycle
  // before the idle is due, unless the cycle takes as long as these do, which
  // only the learned end budget (endBudget) knows.
  for (int which = 0; which < 8; which++) {
  const Program &p = which < 3 || which >= 6 ? MIX_ON_CARD : MIX_INTERNAL;
  const uint32_t hertz = which >= 6 ? 500000 : 1000000;
  const uint64_t cycles = 300000;
  const State ref = reference(p, cycles);
  const uint32_t seed = which % 3;
  {
    char what[120];
    snprintf(what, sizeof(what), "%s, the core 1,000 clocks a cycle, %u kHz, seed %u", p.name, hertz / 1000, seed);
    PinRun run(p);
    run.runner.setFrequency(hertz);
    run.board.costCycle = 1000;
    if (seed) run.board.lateness(seed, 400, 4, 50);
    run.run(cycles);
    run.clean(what);
    sameState(run.bench.state(), ref, what);
    // 300,000 cycles 400 clocks slow is 120 million clocks behind, uncaught.
    checks++;
    if (run.runner.lowestLead < -(int32_t)(BUS_BEHIND_MAX + 1000000)) {
      failures++;
      printf("FAIL: %s: the core fell %d clocks behind PHI2; it can't have caught up\n", what, (int)-run.runner.lowestLead);
    }
    printf("  %-60s %7llu moved, at worst %d clocks behind\n", what, (unsigned long long)run.runner.moves, (int)-run.runner.lowestLead);
  }
  }
}

int main(int argc, char **argv) {
  testPrograms();
  testSlowCore();
  testInterrupts();
  testReset();
  testRunStopStep();
  testSlowClocks();
  testEveryPoint();
  if (argc > 1) testKlaus(argv[1], argc > 2 && !strcmp(argv[2], "whole"));
  printf("\n%ld checks, %ld failures\n", checks, failures);
  return failures ? 1 : 0;
}
