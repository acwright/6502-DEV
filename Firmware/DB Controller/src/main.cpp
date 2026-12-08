// The DB Controller on the DEV Board's Teensy 4.1.
//
// setup(): the bus's pins first (RESB low before anything else; startup.cpp
// had it low already), then the SD card, USB host, the board's buttons, the
// machine and the firmware's command layer. The batches of cycles then run
// from the PIT's own interrupt vector, at the highest priority, each asking to
// be woken when it next needs to be; loop() is the firmware's pass: the menu,
// the console, the agent port, the stand-ins' mailboxes and the network, in
// whatever time the batches leave.
//
// Nothing here may use IntervalTimer: the batches own the PIT's shared vector.
#include <Arduino.h>

#include "../lib/bus/BusRunner.h"
#include "../lib/control/Firmware.h"
#include "../lib/hal/hal.h"
#include "../lib/hal/teensy/hal_teensy.h"
#include "../lib/machine/machine.h"
#ifdef DBC_GUARD
#include "../core/guard.h"
#include "../core/lates.h"
#endif

// The machine and the runner in RAM1, the tightly coupled memory the batches
// want; the firmware's command layer (its ports' buffers, the file list, the
// network's) in RAM2, as only loop() touches it.
static Machine machine;
static BusRunner runner(machine);
DMAMEM static Firmware firmware(machine, runner);

// One batch, and the PIT set to wake the next at the time it asks for. The
// PIT counts 24 MHz: 25 CPU clocks a tick.
#ifdef DBC_BUSLOG
volatile bool dbcPitFlagLate = false;   // the diagnostic build's switch: the PIT's flag cleared at the end
#endif

FASTRUN __attribute__((unused)) static void batchInterrupt() {
#ifdef DBC_BUSLOG
  if (!dbcPitFlagLate) PIT_TFLG0 = 1;
#else
  PIT_TFLG0 = 1;
#endif
  const uint32_t wake = runner.batch();
#ifdef DBC_BUSLOG
  if (dbcPitFlagLate) PIT_TFLG0 = 1;
#endif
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
  __asm__ volatile("dsb");
}

static void say(const char *text) { hal_port_write(HAL_PORT_MENU, (const uint8_t *)text, strlen(text)); }

#ifdef DBC_GUARD
// THE GUARDED RELEASE (devboard_guard), the top of the bring-up ladder: this
// release, with the core build's guard (core/guard.h: the watchdog, its warning
// at 0.5 s, safe mode after a reset by it or a fault) and its late-batch
// recorder (core/lates.h), the batches at priority 16 under the warning, and
// the figures a soak watches: each second's cycles against the clock and the
// longest gap between passes of loop(). Nothing else differs from the release.
// The agent's `guard`, `lates`, `bootloader`, `reboot` and `hang` (Agent.cpp).
volatile CoreLate coreLate[CORE_LATES];
volatile uint32_t coreLateCount = 0;
volatile uint32_t coreLongestBatch = 0, coreLongestBatchAt = 0;
volatile uint16_t coreLongestBatchPc = 0, coreLongestBatchAddr = 0;
volatile bool dbcHangInBatch = false;
static uint32_t lastWake = 0, lastProgClocks = 0;
static bool lastWakeValid = false;

