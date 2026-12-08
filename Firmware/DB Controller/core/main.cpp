// main.cpp: the core build's setup() and loop() (core.h).
//
// setup(): the guard first (why the chip reset, safe mode or not, the watchdog
// armed), then the bus's pins (RESB low, the bus idle, PHI2 stopped), the PIT's
// vector, and, unless in safe mode, the batches and the workload. loop(): the
// watchdog fed, the workload watched, the second's figures, the agent.
#include <Arduino.h>
#include <string.h>

#include "core.h"
#include "guard.h"
#ifdef DBC_CORE_SD
#include "../lib/hal/hal.h"
#include "../lib/hal/teensy/hal_teensy.h"
#endif

extern "C" {
  extern const uint8_t coreKlausFunctional[65536];
  extern const uint8_t coreKlausExtended[65536];
  extern const uint8_t coreBios[32768];
}

Machine machine;
BusRunner runner(machine);
CoreStats stats;
Anomaly anomalies[CORE_ANOMALIES];
volatile bool coreHangInBatch = false;

// Klaus's tests: where each traps when it has passed, its cycles to get there
// (test/cpu), and where it keeps the number of the test case under way.
static const uint16_t KLAUS_SUCCESS[2] = { 0x3469, 0x24F1 };
static const uint32_t KLAUS_CYCLES[2] = { 96561324u, 66909164u };
static const uint16_t KLAUS_CASE[2] = { 0x0200, 0x0202 };

// The late-batch recorder: a batch that starts more than CORE_LATE_CLOCKS after
// the time the last one asked for keeps the code it interrupted (its PC, LR and
// xPSR, from the exception frame), so a hold-off names what loop() was doing,
// and how long the last batch's PIT writes and barrier took, in case it was
// the timer that was set late. The batches write the ring; loop() reads it.
volatile CoreLate coreLate[CORE_LATES];
volatile uint32_t coreLateCount = 0;
volatile uint32_t coreLongestBatch = 0, coreLongestBatchAt = 0;   // clocks, and the cycle counter when it ended
volatile uint16_t coreLongestBatchPc = 0, coreLongestBatchAddr = 0;   // the 6502's PC and last bus address then
static uint32_t lastWake = 0, lastProgClocks = 0;
static bool lastWakeValid = false;

// One batch, and the PIT set to wake the next at the time it asks for, as in
// the release (src/main.cpp). The PIT counts 24 MHz: 25 CPU clocks a tick.
// Entered through batchVector() below, with the frame of what it interrupted.
extern "C" FASTRUN void batchInterrupt(const uint32_t *frame) {
  const uint32_t entered = ARM_DWT_CYCCNT;
  guardBatchFrame = frame;
  guardBatchSince = entered | 1u;
  PIT_TFLG0 = 1;
  if (coreHangInBatch) {
    for (;;) __asm__ volatile("");   // `hang isr`: a batch that never ends
  }
  const int32_t late = (int32_t)(entered - lastWake);
  if (lastWakeValid && late > (int32_t)CORE_LATE_CLOCKS) {
    volatile CoreLate &l = coreLate[coreLateCount % CORE_LATES];
    l.clocks = (uint32_t)late;
    l.pc = frame[6];
    l.lr = frame[5];
    l.xpsr = frame[7];
    l.cyccnt = entered;
    l.progClocks = lastProgClocks;
    coreLateCount = coreLateCount + 1;
  }
  const uint32_t wake = runner.batch();
  const uint32_t ended = ARM_DWT_CYCCNT;
  if (ended - entered > coreLongestBatch) {
    coreLongestBatch = ended - entered;
    coreLongestBatchAt = ended;
    coreLongestBatchPc = machine.cpu.pc;
    coreLongestBatchAddr = machine.pins.addr;
  }
  PIT_TCTRL0 = 0;
  // The flag again, with the timer stopped, and the interrupt's pending state
  // in the NVIC with it: a batch longer than the last wait (BUS_BATCH_MAX's
  // 100 us against a 20 us yield) let the timer, still counting, fire again,
  // and the NVIC keeps that pending even once the flag is down. Left, it brings
  // the next batch at once: the yield never happens, batches run back to back,
  // and SysTick, USB and loop() starve (the board seems hung; found with the
  // guarded release, 2026-12-07). The new wait starts clean.
  PIT_TFLG0 = 1;
  __asm__ volatile("dsb");
  NVIC_CLEAR_PENDING(IRQ_PIT);
  // The wait counted from here, just before the timer starts: the stop, the
  // flag and the barrier above take a few hundred clocks (2026-12-08, the
  // guard's progClocks: 383-423), and a wait counted from before them woke
  // every batch that much late, using up most of BUS_MARGIN: an access whose
  // batch had a little work first missed its period and moved (1.5's timer
  // pairs counted 9; the move record showed every batch 480-499 clocks late).
  const int32_t clocks = (int32_t)(wake - ARM_DWT_CYCCNT);
  const uint32_t ticks = clocks > 50 ? (uint32_t)clocks / 25u : 2u;
  PIT_LDVAL0 = ticks - 1;
  PIT_TCTRL0 = PIT_TCTRL_TIE | PIT_TCTRL_TEN;
  lastWake = clocks > 50 ? wake : ended + 50u;   // when the next batch is due (the PIT's least is 2 ticks)
  lastWakeValid = true;
  guardBatchSince = 0;
  __asm__ volatile("dsb");
  lastProgClocks = ARM_DWT_CYCCNT - ended;
}

