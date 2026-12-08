// guard.cpp: the watchdog, the reset's reason and safe mode (guard.h).
#include "guard.h"

#include <Arduino.h>

extern "C" {
  extern unsigned long _flashimagelen;   // the linker's: the program's bytes in flash
}

// WDOG1's interrupt control register, which imxrt.h doesn't spell out: the
// interrupt enable (write once), its status (write 1 to clear), and how long
// before the time-out it comes, in half seconds.
#define WICR_WIE      ((uint16_t)(1u << 15))
#define WICR_WTIS     ((uint16_t)(1u << 14))
#define WICR_WICT(n)  ((uint16_t)((n) & 0xFF))

// SRC_GPR5's values: the Teensy core's fault handler writes the first before
// it reboots; guardReboot() writes ours.
#define GPR5_FAULT    0x0BAD00F1u
#define GPR5_REBOOT   0x6502B007u

#define RECORD_MAGIC  0x47524431u   // "GRD1"

struct GuardRecord {
  uint32_t magic, build, boots, watchdogResets, faultResets, warnings, haveLast;
  GuardSnapshot last;
  uint32_t check;
};

// The 128 bytes below the Teensy core's own crash record (0x2027FF80), at the
// top of RAM2, for the same reason it is there: nothing at start-up clears it,
// and the chip's boot ROM, which uses the bottom of RAM2 as it starts, never
// reaches it. RAM2 is cached, so every change is cleaned out to the memory
// itself at once.
static_assert(sizeof(GuardRecord) <= 128, "the guard's record has 128 bytes");
static GuardRecord &record = *(GuardRecord *)0x2027FF00u;
static GuardState state;
volatile uint32_t guardBatchSince = 0;
const uint32_t *volatile guardBatchFrame = nullptr;
volatile uint32_t guardStage = 0;
volatile uint32_t guardBusyClocks = 0;
volatile uint32_t guardExtra[5] = {};
static uint32_t bootCyccnt = 0;

static uint32_t checkOf(const GuardRecord &r) {
  const uint32_t *w = (const uint32_t *)&r;
  uint32_t h = 0x9E3779B9u;
  for (uint32_t i = 0; i < offsetof(GuardRecord, check) / 4; i++) h = (h ^ w[i]) * 0x01000193u;
  return h;
}

static void keep() {
  record.check = checkOf(record);
  arm_dcache_flush(&record, sizeof(record));
}

// A hash of the program as flashed: another upload, another value.
static uint32_t buildHash() {
  const uint32_t *p = (const uint32_t *)0x60000000u;
  const uint32_t words = (uint32_t)&_flashimagelen / 4u;
  uint32_t h = 2166136261u;
  for (uint32_t i = 0; i < words; i++) h = (h ^ p[i]) * 16777619u;
  return h;
}

__attribute__((always_inline)) static inline void wdogWcr(uint8_t halves) {
  // Keep SRS and WDA at 1: a 0 in either resets the chip or asserts WDOG_B. The
  // watchdog runs while the core is halted too (WDBG 0): the bootloader chip
  // keeps a debugger attached, and whether "debug mode" means attached or
  // halted is not something to find out the hard way.
  WDOG1_WCR = (uint16_t)(WDOG_WCR_WT(halves - 1) | WDOG_WCR_WDE | WDOG_WCR_WDA | WDOG_WCR_SRS);
}

// Teensyduino reboots into the bootloader 80 USB frames (about 10 ms) after a
// port is set to 134 baud (usb.c), whoever asks: the Teensy Loader app,
// teensy_reboot, a stty. The watchdog is stretched the moment it is seen, so
// it can't reset the chip while the bootloader chip takes over.
extern "C" {
#ifdef CDC_STATUS_INTERFACE
  extern uint32_t usb_cdc_line_coding[2];
#endif
#ifdef CDC2_STATUS_INTERFACE
  extern uint32_t usb_cdc2_line_coding[2];
#endif
#ifdef CDC3_STATUS_INTERFACE
  extern uint32_t usb_cdc3_line_coding[2];
#endif
}
static bool stretchedForReboot = false;
static uint32_t lastFeedMs = 0;   // the last feed by anything but busLockWait()

static bool rebootAsked() {
  bool asked = false;
#ifdef CDC_STATUS_INTERFACE
  asked = asked || usb_cdc_line_coding[0] == 134;
#endif
#ifdef CDC2_STATUS_INTERFACE
  asked = asked || usb_cdc2_line_coding[0] == 134;
#endif
#ifdef CDC3_STATUS_INTERFACE
  asked = asked || usb_cdc3_line_coding[0] == 134;
#endif
  return asked;
}