extern "C" FASTRUN void batchInterruptGuarded(const uint32_t *frame) {
  const uint32_t entered = ARM_DWT_CYCCNT;
  guardBatchFrame = frame;
  guardBatchSince = entered | 1u;
  PIT_TFLG0 = 1;
  if (dbcHangInBatch) {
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
  guardExtra[0] = runner.period();
  guardExtra[1] = (uint32_t)runner.externals;
  guardExtra[2] = (uint32_t)runner.yields;
  guardExtra[3] = (uint32_t)clocks;
  guardExtra[4] = (uint32_t)runner.batches;
  lastWake = clocks > 50 ? wake : ended + 50u;
  lastWakeValid = true;
  guardBatchSince = 0;
  __asm__ volatile("dsb");
  lastProgClocks = ARM_DWT_CYCCNT - ended;
  guardBusyClocks = guardBusyClocks + (ARM_DWT_CYCCNT - entered);
}

extern "C" __attribute__((naked, section(".fastrun"))) void batchVectorGuarded() {
  __asm__ volatile(
    "tst lr, #4\n"
    "ite eq\n"
    "mrseq r0, msp\n"
    "mrsne r0, psp\n"
    "b batchInterruptGuarded\n");
}

// The figures, for the agent's `guard`.
uint32_t dbcGuardSeconds = 0, dbcGuardSlowSeconds = 0, dbcGuardMinRate = UINT32_MAX, dbcGuardRate = 0;
uint32_t dbcGuardMaxGapUs = 0, dbcGuardMaxGapAt = 0;
static uint32_t guardLastPass = 0, guardSecondFrom = 0;
static uint64_t guardCyclesFrom = 0;
static bool guardSecondDisturbed = true;

void dbcGuardClear() {
  dbcGuardSeconds = dbcGuardSlowSeconds = dbcGuardRate = 0;
  dbcGuardMinRate = UINT32_MAX;
  dbcGuardMaxGapUs = dbcGuardMaxGapAt = 0;
  coreLateCount = 0;
  coreLongestBatch = 0;
  guardSecondDisturbed = true;
}

static uint64_t guardRead64(const uint64_t &value) {
  const volatile uint64_t *v = &value;
  uint64_t a, b;
  do {
    a = *v;
    b = *v;
  } while (a != b);
  return a;
}

static void guardFigures() {
  const uint32_t now = ARM_DWT_CYCCNT;
  if (guardLastPass) {
    const uint32_t gapUs = (now - guardLastPass) / (BUS_CPU_HZ / 1000000u);
    if (gapUs > dbcGuardMaxGapUs) {
      dbcGuardMaxGapUs = gapUs;
      dbcGuardMaxGapAt = now;
    }
  }
  guardLastPass = now;
  if ((uint32_t)(now - guardSecondFrom) < BUS_CPU_HZ) return;
  const uint64_t c = guardRead64(runner.cyclesRun);
  const uint32_t at = ARM_DWT_CYCCNT, dt = at - guardSecondFrom;
  const bool running = !runner.stopped();
  if (!guardSecondDisturbed && running) {
    const uint32_t hz = BUS_CPU_HZ / runner.period();
    const uint32_t rate = (uint32_t)((c - guardCyclesFrom) * BUS_CPU_HZ / dt);
    dbcGuardSeconds++;
    dbcGuardRate = rate;
    if (rate < dbcGuardMinRate) dbcGuardMinRate = rate;
    if ((uint64_t)rate * 1000u < (uint64_t)hz * 999u) dbcGuardSlowSeconds++;
  }
  guardSecondDisturbed = !running;
  guardSecondFrom = at;
  guardCyclesFrom = c;
}

// The menu port, taken over in the guarded build: a line `guard` there is
// answered straight from loop(), whatever the release's own layers are doing
// (its agent and menu take input only once the machine is settled), with what
// keeps them unsettled, the batches' share and whether SysTick is moving.
static char diagLine[32];
static uint32_t diagLen = 0, diagBootCyccnt = 0;

static void diagPort() {
  uint8_t b;
  while (hal_port_read(HAL_PORT_MENU, &b, 1) == 1) {
    if (b != '\n' && b != '\r') {
      if (diagLen < sizeof(diagLine) - 1) diagLine[diagLen++] = (char)b;
      continue;
    }
    diagLine[diagLen] = 0;
    const bool asked = diagLen && !strncasecmp(diagLine, "guard", 5);
    diagLen = 0;
    if (!asked) continue;
    Commands &c = firmware.commands;
    uint64_t cycles;
    do { cycles = *(volatile uint64_t *)&runner.cyclesRun; } while (cycles != *(volatile uint64_t *)&runner.cyclesRun);
    char reply[700];
    snprintf(reply, sizeof(reply),
             "{\"ok\":true,\"diag\":true,\"millis\":%lu,\"realMs\":%lu,\"busyMs\":%lu,\"stage\":%lu,\"wantRunning\":%s,\"stopped\":%s,"
             "\"settled\":%s,\"testing\":%s,\"frequencyWaiting\":%s,\"agentReady\":%s,\"agentAnswering\":%s,\"menuReady\":%s,"
             "\"batches\":%lu,\"cycles\":%llu,\"yields\":%lu,\"externals\":%lu,\"moves\":%lu,\"lates\":%lu,\"lowestLead\":%ld,"
             "\"worstWakeLate\":%lu,\"maxGapUs\":%lu,\"warnings\":%lu}\r\n",
             (unsigned long)millis(), (unsigned long)((ARM_DWT_CYCCNT - diagBootCyccnt) / 600000u), (unsigned long)(guardBusyClocks / 600000u),
             (unsigned long)guardStage, c.running() ? "true" : "false", runner.stopped() ? "true" : "false", c.settled() ? "true" : "false",
             c.diagTesting() ? "true" : "false", c.diagFrequencyWaiting() ? "true" : "false", firmware.agent.ready() ? "true" : "false",
             firmware.agent.answering() ? "true" : "false", firmware.menu.ready() ? "true" : "false", (unsigned long)runner.batches,
             (unsigned long long)cycles, (unsigned long)runner.yields, (unsigned long)runner.externals, (unsigned long)runner.moves,
             (unsigned long)coreLateCount, (long)runner.lowestLead, (unsigned long)runner.worstWakeLate, (unsigned long)dbcGuardMaxGapUs,
             (unsigned long)guard().warningsThisBoot);
    hal_port_write(HAL_PORT_MENU, (const uint8_t *)reply, strlen(reply));
    usb_serial_flush_output();
  }
}

// Safe mode: none of the release's set-up, the bus idle with RESB low, and a
// small agent on the third port that answers `guard` (or `info`), `bootloader`,
// and `start` or `reboot` (a restart into normal mode).
static char safeLine[128];
static uint32_t safeLen = 0;

static void safeSay(const char *text) {
  hal_port_write(HAL_PORT_AGENT, (const uint8_t *)text, strlen(text));
  usb_serial3_flush_output();
}

static void safeLoop() {
  uint8_t b;
  while (hal_port_read(HAL_PORT_AGENT, &b, 1) == 1) {
    if (b != '\n' && b != '\r') {
      if (safeLen < sizeof(safeLine) - 1) safeLine[safeLen++] = (char)b;
      continue;
    }
    safeLine[safeLen] = 0;
    const bool any = safeLen > 0;
    safeLen = 0;
    if (!any) continue;
    const GuardState &g = guard();
    char reply[600];
    if (!strncasecmp(safeLine, "bootloader", 10)) {
      safeSay("{\"ok\":true,\"bootloader\":true}\n");
      const uint32_t from = millis();
      while (millis() - from < 50) guardFeed();
      guardBootloader();
    } else if (!strncasecmp(safeLine, "start", 5) || !strncasecmp(safeLine, "reboot", 6)) {
      safeSay("{\"ok\":true,\"reboot\":true}\n");
      const uint32_t from = millis();
      while (millis() - from < 50) guardFeed();
      guardReboot();
    } else if (!strncasecmp(safeLine, "guard", 5) || !strncasecmp(safeLine, "info", 4)) {
      snprintf(reply, sizeof(reply),
               "{\"ok\":true,\"fw\":\"dbc-guard\",\"build\":\"%08lx\",\"mode\":\"safe\",\"reason\":\"%s\",\"srsr\":%lu,\"boots\":%lu,"
               "\"watchdogResets\":%lu,\"faultResets\":%lu,\"warnings\":%lu,\"warningsThisBoot\":%lu,\"running\":false,",
               (unsigned long)g.build, g.reason, (unsigned long)g.srsr, (unsigned long)g.boots, (unsigned long)g.watchdogResets,
               (unsigned long)g.faultResets, (unsigned long)g.warnings, (unsigned long)g.warningsThisBoot);
      safeSay(reply);
      uint32_t crash[7];
      if (guardCrash(crash)) {
        snprintf(reply, sizeof(reply), "\"crash\":{\"cfsr\":%lu,\"hfsr\":%lu,\"mmfar\":%lu,\"bfar\":%lu,\"ret\":%lu,\"xpsr\":%lu,\"time\":%lu},",
                 (unsigned long)crash[0], (unsigned long)crash[1], (unsigned long)crash[2], (unsigned long)crash[3],
                 (unsigned long)crash[4], (unsigned long)crash[5], (unsigned long)crash[6]);
        safeSay(reply);
      } else {
        safeSay("\"crash\":null,");
      }
      safeSay("\"lastWarning\":");
      if (g.haveLast) {
        snprintf(reply, sizeof(reply), "{\"pc\":%lu,\"lr\":%lu,\"exc\":%lu,\"cyccnt\":%lu,\"uptimeMs\":%lu,\"boot\":%lu,\"batchUs\":%lu,"
                 "\"loopPc\":%lu,\"loopLr\":%lu,\"bootMs\":%lu,\"stage\":%lu,\"busyMs\":%lu,\"stack\":[%lu,%lu,%lu,%lu],\"extra\":[%lu,%lu,%lu,%ld,%lu]}}\n",
                 (unsigned long)g.last.pc, (unsigned long)g.last.lr, (unsigned long)(g.last.xpsr & 0x1FF), (unsigned long)g.last.cyccnt,
                 (unsigned long)g.last.uptimeMs, (unsigned long)g.last.boot, (unsigned long)(g.last.batchClocks / (BUS_CPU_HZ / 1000000u)),
                 (unsigned long)g.last.loopPc, (unsigned long)g.last.loopLr, (unsigned long)g.last.bootMs, (unsigned long)g.last.stage,
                 (unsigned long)(g.last.busyClocks / 600000u), (unsigned long)g.last.stack[0], (unsigned long)g.last.stack[1],
                 (unsigned long)g.last.stack[2], (unsigned long)g.last.stack[3], (unsigned long)g.last.extra[0], (unsigned long)g.last.extra[1],
                 (unsigned long)g.last.extra[2], (long)(int32_t)g.last.extra[3], (unsigned long)g.last.extra[4]);
        safeSay(reply);
      } else {
        safeSay("null}\n");
      }
    } else {
      safeSay("{\"ok\":false,\"error\":\"safe\",\"message\":\"Safe mode: guard, bootloader, start or reboot.\"}\n");
    }
  }
}
#endif

void setup() {
#ifdef DBC_GUARD
  guardBegin();
  if (guard().safe) {
    runner.begin();   // the bus idle, RESB low, PHI2 stopped: nothing else
    return;
  }
  // Set-up runs under the normal watchdog, its steps numbered, so a hang in any
  // of them is caught at 0.5 s with the step in the record; only the SD card's
  // start (up to a second or two) and the making of a missing Storage.bin (half
  // a minute) get it lengthened.
#define GUARD_STAGE(n) (guardStage = (n), guardFeed())
#else
#define GUARD_STAGE(n) ((void)0)
#endif
  ARM_DEMCR |= ARM_DEMCR_TRCENA;
  ARM_DWT_CTRL |= ARM_DWT_CTRL_CYCCNTENA;
  GUARD_STAGE(1);
  runner.begin();
  hal_teensy_buttons_begin();
  GUARD_STAGE(2);
#ifdef DBC_GUARD
  guardStretch(20);
#endif
  hal_teensy_sd_begin();
#ifdef DBC_GUARD
  guardRestore();
#endif
  GUARD_STAGE(3);
  hal_teensy_usb_begin();
  GUARD_STAGE(4);

  // The PIT's vector, with the interrupt off: firmware.begin() turns it on
  // (BusRunner::unlock), and nothing fires until the timer is started below.
  CCM_CCGR1 |= CCM_CCGR1_PIT(CCM_CCGR_ON);
  PIT_MCR = 0;
  PIT_TCTRL0 = 0;
  PIT_TFLG0 = 1;
#ifdef DBC_GUARD
  attachInterruptVector(IRQ_PIT, batchVectorGuarded);
  NVIC_SET_PRIORITY(IRQ_PIT, 16);   // under the watchdog's warning (priority 0)
#else
  attachInterruptVector(IRQ_PIT, batchInterrupt);
  NVIC_SET_PRIORITY(IRQ_PIT, 0);
#endif

  if (hal_sd_present() && !hal_exists("/" ST_STORAGE_FILE_NAME)) {
    say("Making Storage.bin on the SD card, 256 MB: about half a minute, once...\r\n");
  }
  GUARD_STAGE(5);
#ifdef DBC_GUARD
  const bool makingStorage = hal_sd_present() && !hal_exists("/" ST_STORAGE_FILE_NAME);
  if (makingStorage) guardStretch(255);
#endif
  if (!machine.begin()) say("No memory for the RAM Card!\r\n");
#ifdef DBC_GUARD
  if (makingStorage) guardRestore();
#endif
  GUARD_STAGE(6);
  firmware.begin(hal_clock_get(), 80);
  GUARD_STAGE(7);

  PIT_LDVAL0 = 24 * 100 - 1;   // the first batch in 100 us
  PIT_TCTRL0 = PIT_TCTRL_TIE | PIT_TCTRL_TEN;
  NVIC_ENABLE_IRQ(IRQ_PIT);
#ifdef DBC_GUARD
  guardRestore();
  guardSecondFrom = ARM_DWT_CYCCNT;
  diagBootCyccnt = guardSecondFrom;
  GUARD_STAGE(8);   // the batches running; loop() next
#endif
}

#ifdef DBC_GUARD
void loop() {
  guardFeed();
  if (guard().safe) {
    safeLoop();
    return;
  }
  guardFigures();
  diagPort();
  guardStage = 9;   // in firmware.pass()
  firmware.pass();
  guardStage = 10;  // between passes
}
#else
void loop() { firmware.pass(); }
#endif