extern "C" __attribute__((naked, section(".fastrun"))) void batchVector() {
  __asm__ volatile(
    "tst lr, #4\n"
    "ite eq\n"
    "mrseq r0, msp\n"
    "mrsne r0, psp\n"
    "b batchInterrupt\n");
}

static bool engineOn = false;

// A counter the batches write, read whole from loop().
static uint64_t read64(const uint64_t &value) {
  const volatile uint64_t *v = &value;
  uint64_t a, b;
  do {
    a = *v;
    b = *v;
  } while (a != b);
  return a;
}

static uint64_t batchesSeen = 0;
static uint32_t batchesCheckedAt = 0;

static void startEngine() {
  if (engineOn) return;
  batchesSeen = read64(runner.batches);
  batchesCheckedAt = millis() + 100;   // the first check after the first batches
  PIT_LDVAL0 = 24 * 100 - 1;   // the first batch in 100 us
  PIT_TCTRL0 = PIT_TCTRL_TIE | PIT_TCTRL_TEN;
  NVIC_ENABLE_IRQ(IRQ_PIT);
  engineOn = true;
}

//
// The workload
//

static Workload workload = WORK_IDLE, wanted = WORK_IDLE;
static bool loading = false;          // the runner stopping, for a (re)load
static bool disturbed = true;         // this second isn't a steady one
static uint8_t klausTest = 0, klausNext = 0;
static uint64_t loadedAt = 0;         // cycles run when the workload was loaded
static uint32_t frequency = 1000000, wantedFrequency = 1000000;
static const char *romSource = "flash";
static uint32_t romCrc = 0;          // CRC-32 of the ROM as loaded
static bool romIsBuiltInBios = false;

static uint32_t crc32(const uint8_t *p, uint32_t n) {
  uint32_t c = 0xFFFFFFFFu;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}

const char *workloadName(Workload w) {
  return w == WORK_KLAUS ? "klaus" : w == WORK_BIOS ? "bios" : "idle";
}

static void reload(Workload w) {
  wanted = w;
  loading = true;
  disturbed = true;
  runner.stop();
}

// The rung's own start-up work: the SD card begun, the stand-ins' memory and
// Storage.bin. Never in safe mode, so a card that hangs can't hold the board in
// a loop of resets that safe mode can't break: done when leaving it instead.
static bool rungStarted = false;
static bool sdPolling = true;   // the SD rung's `sd off`: the same build, the card left alone (a control)

static void startRung() {
  if (rungStarted) return;
  rungStarted = true;
#ifdef DBC_CORE_SD
  // As the release starts it. With a card, its start-up and the mount take up
  // to about a second (each step's time-out is 1 s); with none, milliseconds.
  // The watchdog is lengthened to 10 s for it.
  guardStretch(20);
  hal_teensy_sd_begin();
  guardRestore();
#endif
#ifdef DBC_CORE_USBHOST
  hal_teensy_usb_begin();   // as the release's setup() does, after the SD card
#endif
#ifdef DBC_CORE_CARDS
  // The RAM Card's memory, and Storage.bin made if the card has none (about
  // half a minute for 256 MB): the watchdog lengthened to its longest, 127.5 s.
  // (Give the card a whole Storage.bin first: one cut short is never remade.)
  guardStretch(255);
  machine.begin();
  guardRestore();
#endif
}

static uint32_t lastPass = 0;   // the cycle counter at the last pass of loop() (serviceChecks)