void guardFeed() {
  if (!stretchedForReboot && rebootAsked()) {
    stretchedForReboot = true;
    wdogWcr(255);   // 127.5 s, loaded by the feed below
  }
  WDOG1_WSR = 0x5555;
  WDOG1_WSR = 0xAAAA;
  lastFeedMs = millis();
}

// Hooks the release's code calls where it may wait (empty there without the
// guard): the machine's lock waiting for a slow clock's period, and an SD card
// put in while running, which SdFat starts inside loop() (each step up to 1 s).
// The lock's wait is fed for 3 s past loop()'s last feed and no longer: a
// period at 1 Hz takes 2, and a lock that never gets the bus (an access held
// on it for ever) must still end in the warning and the reset, with its record.
void busLockWait() {
  if (millis() - lastFeedMs < 3000) {
    WDOG1_WSR = 0x5555;
    WDOG1_WSR = 0xAAAA;
  }
}
void halSdSlowBegin() { guardStretch(20); }
void halSdSlowEnd() { guardRestore(); }

// The watchdog armed as the core starts, before the clocks, the memory, the
// constructors and the 300 ms wait for USB, so nothing in start-up can hang
// out of its reach. In flash: the instruction memory isn't loaded yet, and
// only registers are touched. WIE and WDE are write-once: these are their
// final values. The warning's vector comes later, in guardBegin().
extern "C" FLASHMEM void startup_early_hook(void) {
  CCM_CCGR3 |= CCM_CCGR3_WDOG1(CCM_CCGR_ON);
  WDOG1_WMCR = 0;   // the power-down counter, which would reset the chip after 16 s, off
  WDOG1_WICR = (uint16_t)(WICR_WIE | WICR_WTIS | WICR_WICT(GUARD_WARN_HALVES));
  wdogWcr(GUARD_TIMEOUT_HALVES);
  WDOG1_WSR = 0x5555;
  WDOG1_WSR = 0xAAAA;
}

// The warning, from its own vector: the frame of whatever it interrupted.
extern "C" void guardWarn(const uint32_t *frame) {
  WDOG1_WICR = (uint16_t)(WICR_WIE | WICR_WTIS | WICR_WICT(GUARD_WARN_HALVES));
  GuardSnapshot &s = record.last;
  s.lr = frame[5];
  s.pc = frame[6];
  s.xpsr = frame[7];
  s.cyccnt = ARM_DWT_CYCCNT;
  s.uptimeMs = millis();
  s.boot = record.boots;
  const uint32_t since = guardBatchSince;
  s.batchClocks = since ? s.cyccnt - since : 0;
  const uint32_t *batchFrame = guardBatchFrame;
  if ((s.xpsr & 0x1FF) == 0) {
    s.loopPc = s.pc;
    s.loopLr = s.lr;
  } else if (since && batchFrame && (batchFrame[7] & 0x1FF) == 0) {
    s.loopPc = batchFrame[6];
    s.loopLr = batchFrame[5];
  } else {
    s.loopPc = s.loopLr = 0;
  }
  s.bootMs = (s.cyccnt - bootCyccnt) / (F_CPU_ACTUAL / 1000u);
  s.stage = guardStage;
  s.busyClocks = guardBusyClocks;
  // loop()'s stack, just above its 8-word frame (the batch's copy of it, or the warning's own).
  const uint32_t *loopFrame = (s.xpsr & 0x1FF) == 0 ? frame : (since && batchFrame && (batchFrame[7] & 0x1FF) == 0 ? batchFrame : nullptr);
  for (int i = 0; i < 4; i++) s.stack[i] = loopFrame ? loopFrame[8 + i] : 0;
  for (int i = 0; i < 5; i++) s.extra[i] = guardExtra[i];
  record.haveLast = 1;
  record.warnings++;
  keep();
  state.last = s;
  state.haveLast = true;
  state.warnings = record.warnings;
  state.warningsThisBoot++;
  __asm__ volatile("dsb" ::: "memory");
}

extern "C" __attribute__((naked)) void guardWarnVector() {
  __asm__ volatile(
    "tst lr, #4\n"
    "ite eq\n"
    "mrseq r0, msp\n"
    "mrsne r0, psp\n"
    "b guardWarn\n");
}

