/*
 * bus_hw.h: the few things the pin code does to the Teensy, and nothing else.
 *
 *   busNow()               the CPU's cycle counter (ARM_DWT_CYCCNT), wrapping
 *   busWaitUntil(t)        spin until the counter reaches t
 *   busWriteDR(port, v)    a GPIO port's output register, whole
 *   busWriteGDIR(port, v)  a GPIO port's direction register, whole (1 = out)
 *   busReadPSR(port)       a GPIO port's pins as they stand
 *   busPhi2Start(P, at)    PHI2 runs: low until at + P/2, then a period of P
 *                          clocks, from QuadTimer 2 on pin 13. PHI2 was stopped
 *   busPhi2Stop()          PHI2 stops, held low. Called in a low half
 *   busPadsInit()          the bus pins' pads set to GPIO, directions untouched
 *   busNmiEdgeInit()       NMIB's pin latches each falling edge (the GPIO's
 *                          interrupt status bit, with the interrupt masked)
 *   busNmiEdge()           true if NMIB has fallen since the last call; clears it
 *   busPhi2High()          PHI2's pin as it stands (selftest's check of its phase)
 *   busBatchesMask()       no batch starts until busBatchesUnmask(): loop()'s
 *   busBatchesUnmask()     changes to the machine (BusRunner::lock)
 *
 * NMIB is an edge, and the core reads the lines only when it reaches a cycle,
 * which a short pulse could fall between; the latch keeps it.
 *
 * The ports are BUS_GPIO6 to BUS_GPIO9 (devboard.h). The pin code keeps its own
 * copy of every output and direction register, so it never reads one back.
 *
 * Two versions: the Teensy's, which are register accesses and compile to a few
 * instructions each (teensy/bus_hw_teensy.h), and the Mac's, which call a model of
 * the DEV Board (bus_hw_mac.h). The busTrace and busSpend calls tell the Mac's model
 * what the pin code meant, so it can check what the cards saw against it; on
 * the Teensy they are empty.
 */
#ifndef _BUS_HW_H
#define _BUS_HW_H

#include <stdint.h>
#include "devboard.h"

// Why a cycle moved to a later period: it was too late for the address, for a
// held access's byte, or for stopping PHI2 in a low half; or the core had
// fallen further behind PHI2 than BUS_BEHIND_MAX.
enum : uint8_t { BUS_MOVE_ADDRESS, BUS_MOVE_HELD, BUS_MOVE_STOP, BUS_MOVE_BEHIND };

#if defined(__IMXRT1062__)
#include "teensy/bus_hw_teensy.h"
#else
#include "mac/bus_hw_mac.h"
#endif

#endif
