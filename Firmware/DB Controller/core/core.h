/*
 * core.h: the core build (pio run -e devboard_core): the first rung of phase 8's
 * ladder (DEV.md, ruling 25). Only the 6502 core, its RAM and ROM, the batches
 * that run it against PHI2, and the agent, on the Teensy's one USB serial port.
 * No SD card, no PSRAM, no stand-in cards, no cart, no USB host, no network, no
 * menu. Each later rung adds one of those back.
 *
 * The machine is lib/machine's, with every stand-in switched off: RAM $0000-$7FFF
 * and ROM $A000-$FFFF inside, the I/O windows $8000-$9FFF on the bus. The
 * batches are lib/bus's BusRunner, from the PIT, as in the release, but at
 * priority 16, under the watchdog's warning (guard.h).
 *
 * What runs (a workload):
 *   klaus  Klaus Dormann's functional test, then his 65C02 extended-opcode test,
 *          over and over, each from a fresh copy: 97 and 67 s at 1 MHz. A trap
 *          at either's success address is a pass, any other trap a failure.
 *   bios   BIOS 1.8 in ROM, RAM cleared: the real boot, its I/O on the bus. In the
 *          SD rung, from the card's /ROMs/BIOS.bin when it is there.
 *   idle   nothing: PHI2 stopped, the bus idle.
 *
 * THE RUNGS these files build (platformio.ini):
 *   devboard_core     rung 1, the core alone
 *   devboard_core_sd  rung 3, the SD card added (DBC_CORE_SD): started as the
 *                     release starts it, asked whether it is there every half
 *                     second as the release asks, and the BIOS read from it
 *   devboard_core_cards  rung 4, the stand-in cards added too (DBC_CORE_CARDS):
 *                     the RAM Card (in RAM: no PSRAM yet), RTC, Storage (on the
 *                     card's Storage.bin), Serial and GPIO Cards inside, as the
 *                     release has them by default, served by machine.service()
 *                     every pass as the release serves them. The Serial Card's
 *                     console has no port of its own yet: the agent's `console`
 *                     reads what it printed and `type` types to it; it is
 *                     emptied into memory every pass, so unlike the release it
 *                     never sends on USB or holds the 6502 up (a later rung's).
 *                     Klaus's tests never touch $8000-$9FFF: on this rung only
 *                     the BIOS uses the cards, and only BASIC's LOAD, SAVE,
 *                     BLOAD and BSAVE reach the SD card through them, so its
 *                     soaks are the BIOS's, with storage used
 *                     (bench/core.mjs soak --workload storage)
 *   devboard_core_usbhost  rung 6, USB host added too (DBC_CORE_USBHOST): begun
 *                     as the release begins it, its work done every pass and
 *                     the keyboard's and joysticks' events given to the GPIO
 *                     Card as the release does (lib/hal/teensy/hal_usbhost_teensy.cpp)
 *   devboard_core_net  rung 7, the network added too (DBC_CORE_NET): QNEthernet
 *                     begun on the first pass, polled every pass, listening on
 *                     port 80 once it has an address, and connections taken, as
 *                     the release's NetServer does (lib/hal/teensy/hal_net_teensy.cpp),
 *                     last in the pass; but taken and closed, with no command
 *                     layer behind them yet (keep browsers off it while it
 *                     soaks). Without a cable it never gets an address, so it
 *                     never listens: it tests the stack's start and idle work.
 *                     QNEthernet also moves the build's memory: the fast code
 *                     memory grows from 4 blocks to 8 (the release has 9) and
 *                     the machine's address moves, so a stall first seen here
 *                     isn't the network's alone until that is ruled out
 *   devboard_core_ports  rung 8, the release's three USB serial ports
 *                     (DBC_CORE_PORTS, USB_TRIPLE_SERIAL, lib/hal/teensy/hal_teensy.cpp):
 *                     the agent on the third, through the release's port
 *                     calls; the Serial Card's console on the second, as the
 *                     release's Firmware::pass() runs it, held up when nobody
 *                     reads it; hal_poll() every pass; the first, the menu's,
 *                     enumerated but unused
 */
#ifndef _CORE_H
#define _CORE_H

#include <stdint.h>

