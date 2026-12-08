/*
 * guard.h: the core build's safety net, so that no hang needs a hand on the board.
 *
 * WDOG1, the i.MX RT's own watchdog, resets the whole chip if loop() stops for
 * two seconds: a batch that never ends, a wait on a bus that never answers, a
 * fault (the Teensy core's fault handler reboots after 8 s; the watchdog comes
 * first). Half a second without loop() first raises the watchdog's warning
 * interrupt, at priority 0, above the batches (16): it records the code it
 * interrupted (its PC, LR and exception number) and lets it go on. If loop()
 * comes back in time, the warning is all that happens.
 *
 * After a reset by the watchdog or by the core's fault handler, the board starts
 * in SAFE MODE: USB and the agent only, the bus idle with RESB low, nothing
 * run. Uploads then work as they do on any healthy Teensy, and `start` runs the
 * machine again. A new build (another flash image) always starts normally.
 *
 * The bootloader is entered through guardBootloader(), which first stretches
 * the watchdog to its longest (127.5 s), so it can never reset the chip while
 * the bootloader chip takes over.
 *
 * What is kept through a reset sits at the top of RAM2, which a reset leaves
 * alone and a power cycle doesn't: the boots, the resets, the warnings and the
 * last warning's record, all for the build that is flashed.
 */
#ifndef _CORE_GUARD_H
#define _CORE_GUARD_H

#include <stdint.h>

#define GUARD_TIMEOUT_HALVES 4   // 2.0 s without loop(): the chip resets
#define GUARD_WARN_HALVES    3   // 1.5 s before that, at 0.5 s: the warning

// The code the warning interrupted.
struct GuardSnapshot {
  uint32_t pc, lr, xpsr;   // xpsr's low 9 bits: 0 is loop(), 16 + n is IRQ n (the batches' PIT is 138)
  uint32_t cyccnt;         // the cycle counter then
  uint32_t uptimeMs;       // since this boot
  uint32_t boot;           // which boot it was in
  uint32_t batchClocks;    // how long the batch under way had run (0: none). A batch caught by
                           // chance while loop() hangs has run microseconds; a hung one, 0.5 s
  uint32_t loopPc, loopLr; // where loop() was: the code the batch interrupted, from its frame,
                           // when the warning caught a batch; the same as pc and lr when it caught loop()
  uint32_t bootMs;         // the real time since guardBegin(), by the cycle counter: unlike uptimeMs
                           // (millis(), SysTick's, priority 32), no interrupt can hold it back
  uint32_t stage;          // guardStage then: how far set-up had got (the firmware numbers its steps)
  uint32_t stack[4];       // loop()'s stack just above its frame: return addresses name its callers
  uint32_t busyClocks;     // the batches' clocks since boot, from guardBusyClocks (0 if none kept)
  uint32_t extra[5];       // the firmware's own, from guardExtra[] (the guarded release: the batch
                           // engine's period, externals, yields, last wake ahead in clocks, batches)
};

// The firmware's running total of clocks spent in batches, and its own words,
// for the warning.
extern volatile uint32_t guardBusyClocks;
extern volatile uint32_t guardExtra[5];

// The firmware's own steps, for the warning's record (0 before any).
extern volatile uint32_t guardStage;

// The batches' vector sets this to the cycle counter (with bit 0 set) as it
// starts and to 0 as it ends, so the warning can tell a hung batch from one
// it merely caught.
extern volatile uint32_t guardBatchSince;
// And the frame of the code it interrupted, for the same time.
extern const uint32_t *volatile guardBatchFrame;

struct GuardState {
  bool safe = false;            // this boot is in safe mode
  bool fresh = false;           // the first boot of a new build
  uint32_t srsr = 0, gpr5 = 0;  // the reset controller's status, and SRC_GPR5, as this boot found them
  const char *reason = "";      // why the chip last reset: power, watchdog, fault, reboot, software, debug, other
  uint32_t build = 0;           // a hash of the flash image
  uint32_t boots = 0;           // since this build was flashed, this one included
  uint32_t watchdogResets = 0, faultResets = 0;
  uint32_t warnings = 0;        // since this build was flashed
  uint32_t warningsThisBoot = 0;
  bool haveLast = false;
  GuardSnapshot last;           // the latest warning
};

// First thing in setup(): why the chip reset, safe mode or not, and the
// warning's vector. The watchdog itself is armed long before, in the core's
// startup_early_hook (guard.cpp), so a hang anywhere in start-up is caught too.
void guardBegin();
// Every pass of loop(), and in anything of loop()'s that could take long.
void guardFeed();
const GuardState &guard();
// The counts and the last warning forgotten.
void guardClear();
// The Teensy core's own crash record (its fault handler writes it at
// 0x2027FF80, kept through a reset), if one is there and whole: its CFSR,
// HFSR, MMFAR, BFAR, the faulting PC and xPSR, and the RTC's time. False if none.
bool guardCrash(uint32_t out[7]);
// Leave safe mode for this boot.
void guardLeaveSafe();
// Something known to take long (starting the SD card): the watchdog's time-out
// lengthened to `halves` half seconds, then put back.
void guardStretch(uint8_t halves);
void guardRestore();
// The bootloader (an upload), with the watchdog stretched to 127.5 s first.
[[noreturn]] void guardBootloader();
// A plain restart, which comes back in normal mode.
[[noreturn]] void guardReboot();

#endif
