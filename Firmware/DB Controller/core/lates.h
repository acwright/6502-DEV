/*
 * lates.h: the late-batch recorder's record, shared by the core build
 * (core/main.cpp) and the guarded release (src/main.cpp, DBC_GUARD). A batch
 * that starts more than CORE_LATE_CLOCKS after the time it was due keeps the
 * code it interrupted, from the exception frame its vector passes it; the
 * longest batch keeps the 6502's PC and last bus address.
 */
#ifndef _CORE_LATES_H
#define _CORE_LATES_H

#include <stdint.h>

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

#endif
