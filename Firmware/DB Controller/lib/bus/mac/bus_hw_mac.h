/*
 * bus_hw_mac.h: the pin code's hardware on the Mac is a model of the DEV Board,
 * set with busUseHardware(). Each call goes to it; it keeps the time, makes
 * PHI2, plays the cards on the far side, and checks every rule as it goes
 * (devsim/board/DevBoard.h).
 */
#ifndef _BUS_HW_MAC_H
#define _BUS_HW_MAC_H

#include <stdint.h>

class BusHardware {
  public:
    virtual ~BusHardware() = default;

    virtual uint32_t now() = 0;
    virtual void waitUntil(uint32_t t) = 0;
    virtual void writeDR(uint8_t port, uint32_t value) = 0;
    virtual void writeGDIR(uint8_t port, uint32_t value) = 0;
    virtual uint32_t readPSR(uint8_t port) = 0;
    virtual void phi2Start(uint32_t period, uint32_t at) = 0;
    virtual void phi2Stop() = 0;
    virtual void nmiEdgeInit() = 0;
    virtual bool nmiEdge() = 0;
    virtual bool phi2High() = 0;

    // What the pin code meant, for the model's checks.
    virtual void traceCycle(uint32_t period, bool external) = 0;               // a core cycle ended
    virtual void traceClaim(uint32_t period, uint16_t address, uint8_t ctrl, uint8_t data) = 0;  // an external access goes out
    virtual void traceMove(uint32_t from, uint32_t to, uint8_t why) = 0;      // a cycle moved: BUS_MOVE_...
    virtual void traceStop(uint32_t period) = 0;                              // PHI2 stopped at this period's start
    // The time the core and the stand-ins take for a cycle, which the model
    // adds to its clock.
    virtual void spendCycle() = 0;
    // The pin code's own work for one change of the bus (BusPins::put), beyond its register accesses.
    virtual void spendPinCode() {}
};

extern BusHardware *busHardware;
static inline void busUseHardware(BusHardware *hardware) { busHardware = hardware; }

static inline uint32_t busNow() { return busHardware->now(); }
static inline void busWaitUntil(uint32_t t) { busHardware->waitUntil(t); }
static inline void busWriteDR(uint8_t port, uint32_t value) { busHardware->writeDR(port, value); }
static inline void busWritePort(uint8_t port, uint32_t, uint32_t to) { busHardware->writeDR(port, to); }
static inline void busWriteGDIR(uint8_t port, uint32_t value) { busHardware->writeGDIR(port, value); }
static inline uint32_t busReadPSR(uint8_t port) { return busHardware->readPSR(port); }
static inline void busPhi2Start(uint32_t period, uint32_t at) { busHardware->phi2Start(period, at); }
static inline void busPhi2Stop() { busHardware->phi2Stop(); }
static inline void busPadsInit() {}
static inline void busNmiEdgeInit() { busHardware->nmiEdgeInit(); }
static inline bool busNmiEdge() { return busHardware->nmiEdge(); }
static inline bool busPhi2High() { return busHardware->phi2High(); }
// One thread on the Mac: a batch never runs during loop()'s work.
static inline void busBatchesMask() {}
static inline void busBatchesUnmask() {}

static inline void busTraceCycle(uint32_t period, bool external) { busHardware->traceCycle(period, external); }
static inline void busTraceClaim(uint32_t period, uint16_t address, uint8_t ctrl, uint8_t data) {
  busHardware->traceClaim(period, address, ctrl, data);
}
static inline void busTraceMove(uint32_t from, uint32_t to, uint8_t why) { busHardware->traceMove(from, to, why); }
static inline void busTraceStop(uint32_t period) { busHardware->traceStop(period); }
static inline void busSpendCycle() { busHardware->spendCycle(); }
static inline void busSpendPinCode() { busHardware->spendPinCode(); }
static inline uint32_t busRtcTicks() { return 0; }

#endif