#include "../lib/bus/BusRunner.h"
#include "../lib/machine/machine.h"

enum Workload : uint8_t { WORK_IDLE, WORK_KLAUS, WORK_BIOS };
const char *workloadName(Workload w);

// Something a soak should hear about, kept in a ring for `anomalies`.
struct Anomaly {
  char kind[10];      // boot, gap, nobatch, slow, warn, fail, lost
  uint32_t uptimeMs;  // since this boot
  uint32_t cyccnt;    // the cycle counter, for anything tied to its wrap
  uint32_t value;     // the gap in us, the rate, the PC...
  uint32_t extra;
};
#define CORE_ANOMALIES 32

struct CoreStats {
  // Each whole second the runner ran throughout: the slowest, the busiest, and
  // how many fell short of the clock by more than 0.1%.
  uint32_t seconds = 0, slowSeconds = 0;
  uint32_t minRate = UINT32_MAX, lastRate = 0;
  uint32_t maxBusyPermille = 0, lastBusyPermille = 0;
  // The longest between two passes of loop(), and when it ended.
  uint32_t maxGapUs = 0, maxGapAtCyccnt = 0, maxGapAtMs = 0;
  uint32_t noBatch = 0;   // 50 ms running with no batch
  // Klaus's tests.
  uint32_t passes[2] = {0, 0}, failures = 0, lost = 0;
  uint16_t lastFailPc = 0;
  uint8_t lastFailTest = 0, lastFailCase = 0;
  uint32_t anomalyCount = 0;   // ever, this boot
};

// A batch that started late (main.cpp's recorder): by how much, and the code
// it interrupted.
struct CoreLate {
  uint32_t clocks;       // after the time it was due
  uint32_t pc, lr, xpsr; // the interrupted code; xpsr & 0x1FF: 0 is loop(), 16 + n IRQ n
  uint32_t cyccnt;       // when it started
  uint32_t progClocks;   // how long the batch before took to set the PIT (its writes and barrier)
};
#define CORE_LATES 16
#define CORE_LATE_CLOCKS 6000u   // 10 us: on the core rung the latest is about 1 us
extern volatile CoreLate coreLate[CORE_LATES];
extern volatile uint32_t coreLateCount;
extern volatile uint32_t coreLongestBatch, coreLongestBatchAt;
extern volatile uint16_t coreLongestBatchPc, coreLongestBatchAddr;

extern Machine machine;
extern BusRunner runner;
extern CoreStats stats;
extern Anomaly anomalies[CORE_ANOMALIES];
extern volatile bool coreHangInBatch;

// The workload, started from the beginning (or stopped). Takes effect over the
// next passes: the runner stops, the images are copied, it runs again.
void coreStart(Workload w);
Workload coreWorkload();
bool coreLoading();
uint8_t coreKlausTest();         // 0 functional, 1 extended
uint64_t coreCyclesSinceLoad();
void coreSetFrequency(uint32_t hertz);
uint32_t coreFrequency();
const char *coreRomSource();     // "flash", or "sd" (the SD rung's BIOS from the card)
uint32_t coreRomCrc();           // CRC-32 of the ROM as loaded
bool coreRomIsBuiltInBios();     // the ROM is byte for byte the BIOS 1.8 in flash
// The SD rung's control: the card left alone (not asked, the BIOS from flash), the same build.
void coreSdPolling(bool on);
bool coreSdPolling();
bool coreRungStarted();          // the rung's own parts begun (never in safe mode)
void coreAnomaly(const char *kind, uint32_t value, uint32_t extra = 0);
void coreClearStats();
#ifdef DBC_CORE_CARDS
// The Serial Card's console: the last of what the 6502 printed, and how much
// in all; and bytes typed to it.
uint32_t coreConsole(char *out, uint32_t size);
uint32_t coreConsoleTotal();
bool coreType(const char *text);
extern uint32_t coreServiceMaxUs;   // the longest machine.service() pass, us
#endif
#ifdef DBC_CORE_NET
uint32_t coreNetAddress();          // IPv4 as 0xaabbccdd, 0 without one
const char *coreNetState();         // "off", "no hardware", "started", "listening"
#endif

// The agent: a line in, a line of JSON out, on the USB serial port.
void agentPoll();

#endif