#ifdef DBC_CORE_NET
// The network, as the release's NetServer::pass() runs it, last in the pass.
static bool netBegun = false, netListening = false, netNoHardware = false;
static uint32_t netListenAt = 0, netAddress = 0;

static void serviceNet() {
  if (netBegun) hal_net_poll();
  netAddress = netBegun ? hal_net_address() : 0;
  if (!netBegun) {
    if (netNoHardware) return;
    const uint32_t from = ARM_DWT_CYCCNT;
    const bool begun = hal_net_begin();   // QNEthernet waits about 52 ms for the PHY: its own anomaly, not a gap
    coreAnomaly("netbegin", (ARM_DWT_CYCCNT - from) / (BUS_CPU_HZ / 1000000u));
    lastPass = ARM_DWT_CYCCNT;
    if (!begun) {
      netNoHardware = true;
      return;
    }
    netBegun = true;
    netListenAt = millis() - 1000;
  }
  if (!netListening) {
    if (netAddress == 0 || millis() - netListenAt < 1000) return;
    netListenAt = millis();
    netListening = hal_net_listen(80) != 0;
    return;
  }
  const int c = hal_net_accept();
  if (c >= 0) hal_net_close(c);   // nothing served on this rung
}

uint32_t coreNetAddress() { return netAddress; }
const char *coreNetState() { return netNoHardware ? "no hardware" : netListening ? "listening" : netBegun ? "started" : "off"; }
#endif

void coreSdPolling(bool on) { sdPolling = on; }
bool coreRungStarted() { return rungStarted; }
bool coreSdPolling() { return sdPolling && rungStarted; }

void coreStart(Workload w) {
  startRung();
  if (!engineOn) {
    guardLeaveSafe();
    startEngine();
  }
  klausNext = 0;
  reload(w);
}

Workload coreWorkload() { return workload; }
bool coreLoading() { return loading; }
uint8_t coreKlausTest() { return klausTest; }
uint64_t coreCyclesSinceLoad() { return read64(runner.cyclesRun) - loadedAt; }
uint32_t coreFrequency() { return frequency; }
const char *coreRomSource() { return romSource; }
uint32_t coreRomCrc() { return romCrc; }
bool coreRomIsBuiltInBios() { return romIsBuiltInBios; }

void coreSetFrequency(uint32_t hertz) {
  wantedFrequency = hertz;
  reload(loading ? wanted : workload);   // a start still loading goes on, at the new speed
}

static uint8_t peek(uint16_t address) {
  if (address < MACHINE_RAM_SIZE) return machine.ram[address];
  if (address >= MACHINE_ROM_SEEN) return machine.rom[address - MACHINE_ROM_BASE];
  return 0xFF;
}

// Whether a branch is taken, with these flags.
static bool branchTaken(uint8_t op, uint8_t p) {
  switch (op) {
    case 0x10: return !(p & W65C02_N);
    case 0x30: return (p & W65C02_N) != 0;
    case 0x50: return !(p & W65C02_V);
    case 0x70: return (p & W65C02_V) != 0;
    case 0x90: return !(p & W65C02_C);
    case 0xB0: return (p & W65C02_C) != 0;
    case 0xD0: return !(p & W65C02_Z);
    case 0xF0: return (p & W65C02_Z) != 0;
    case 0x80: return true;   // BRA
    default: return false;
  }
}

// The trap the 6502 sits in, if it is in one: the instruction under way (ir) is
// a JMP to itself, or a branch to itself that the flags take. The PC is up to
// two bytes past the instruction's start while it runs. -1 if not. The code
// just after a trap that wasn't taken isn't one: its opcode is another, or its
// flags don't take the branch.
static int32_t trapAt(const w65c02_t &cpu) {
  const uint16_t pc = cpu.pc;
  const uint8_t ir = cpu.ir, p = cpu.p;
  for (uint16_t back = 0; back <= 2; back++) {
    const uint16_t a = (uint16_t)(pc - back);
    const uint8_t op = peek(a);
    if (op != ir) continue;
    if (op == 0x4C && (uint16_t)(peek((uint16_t)(a + 1)) | (peek((uint16_t)(a + 2)) << 8)) == a) return a;
    if (((op & 0x1F) == 0x10 || op == 0x80) && peek((uint16_t)(a + 1)) == 0xFE && branchTaken(op, p)) return a;
  }
  return -1;
}

static int32_t lastTrap = -1;
static uint8_t trapSeen = 0;
static uint32_t watchedAt = 0;

