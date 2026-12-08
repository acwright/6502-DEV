/*
 * bus_hw_teensy.h: bus_hw.h on the Teensy 4.1. Register accesses, inline.
 *
 * GPIO6-9, the fast ports. Each port's outputs are written with DR_SET and
 * DR_CLEAR, only the bits the bus owns (busOwned), so pins on the same ports
 * that other code drives keep their levels. A direction change reads GDIR and
 * writes it back with only the bus's bits changed. Nothing after setup() may
 * call pinMode() on a pin of GPIO6-9 while the machine runs: pinMode reads and
 * writes GDIR too, and a batch between its read and its write would be undone.
 *
 * PHI2 is QuadTimer 2's channel 0 on pin 13 (bus_hw_teensy.cpp), from the
 * 150 MHz peripheral clock, which comes from the same PLL as the CPU's 600:
 * a period is exactly P CPU clocks, P/4 timer ticks.
 *
 * NMIB is GPIO7 bit 29, latching falling edges in its interrupt status bit
 * with the interrupt itself masked: nothing runs on an edge, the batches look.
 *
 * The batches run from the PIT's own vector at priority 0 (src/main.cpp).
 * busBatchesMask() keeps them out while loop() changes the machine.
 */
#ifndef _BUS_HW_TEENSY_H
#define _BUS_HW_TEENSY_H

#include <imxrt.h>
#include <stdint.h>

#include "../devboard.h"

#define BUS_GPIO_PORT(p) ((IMXRT_GPIO_t *)(IMXRT_GPIO6_ADDRESS + 0x4000u * (uint32_t)(p)))

// The bits of each port the bus owns: A0-A15, D0-D7, RESB, RWB, SYNC, PHI2.
extern const uint32_t busOwned[BUS_PORTS];

static inline uint32_t busNow() { return ARM_DWT_CYCCNT; }
static inline void busWaitUntil(uint32_t t) {
  while ((int32_t)(t - ARM_DWT_CYCCNT) > 0) {}
}

static inline void busWriteDR(uint8_t port, uint32_t value) {
  IMXRT_GPIO_t *g = BUS_GPIO_PORT(port);
  const uint32_t own = busOwned[port];
  g->DR_SET = value & own;
  g->DR_CLEAR = ~value & own;
}

// A port from one state to the next, in one write: DR_TOGGLE flips exactly the
// bits that change, so other code's pins on the port are never touched. Both
// values hold only the bus's bits.
static inline void busWritePort(uint8_t port, uint32_t from, uint32_t to) {
  BUS_GPIO_PORT(port)->DR_TOGGLE = from ^ to;
}

static inline void busWriteGDIR(uint8_t port, uint32_t value) {
  IMXRT_GPIO_t *g = BUS_GPIO_PORT(port);
  const uint32_t own = busOwned[port];
  g->GDIR = (g->GDIR & ~own) | (value & own);
}

static inline uint32_t busReadPSR(uint8_t port) { return BUS_GPIO_PORT(port)->PSR; }

void busPhi2Start(uint32_t period, uint32_t at);
#ifdef DBC_BUSLOG
// The 32,768 Hz real-time counter's low bits: a clock that isn't the CPU's.
static inline uint32_t busRtcTicks() { return SNVS_HPRTCLR; }
// The diagnostic build's timing of the pin registers, in CPU clocks for each
// pattern (see bus_hw_teensy.cpp). Writes only zero masks: no pin changes.
#define BUS_PINBENCH 10
void busPinBench(uint32_t clocks[BUS_PINBENCH]);
#endif
void busPhi2Stop();
void busPadsInit();
// Called while BusRunner::lock() waits for a batch (up to two periods: 2 s at
// 1 Hz): empty, but a build with a watchdog feeds it here (core/guard.cpp).
void busLockWait();

// Pin 13 through the timer's own input (the pad's SION): GPIO can't read it
// while the timer drives it.
static inline bool busPhi2High() { return (TMR2_SCTRL0 & TMR_SCTRL_INPUT) != 0; }

static inline void busNmiEdgeInit() {
  GPIO7_IMR &= ~DEV_NMIB_MASK;                       // never an interrupt
  GPIO7_EDGE_SEL &= ~DEV_NMIB_MASK;
  GPIO7_ICR2 = (GPIO7_ICR2 & ~(3u << 26)) | (3u << 26);   // bit 29: falling edge
  GPIO7_ISR = DEV_NMIB_MASK;                         // nothing latched yet
}

static inline bool busNmiEdge() {
  if (!(GPIO7_ISR & DEV_NMIB_MASK)) return false;
  GPIO7_ISR = DEV_NMIB_MASK;
  return true;
}

static inline void busBatchesMask() {
  NVIC_DISABLE_IRQ(IRQ_PIT);
  __asm__ volatile("dsb\n isb" ::: "memory");
}
static inline void busBatchesUnmask() { NVIC_ENABLE_IRQ(IRQ_PIT); }

// The Mac's model is told what the code meant; the Teensy has no model.
static inline void busTraceCycle(uint32_t, bool) {}
static inline void busTraceClaim(uint32_t, uint16_t, uint8_t, uint8_t) {}
static inline void busTraceMove(uint32_t, uint32_t, uint8_t) {}
static inline void busTraceStop(uint32_t) {}
static inline void busSpendCycle() {}
static inline void busSpendPinCode() {}

#endif
