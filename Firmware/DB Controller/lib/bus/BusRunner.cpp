#include "BusRunner.h"

// A stopped runner looks for a start every millisecond.
#define IDLE_WAKE (BUS_CPU_HZ / 1000u)

void BusRunner::begin() {
  pins.begin();
  state = STOPPED;
  startWanted = stopWanted = false;
  extOpen = owed = held = false;
  setFrequency(machine.getFrequency());
}

void BusRunner::setFrequency(uint32_t hertz) {
  if (state != STOPPED) return;
  if (hertz < 1) hertz = 1;
  if (hertz > 1000000) hertz = 1000000;
  P = BUS_CPU_HZ / hertz;
  addrBy = busAddrBy(P);
  latchAt = busLatchAt(P);
  machine.setFrequency(hertz);
}

void BusRunner::run(uint64_t cycles, bool instruction) {
  budget = cycles;
  toInstruction = instruction;
  ranOne = false;
  stopWanted = false;
  if (state == STOPPED) startWanted = true;
}

bool BusRunner::stopDue() const {
  return stopWanted || budget == 0 || (toInstruction && ranOne && (machine.pins.ctrl & W65C02_SYNC));
}

// The time to be woken at: t, or sooner if an idle is owed sooner.
uint32_t BusRunner::wake(uint32_t t) const {
  if (owed && (int32_t)(idleAt - t) < 0) return idleAt;
  return t;
}

FASTRUN void BusRunner::idleNow() {
  if (until(idleBy) < 0) lateIdles++;
  pins.putIdle();
  owed = false;
  held = false;
}

FASTRUN void BusRunner::endCycle(uint8_t data, uint8_t lines, bool external) {
  machine.endCycle(data, lines);
  busTraceCycle(B, external);
  busSpendCycle();
  B++;
  cyclesRun++;
  ranOne = true;
  if (budget != BUS_FOREVER) budget--;
}