static void load() {
  machine.powerOn(rtc_get());
  if (workload == WORK_KLAUS) {
    klausTest = klausNext;
    const uint8_t *image = klausTest ? coreKlausExtended : coreKlausFunctional;
    memcpy(machine.ram, image, MACHINE_RAM_SIZE);
    memcpy(machine.rom, image + MACHINE_ROM_BASE, MACHINE_ROM_SIZE);
    machine.rom[0xFFFC - MACHINE_ROM_BASE] = 0x00;   // the reset vector: the test's start, $0400
    machine.rom[0xFFFD - MACHINE_ROM_BASE] = 0x04;
  } else if (workload == WORK_BIOS) {
    memcpy(machine.rom, coreBios, MACHINE_ROM_SIZE);
    romSource = "flash";
#ifdef DBC_CORE_SD
    // The card's BIOS, read whole, or the built-in one whole: never part of each.
    if (coreSdPolling() && hal_sd_present()) {
      hal_file_t *f = hal_open("/ROMs/BIOS.bin", HAL_READ);
      if (f) {
        const int32_t got = hal_read(f, machine.rom, MACHINE_ROM_SIZE);
        hal_close(f);
        if (got == (int32_t)MACHINE_ROM_SIZE) romSource = "sd";
        else memcpy(machine.rom, coreBios, MACHINE_ROM_SIZE);
      }
    }
#endif
  }
  romCrc = crc32(machine.rom, MACHINE_ROM_SIZE);
  romIsBuiltInBios = memcmp(machine.rom, coreBios, MACHINE_ROM_SIZE) == 0;
  loadedAt = read64(runner.cyclesRun);
  lastTrap = -1;
  trapSeen = 0;
}

static void watchKlaus() {
  if (millis() - watchedAt < 50) return;
  watchedAt = millis();
  const int32_t at = trapAt(machine.cpu);
  if (at < 0 || at != lastTrap) {
    lastTrap = at;
    trapSeen = at >= 0 ? 1 : 0;
    if (at < 0 && coreCyclesSinceLoad() > (uint64_t)KLAUS_CYCLES[klausTest] * 11u / 10u) {
      stats.lost++;
      coreAnomaly("lost", machine.cpu.pc, klausTest);
      klausNext = klausTest;
      reload(WORK_KLAUS);
    }
    return;
  }
  if (++trapSeen < 3) return;   // the same trap for 100 ms: it stays
  if (at == KLAUS_SUCCESS[klausTest]) {
    stats.passes[klausTest]++;
    klausNext = (uint8_t)(klausTest ^ 1);
  } else {
    stats.failures++;
    stats.lastFailPc = (uint16_t)at;
    stats.lastFailTest = klausTest;
    stats.lastFailCase = machine.ram[KLAUS_CASE[klausTest]];
    coreAnomaly("fail", (uint32_t)at, ((uint32_t)klausTest << 8) | stats.lastFailCase);
    klausNext = klausTest;
  }
  reload(WORK_KLAUS);
}

static void serviceWorkload() {
  if (loading) {
    if (!runner.stopped()) return;
    if (wantedFrequency != frequency) {
      runner.setFrequency(wantedFrequency);
      frequency = wantedFrequency;
    }
    workload = wanted;
    loading = false;
    if (workload != WORK_IDLE) {
      load();
      runner.run();
    }
    return;
  }
  if (workload == WORK_KLAUS) watchKlaus();
}

//
// The Serial Card's console (the cards rung)
//

#ifdef DBC_CORE_CARDS
static char consoleTail[2048];         // the last of what the 6502 printed, a ring
static uint32_t consoleCount = 0;      // bytes printed in all

#ifdef DBC_CORE_PORTS
// The console on the second USB serial port, as the release's Firmware::pass()
// runs it: typed bytes to the Serial Card as its ring has room; what it sent
// to the port as the port takes it, a port that takes nothing holding the
// Serial Card up. What it sent is kept for `console` too.
static uint8_t portConsole[256];
static uint16_t portHead = 0, portCount = 0;