void guardBegin() {
  bootCyccnt = ARM_DWT_CYCCNT;
  state.srsr = SRC_SRSR;
  state.gpr5 = SRC_GPR5;
  SRC_SRSR = state.srsr;   // the reset's flags are sticky: clear them, so the next boot sees only its own
  SRC_GPR5 = 0;

  const uint32_t s = state.srsr;
  const bool watchdog = (s & (SRC_SRSR_WDOG_RST_B | SRC_SRSR_WDOG3_RST_B)) != 0;
  const bool lockup = (s & SRC_SRSR_LOCKUP_SYSRESETREQ) != 0;
  const bool fault = lockup && state.gpr5 == GPR5_FAULT;
  if (watchdog) state.reason = "watchdog";
  else if (fault) state.reason = "fault";
  else if (lockup && state.gpr5 == GPR5_REBOOT) state.reason = "reboot";
  else if (lockup) state.reason = "software";
  else if (s & (SRC_SRSR_JTAG_RST_B | SRC_SRSR_JTAG_SW_RST)) state.reason = "debug";
  else if (s & (SRC_SRSR_IPP_RESET_B | SRC_SRSR_IPP_USER_RESET_B)) state.reason = "power";
  else state.reason = "other";

  state.build = buildHash();
  if (record.magic != RECORD_MAGIC || record.check != checkOf(record) || record.build != state.build) {
    memset(&record, 0, sizeof(record));
    record.magic = RECORD_MAGIC;
    record.build = state.build;
    state.fresh = true;
  }
  record.boots++;
  if (watchdog) record.watchdogResets++;
  if (fault) record.faultResets++;
  keep();

  state.safe = !state.fresh && (watchdog || fault);
  state.boots = record.boots;
  state.watchdogResets = record.watchdogResets;
  state.faultResets = record.faultResets;
  state.warnings = record.warnings;
  state.haveLast = record.haveLast != 0;
  state.last = record.last;

  // Armed already (startup_early_hook); the same values again do nothing, and
  // would arm it here if that hook had somehow not run.
  WDOG1_WICR = (uint16_t)(WICR_WIE | WICR_WTIS | WICR_WICT(GUARD_WARN_HALVES));
  wdogWcr(GUARD_TIMEOUT_HALVES);
  guardFeed();
  attachInterruptVector(IRQ_WDOG1, guardWarnVector);
  NVIC_SET_PRIORITY(IRQ_WDOG1, 0);
  NVIC_ENABLE_IRQ(IRQ_WDOG1);
}

const GuardState &guard() { return state; }

bool guardCrash(uint32_t out[7]) {
  const arm_fault_info_struct *info = (const arm_fault_info_struct *)0x2027FF80;
  if (info->len != sizeof(*info) / 4) return false;
  uint32_t crc = 0xFFFFFFFF;
  const uint32_t *p = (const uint32_t *)info, *end = p + (sizeof(*info) / 4 - 1);
  while (p < end) {
    crc ^= *p++;
    for (int i = 0; i < 32; i++) crc = (crc >> 1) ^ (crc & 1) * 0xEDB88320;
  }
  if (crc != info->crc) return false;
  out[0] = info->cfsr;
  out[1] = info->hfsr;
  out[2] = info->mmfar;
  out[3] = info->bfar;
  out[4] = info->ret;
  out[5] = info->xpsr;
  out[6] = info->time;
  return true;
}

void guardClear() {
  record.watchdogResets = record.faultResets = record.warnings = record.haveLast = 0;
  memset(&record.last, 0, sizeof(record.last));
  keep();
  state.watchdogResets = state.faultResets = state.warnings = state.warningsThisBoot = 0;
  state.haveLast = false;
}

void guardLeaveSafe() { state.safe = false; }

void guardStretch(uint8_t halves) {
  wdogWcr(halves);
  guardFeed();   // the new time-out is loaded by a feed
}

void guardRestore() {
  if (!stretchedForReboot) wdogWcr(GUARD_TIMEOUT_HALVES);   // never shortened again once the bootloader is on its way
  guardFeed();
}

void guardBootloader() {
  wdogWcr(255);   // 127.5 s, loaded by the feed
  guardFeed();
  __asm__ volatile("dsb" ::: "memory");
  _reboot_Teensyduino_();
}

void guardReboot() {
  SRC_GPR5 = GPR5_REBOOT;
  __asm__ volatile("dsb" ::: "memory");
  SCB_AIRCR = 0x05FA0004;
  for (;;) {}
}