FASTRUN uint32_t BusRunner::batch() {
  batches++;
  const uint32_t entered = busNow();
  if (state == STOPPED) {
    if (!startWanted) return busNow() + IDLE_WAKE;
    startWanted = false;
    const uint32_t at = busNow() + BUS_START_DELAY;
    t0 = at - P * B;
    busPhi2Start(P, at);
    state = RUNNING;
  }
  machine.takeEvents();

  for (;;) {
    // An external cycle half done: IRQB and NMIB while it waits, then its
    // byte and RDY before PHI2 falls.
    if (extOpen) {
      if (!extLinesTaken) {
        extLines = pins.lines();
        extLinesTaken = true;
      }
      const uint32_t at = extStart + latchAt;
      if (until(at) > (int32_t)BUS_WAIT_MAX) return wake(at - BUS_MARGIN);
      busWaitUntil(at);
      if (until(extStart + P) <= 0) lateLatches++;
      uint8_t data;
      const bool rdy = pins.latch(data);
      extOpen = false;
      owed = true;
      idleAt = extStart + P + BUS_ADDR_AT;
      idleBy = extStart + P + P / 2 - BUS_IDLE_SETUP;
      held = !rdy;
      // Ending the cycle takes up to BUS_END_MAX. If that could run past the
      // idle's deadline, the idle goes out first.
      if (!held && until(idleBy) < (int32_t)BUS_END_MAX) {
        busWaitUntil(idleAt);
        idleNow();
      }
      endCycle(data, (uint8_t)((extLines & ~W65C02_RDY) | (rdy ? W65C02_RDY : 0)), true);
      continue;
    }

    // Long enough: loop()'s turn, with the bus left idle.
    if ((uint32_t)(busNow() - entered) > BUS_BATCH_MAX) {
      if (owed) {
        if (until(idleAt) > (int32_t)BUS_WAIT_MAX) return wake(idleAt - BUS_MARGIN);
        busWaitUntil(idleAt);
        idleNow();
      }
      yields++;
      return busNow() + BUS_YIELD;
    }

    if (stopDue()) {
      // PHI2 stops in the low half that starts period B, once every cycle run
      // has had its period.
      const uint32_t s = start(B);
      if (until(s + BUS_ADDR_AT) > (int32_t)BUS_WAIT_MAX) return wake(s - BUS_MARGIN);
      busWaitUntil(s + BUS_ADDR_AT);
      const int32_t late = -until(s + P / 2 - BUS_STOP_SETUP);
      if (late > 0) {
        // Too late for this low half: PHI2 makes more periods first, idle ones.
        if (owed) idleNow();
        const uint32_t skip = ((uint32_t)-until(s + P / 2 - BUS_STOP_SETUP) + P - 1) / P;
        busTraceMove(B, B + skip, BUS_MOVE_STOP);
        B += skip;
        moves += skip;
        continue;
      }
      busPhi2Stop();
      busTraceStop(B);
      if (owed) {
        busWaitUntil(idleAt);
        idleNow();
      }
      state = STOPPED;
      stopWanted = false;
      budget = 0;
      toInstruction = false;
      ranOne = false;
      return busNow() + IDLE_WAKE;
    }

    const bool external = machine.cycleExternal();
    const uint32_t s = start(B);

    // The last external access is still on the bus. The next external cycle's
    // own access takes its place; anything else puts the idle out first, when
    // it is due, or now if the cycle might run past its deadline.
    if (owed && !(external && B == extB + 1)) {
      const int32_t toIdle = until(idleAt);
      if (toIdle <= 0) {
        idleNow();
      } else if (external || until(idleBy) < (int32_t)BUS_INTERNAL_MAX) {
        if (toIdle > (int32_t)BUS_WAIT_MAX) return wake(idleAt - BUS_MARGIN);
        busWaitUntil(idleAt);
        idleNow();
      }
      // Otherwise, a slow clock: it stays owed, and wake() keeps its time.
    }

    if (external) {
      const uint16_t address = machine.pins.addr;
      const uint8_t ctrl = machine.cycleCtrl();
      const uint8_t data = machine.pins.data;

      if (owed && held && address == onAddress && ctrl == onCtrl && ((ctrl & W65C02_RWB) || data == onData)) {
        // RDY held it: the access never left the bus. Its byte is taken in
        // this period, or in the first whose moment hasn't passed.
        const int32_t late = -until(s + latchAt);
        if (late > 0) {
          const uint32_t skip = ((uint32_t)late + P - 1) / P;
          busTraceMove(B, B + skip, BUS_MOVE_HELD);
          B += skip;
          moves += skip;
        }
        owed = false;
        extOpen = true;
        extLinesTaken = false;
        extStart = start(B);
        extB = B;
        busTraceClaim(B, address, ctrl, data);
        continue;
      }

      const int32_t ahead = until(s);
      if (ahead + (int32_t)BUS_ADDR_AT > (int32_t)BUS_WAIT_MAX) return wake(s - BUS_MARGIN);
      if (-ahead > (int32_t)addrBy) {
        // Too late for its period: it moves to the first it can make, with
        // the bus idle meanwhile.
        if (owed) idleNow();
        const uint32_t skip = ((uint32_t)(-until(s) - (int32_t)addrBy) + P - 1) / P;
        busTraceMove(B, B + skip, BUS_MOVE_ADDRESS);
        B += skip;
        moves += skip;
        continue;
      }
      busWaitUntil(s + BUS_ADDR_AT);
      pins.putAccess(address, ctrl, data);
      owed = false;
      held = false;
      onAddress = address;
      onCtrl = ctrl;
      onData = data;
      extOpen = true;
      extLinesTaken = false;
      extStart = s;
      extB = B;
      externals++;
      busTraceClaim(B, address, ctrl, data);
      continue;
    }

    // An internal cycle, up to BUS_LEAD ahead.
    if (until(s) > (int32_t)BUS_LEAD) return wake(s - BUS_LEAD / 2);
    const bool resb = (machine.cycleCtrl() & W65C02_RESB) != 0;
    if (resb != pins.resbHigh()) {
      // RESB changes with this cycle, in its period's low half.
      if (until(s + BUS_ADDR_AT) > (int32_t)BUS_WAIT_MAX) return wake(s + BUS_ADDR_AT - BUS_MARGIN);
      busWaitUntil(s + BUS_ADDR_AT);
      pins.putResb(resb);
    }
    endCycle(0xFF, pins.lines(), false);
  }
}