static void serviceConsole() {
  uint8_t bytes[64];
  uint32_t room = SC_RING_SIZE - machine.serialIn.count();
  if (room > sizeof(bytes)) room = sizeof(bytes);
  if (room) {
    const int32_t got = hal_port_read(HAL_PORT_CONSOLE, bytes, room);
    for (int32_t i = 0; i < got; i++) machine.serialIn.push(bytes[i]);
  }
  if (portCount == 0) {
    portHead = 0;
    uint8_t b;
    while (portCount < sizeof(portConsole) && machine.serialOut.pop(b)) {
      portConsole[portCount++] = b;
      consoleTail[consoleCount++ % sizeof(consoleTail)] = (char)b;
    }
  }
  if (portCount) {
    const int32_t took = hal_port_write(HAL_PORT_CONSOLE, portConsole + portHead, portCount);
    if (took > 0) {
      portHead = (uint16_t)(portHead + took);
      portCount = (uint16_t)(portCount - took);
    }
  }
}
#else
static void serviceConsole() {
  uint8_t b;
  while (machine.serialOut.pop(b)) consoleTail[consoleCount++ % sizeof(consoleTail)] = (char)b;
}
#endif

uint32_t coreConsole(char *out, uint32_t size) {
  const uint32_t n = consoleCount < sizeof(consoleTail) ? consoleCount : sizeof(consoleTail);
  const uint32_t take = n < size ? n : size;
  for (uint32_t i = 0; i < take; i++) out[i] = consoleTail[(consoleCount - take + i) % sizeof(consoleTail)];
  return take;
}

uint32_t coreConsoleTotal() { return consoleCount; }

bool coreType(const char *text) {
  const uint32_t n = (uint32_t)strlen(text) + 1;
  if (machine.serialIn.count() + n > SC_RING_SIZE) return false;   // all of it, or none
  for (const char *c = text; *c; c++) machine.serialIn.push((uint8_t)*c);
  return machine.serialIn.push('\r');
}
#endif

//
// The figures
//

static uint32_t anomalyNext = 0;
static uint32_t warningsSeen = 0;
static uint32_t latesSeen = 0;
static uint32_t lastServiceUs = 0;   // the stand-ins' loop() side, this pass: a gap it explains isn't the stall
uint32_t coreServiceMaxUs = 0;

void coreAnomaly(const char *kind, uint32_t value, uint32_t extra) {
  Anomaly &a = anomalies[anomalyNext++ % CORE_ANOMALIES];
  strncpy(a.kind, kind, sizeof(a.kind) - 1);
  a.kind[sizeof(a.kind) - 1] = 0;
  a.uptimeMs = millis();
  a.cyccnt = ARM_DWT_CYCCNT;
  a.value = value;
  a.extra = extra;
  stats.anomalyCount++;
}

void coreClearStats() {
  stats = CoreStats();
  memset(anomalies, 0, sizeof(anomalies));
  anomalyNext = 0;
  runner.clearWorst();
  coreServiceMaxUs = 0;
  coreLongestBatch = 0;
  warningsSeen = 0;   // guardClear() zeroes the boot's warnings too
  disturbed = true;
}

static uint32_t secondFrom = 0;
static uint64_t cyclesFrom = 0, busyFrom = 0;

static void serviceSecond() {
  // The time and the counters read together: a pass's SD work between them
  // made one second look short and the next long by its length.
  const uint32_t now = ARM_DWT_CYCCNT;
  if ((uint32_t)(now - secondFrom) < BUS_CPU_HZ) return;
  const uint64_t c = read64(runner.cyclesRun), b = read64(runner.busyClocks);
  const uint32_t at = ARM_DWT_CYCCNT;
  const uint32_t dt = at - secondFrom;
  const bool running = workload != WORK_IDLE && !loading && !runner.stopped();
  if (!disturbed && running) {
    const uint32_t rate = (uint32_t)((c - cyclesFrom) * BUS_CPU_HZ / dt);
    const uint32_t busy = (uint32_t)((b - busyFrom) * 1000u / dt);
    stats.seconds++;
    stats.lastRate = rate;
    stats.lastBusyPermille = busy;
    if (rate < stats.minRate) stats.minRate = rate;
    if (busy > stats.maxBusyPermille) stats.maxBusyPermille = busy;
    if ((uint64_t)rate * 1000u < (uint64_t)frequency * 999u) {
      stats.slowSeconds++;
      coreAnomaly("slow", rate, busy);
    }
  }
  disturbed = loading || !running;
  secondFrom = at;
  cyclesFrom = c;
  busyFrom = b;
}


