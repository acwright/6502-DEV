// bus_hw_teensy.cpp: PHI2 from QuadTimer 2, and the bus pins' pads.
#include "bus_hw_teensy.h"

#include <Arduino.h>

#include "../timing.h"

static constexpr uint32_t owned(uint8_t port) {
  uint32_t m = 0;
  for (int b = 0; b < 16; b++) {
    if (DEV_ADDRESS[b].port == port) m |= 1u << DEV_ADDRESS[b].bit;
  }
  if (port == BUS_GPIO6) m |= DEV_DATA_MASK | DEV_RESB_MASK;
  if (port == BUS_GPIO7) m |= DEV_RWB_MASK | DEV_SYNC_MASK | DEV_PHI2_MASK;
  return m;
}
const uint32_t busOwned[BUS_PORTS] = { owned(BUS_GPIO6), owned(BUS_GPIO7), owned(BUS_GPIO8), owned(BUS_GPIO9) };

__attribute__((weak)) void busLockWait() {}

// The Teensy's pins: the bus's outputs and its inputs (devboard.h).
static const uint8_t OUTPUT_PINS[] = { 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 24, 25, 30, 31,   // A0-A15
                                       19, 18, 14, 15, 40, 41, 17, 16,                          // D0-D7
                                       38, 32, 37, 13 };                                        // RESB RWB SYNC PHI2
static const uint8_t INPUT_PINS[] = { 33, 34, 36, 35 };                                         // IRQB NMIB RDY BE

// GPIO, fast port (the core's start-up chose GPIO6-9), the strongest drive;
// inputs with hysteresis and the pad's 22k pull-up. On the DEV Board U6 drives
// the inputs and the bus side has its own 10k pull-ups, so the pad's changes
// nothing there; on a Teensy with nothing on its pins they would float, and a
// floating RDY reads low and holds every external cycle, a floating IRQB or
// NMIB makes interrupts that aren't there (found on the loose Teensy,
// 2026-12-07). Directions are left as they are.
void busPadsInit() {
  for (uint8_t pin : OUTPUT_PINS) {
    *digital_pin_to_info_PGM[pin].pad = IOMUXC_PAD_DSE(7) | IOMUXC_PAD_SPEED(2);
    *digital_pin_to_info_PGM[pin].mux = 5 | 0x10;
  }
  for (uint8_t pin : INPUT_PINS) {
    *digital_pin_to_info_PGM[pin].pad = IOMUXC_PAD_DSE(7) | IOMUXC_PAD_HYS | IOMUXC_PAD_PKE | IOMUXC_PAD_PUE | IOMUXC_PAD_PUS(3);
    *digital_pin_to_info_PGM[pin].mux = 5 | 0x10;
  }
}

// The timer's ticks are the CPU's clocks / 4 (150 MHz from 600), so a half
// period of P/2 clocks is P/8 ticks. Up to 65,536 ticks (1,145 Hz and up),
// channel 0 counts them itself. Below that, channel 1 divides first: it
// toggles every d1 ticks, so it rises every 2*d1, and channel 0 counts those
// rises, toggling every d0, for a half period of 2*d1*d0 ticks, exactly.
// Each speed in Control.h's list divides exactly one way or the other.
static bool phi2Divide(uint32_t period, uint16_t &comp0, uint16_t &comp1, bool &cascade) {
  const uint32_t half = period / 8;
  if (half == 0 || period % 8) return false;
  if (half <= 65536u) {
    comp0 = (uint16_t)(half - 1);
    cascade = false;
    return true;
  }
  for (uint32_t d1 = 2; d1 <= 65536u; d1++) {
    if (half % (2 * d1) == 0 && half / (2 * d1) <= 65536u) {
      comp1 = (uint16_t)(d1 - 1);
      comp0 = (uint16_t)(half / (2 * d1) - 1);
      cascade = true;
      return true;
    }
  }
  return false;
}

// The clocks between the write that enables the timer and its counting: set
// from selftest's PHI2 phase on the DEV Board (2026-12-07), which read 85 to
// 102 clocks late with none; what is left is mostly the read's own lateness.
#define PHI2_ENABLE_LEAD 80u