static void serviceChecks(uint32_t now) {
  // The longest between two passes of loop(): anything that held the CPU.
  if (lastPass) {
    const uint32_t gap = now - lastPass;
    const uint32_t gapUs = gap / (BUS_CPU_HZ / 1000000u);
    if (gapUs > stats.maxGapUs) {
      stats.maxGapUs = gapUs;
      stats.maxGapAtCyccnt = now;
      stats.maxGapAtMs = millis();
    }
    if (gapUs > 10000u) coreAnomaly("gap", gapUs, lastServiceUs);   // extra: how much of it machine.service() took
  }
  lastPass = now;

  // The batches run every millisecond at least, stopped or not; while running
  // at a slow clock, up to a period apart.
  const uint32_t limitMs = 50u + (runner.stopped() ? 0u : 2000u / frequency);
  if (engineOn && (int32_t)(millis() - batchesCheckedAt) >= (int32_t)limitMs) {
    const uint64_t b = read64(runner.batches);
    if (b == batchesSeen) {
      stats.noBatch++;
      coreAnomaly("nobatch", (uint32_t)b);
    }
    batchesSeen = b;
    batchesCheckedAt = millis();
  }

  // Batches that started late: each an anomaly, its value the lateness in us and
  // extra the PC of the code it interrupted (`lates` lists them whole).
  while (latesSeen != coreLateCount) {
    const volatile CoreLate &l = coreLate[latesSeen % CORE_LATES];
    coreAnomaly("late", l.clocks / (BUS_CPU_HZ / 1000000u), l.pc);
    latesSeen++;
  }

  // A watchdog warning this boot: the code it found, as an anomaly.
  const GuardState &g = guard();
  if (g.warningsThisBoot != warningsSeen) {
    warningsSeen = g.warningsThisBoot;
    coreAnomaly("warn", g.last.pc, g.last.xpsr & 0x1FF);
  }
}

void setup() {
  guardBegin();
  ARM_DEMCR |= ARM_DEMCR_TRCENA;
  ARM_DWT_CTRL |= ARM_DWT_CTRL_CYCCNTENA;

  // Every stand-in off: RAM and ROM inside, the I/O windows on the bus. The
  // cards rung keeps the release's default: every stand-in inside.
  MachineConfig config;
#ifndef DBC_CORE_CARDS
  config.ramCard = config.rtc = config.storage = config.serial = config.gpio = false;
#endif
  machine.configure(config);
  runner.begin();   // RESB low first, the bus idle, PHI2 stopped low (the inputs pulled up: bus_hw_teensy.cpp)

  // The PIT's vector, with the interrupt off until startEngine(). Priority 16:
  // above everything but the watchdog's warning.
  CCM_CCGR1 |= CCM_CCGR1_PIT(CCM_CCGR_ON);
  PIT_MCR = 0;
  PIT_TCTRL0 = 0;
  PIT_TFLG0 = 1;
  attachInterruptVector(IRQ_PIT, batchVector);
  NVIC_SET_PRIORITY(IRQ_PIT, 16);

  coreAnomaly("boot", guard().srsr, guard().boots);
  secondFrom = ARM_DWT_CYCCNT;
  if (!guard().safe) coreStart(WORK_KLAUS);
}

void loop() {
  guardFeed();
  const uint32_t now = ARM_DWT_CYCCNT;
  serviceChecks(now);   // first: the gap it measures is the last pass, whose service time lastServiceUs still holds
#if defined(DBC_CORE_CARDS)
  if (rungStarted) {
    const uint32_t from = ARM_DWT_CYCCNT;
    machine.service();      // every pass, as the release's loop() does: the Storage Card's sectors, the clock chip
    lastServiceUs = (ARM_DWT_CYCCNT - from) / (BUS_CPU_HZ / 1000000u);
    if (lastServiceUs > coreServiceMaxUs) coreServiceMaxUs = lastServiceUs;
    serviceConsole();
#ifdef DBC_CORE_USBHOST
    // USB host's work, and its keys and joystick moves to the GPIO Card, as
    // the release's hal_poll() and Firmware::pass() do (the ports rung calls
    // hal_poll() itself, which sends the agent's part-filled packet first).
#ifdef DBC_CORE_PORTS
    hal_poll();
#else
    hal_teensy_usb_task();
    hal_teensy_usb_joystick();
#endif
    uint8_t kind, value;
    while (!machine.events.full() && hal_input_next(&kind, &value)) machine.events.push({kind, value});
#endif
  }
#elif defined(DBC_CORE_SD)
  if (coreSdPolling()) (void)hal_sd_present();   // every pass, as the release's Machine::service() asks; the card itself every 500 ms
#endif
  serviceWorkload();
  serviceSecond();
  agentPoll();
#ifdef DBC_CORE_NET
  if (rungStarted) serviceNet();   // last of all, as the release's net.pass()
#endif
}