FASTRUN void busPhi2Start(uint32_t period, uint32_t at) {
  uint16_t comp0 = 0, comp1 = 0;
  bool cascade = false;
  if (!phi2Divide(period, comp0, comp1, cascade)) return;

  CCM_CCGR6 |= CCM_CCGR6_QTIMER2(CCM_CCGR_ON);
  TMR2_ENBL &= ~3u;
  TMR2_CTRL0 = 0;
  TMR2_CTRL1 = 0;
  TMR2_CSCTRL0 = 0;
  TMR2_LOAD0 = 0;
  TMR2_CNTR0 = 0;
  TMR2_COMP10 = comp0;
  TMR2_CMPLD10 = comp0;
  TMR2_SCTRL0 = TMR_SCTRL_OEN | TMR_SCTRL_FORCE;            // the output low (VAL 0), and on the pin
  if (cascade) {
    TMR2_CSCTRL1 = 0;
    TMR2_LOAD1 = 0;
    TMR2_CNTR1 = 0;
    TMR2_COMP11 = comp1;
    TMR2_CMPLD11 = comp1;
    TMR2_SCTRL1 = TMR_SCTRL_FORCE | TMR_SCTRL_VAL;          // high, so its first rise is 2*d1 ticks in
    TMR2_CTRL1 = TMR_CTRL_CM(1) | TMR_CTRL_PCS(8) | TMR_CTRL_LENGTH | TMR_CTRL_OUTMODE(3);
    TMR2_CTRL0 = TMR_CTRL_CM(1) | TMR_CTRL_PCS(5) | TMR_CTRL_LENGTH | TMR_CTRL_OUTMODE(3);   // counts channel 1's rises
  } else {
    TMR2_CTRL0 = TMR_CTRL_CM(1) | TMR_CTRL_PCS(8) | TMR_CTRL_LENGTH | TMR_CTRL_OUTMODE(3);
  }
  IOMUXC_QTIMER2_TIMER0_SELECT_INPUT = 1;                   // the pin back into the timer, to read it
  IOMUXC_SW_MUX_CTL_PAD_GPIO_B0_03 = 1 | 0x10;              // pin 13: QTIMER2_TIMER0, low as the GPIO held it
  busWaitUntil(at - PHI2_ENABLE_LEAD);
  TMR2_ENBL |= cascade ? 3u : 1u;                           // low until at + P/2, then a period of P
}

FASTRUN void busPhi2Stop() {
  TMR2_ENBL &= ~3u;
  TMR2_SCTRL0 = TMR_SCTRL_OEN | TMR_SCTRL_FORCE;            // low
  IOMUXC_SW_MUX_CTL_PAD_GPIO_B0_03 = 5 | 0x10;              // back to GPIO7 bit 3, which BusPins holds low
}

#ifdef DBC_BUSLOG
// Each pattern run 64 times with interrupts off, the clocks for one pattern
// returned (the mean, rounded). Zero masks to SET, CLEAR and TOGGLE change no pin.
FASTRUN void busPinBench(uint32_t clocks[BUS_PINBENCH]) {
  volatile uint32_t sink = 0;
  IMXRT_GPIO_t *g6 = BUS_GPIO_PORT(BUS_GPIO6), *g7 = BUS_GPIO_PORT(BUS_GPIO7);
  IMXRT_GPIO_t *g8 = BUS_GPIO_PORT(BUS_GPIO8), *g9 = BUS_GPIO_PORT(BUS_GPIO9);
  const uint32_t n = 64;
  for (int k = 0; k < BUS_PINBENCH; k++) {
    __disable_irq();
    const uint32_t from = ARM_DWT_CYCCNT;
    for (uint32_t i = 0; i < n; i++) {
      switch (k) {
        case 0: break;                                                    // the loop alone
        case 1: g6->DR_TOGGLE = 0; break;                                 // one write
        case 2: g6->DR_SET = 0; g6->DR_CLEAR = 0; break;                  // a set and a clear, one port
        case 3: g6->DR_SET = 0; g6->DR_CLEAR = 0; g7->DR_SET = 0; g7->DR_CLEAR = 0;
                g8->DR_SET = 0; g8->DR_CLEAR = 0; g9->DR_SET = 0; g9->DR_CLEAR = 0; break;   // today's put, four ports
        case 4: g6->DR_TOGGLE = 0; g7->DR_TOGGLE = 0; g8->DR_TOGGLE = 0; g9->DR_TOGGLE = 0; break;   // a toggle a port
        case 5: sink = g6->PSR; break;                                    // one read
        case 6: sink = g6->GDIR; break;
        case 7: g6->GDIR = g6->GDIR; break;                               // today's direction change
        case 8: sink = TMR2_SCTRL0; break;                                // PHI2's pin, through the timer
        case 9: g6->DR_TOGGLE = 0; sink = g6->PSR; break;                 // a write, then a read
      }
    }
    const uint32_t took = ARM_DWT_CYCCNT - from;
    __enable_irq();
    clocks[k] = (took + n / 2) / n;
  }
  (void)sink;
  for (int k = 1; k < BUS_PINBENCH; k++) clocks[k] = clocks[k] > clocks[0] ? clocks[k] - clocks[0] : 0;
}
#endif
