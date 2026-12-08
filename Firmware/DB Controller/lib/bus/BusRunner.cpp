#include "BusRunner.h"

#ifdef DBC_BUSLOG
volatile uint8_t dbcStage = 0;
#endif

// The diagnostic build tags each of batchInner's returns and waits with a number.
#ifdef DBC_BUSLOG
#define MARK(n) mark(n)
#else
#define MARK(n) ((void)0)
#endif
#ifdef DBC_BUSLOG
#define BUSLOG_RET(n, value) ((site = (n)), (value))
#else
#define BUSLOG_RET(n, value) (value)
#endif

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
#ifdef DBC_BUSLOG
  const uint32_t logFrom = busNow();
#endif
  pins.putIdle();
#ifdef DBC_BUSLOG
  const uint32_t logTo = busNow();
  if (logIdleSlot >= 0) {
    busLog[logIdleSlot].idleFrom = (int16_t)(logFrom - extStart);
    busLog[logIdleSlot].idle = (int16_t)(logTo - extStart);
    logIdleSlot = -1;
  }
#endif
  owed = false;
  held = false;
}

FASTRUN void BusRunner::endCycle(uint8_t data, uint8_t cycleLines, bool external) {
  // Timed on every external cycle and one internal cycle in eight: enough to
  // learn the budget, at a fraction of the counter's reads.
  const bool timed = external || (B & 7) == 0;
  const uint32_t from = timed ? busNow() : 0;
#ifdef DBC_BUSLOG
  const uint32_t logEndFrom = busNow();
  const uint16_t logEndAddr = machine.pins.addr;
  const uint8_t logEndCtrl = machine.pins.ctrl;
#endif
  machine.endCycle(data, cycleLines);
#ifdef DBC_BUSLOG
  {
    const uint32_t took = busNow() - logEndFrom;
    if (took > statLongEnd) { statLongEnd = took; statLongEndAddr = logEndAddr; statLongEndCtrl = logEndCtrl; statLongEndExternal = external; }
  }
#endif
  busTraceCycle(B, external);
  busSpendCycle();   // the Mac's model charges the cycle's time here
  if (timed) {
    const uint32_t took = busNow() - from;
    // A PSRAM store miss makes an internal cycle long (about 1,200 clocks); the
    // cycle after an external byte never touches PSRAM, so those don't count.
    if (took > endBudget - endBudget / 5 && (external || took < 1100u)) endBudget = took + took / 4;
  }
  B++;
  cyclesRun++;
  ranOne = true;
  if (budget != BUS_FOREVER) budget--;
}

#ifdef DBC_MOVELOG
#ifdef DBC_GUARD
#include "../../core/guard.h"
#endif
FASTRUN void BusRunner::moveLogAdd(uint8_t reason, uint32_t skip, uint16_t address, int32_t past) {
  if (moveLogFrozen) return;
  MoveLogEntry &e = moveLog[moveLogNext % MOVELOG_SIZE];
  e.period = B;
  e.address = address;
  e.reason = reason;
  e.skip = skip > 255 ? 255 : (uint8_t)skip;
  e.past = past;
  e.batchLate = moveBatchLate;
  e.sinceEntry = busNow() - moveEntered;
#ifdef DBC_GUARD
  const uint32_t *frame = guardBatchFrame;
  e.pc = frame ? frame[6] : 0;
#else
  e.pc = 0;
#endif
  moveLogNext++;
}
#endif

FASTRUN uint32_t BusRunner::batch() {
  const uint32_t entered = busNow();
#ifdef DBC_BUSLOG
  markAt = entered;
  markId = 0;
  if (!statStallAt) statStallAt = 0;
#endif
  const int32_t late = (int32_t)(entered - wantedAt);
  if (state == RUNNING && late > 0 && (uint32_t)late > worstWakeLate) worstWakeLate = (uint32_t)late;
#ifdef DBC_MOVELOG
  moveEntered = entered;
  moveBatchLate = late > 0 ? (uint32_t)late : 0;
#endif
#ifdef DBC_BUSLOG
  batchLate = late > 0 ? (uint32_t)late : 0;
#endif
  wantedAt = batchInner();
  busyClocks += (uint32_t)(busNow() - entered);
#ifdef DBC_BUSLOG
  mark(13);
  {
    const uint32_t now = busNow(), took = now - entered;
    if (took > statLongBatch) { statLongBatch = took; statLongSite = site; }
    const int32_t ahead = (int32_t)(wantedAt - now);
    if (ahead > 0 && (uint32_t)ahead > statFarWake) { statFarWake = (uint32_t)ahead; statFarSite = site; statFarB = B; statFarS = (int32_t)(start(B) - now); }
  }
#endif
  return wantedAt;
}

void BusRunner::lock() {
  for (;;) {
    busBatchesMask();
    if (!extOpen && !owed) break;
    busBatchesUnmask();
#if defined(__IMXRT1062__)
    // An access is on the bus: a batch takes it off within a period or so.
    const uint64_t seen = batches;
    const uint32_t since = busNow();
    while (batches == seen && (uint32_t)(busNow() - since) < 2u * P + BUS_CPU_HZ / 1000u) busLockWait();
#else
    break;   // one thread: the batches never run while loop() does
#endif
  }
  locked = true;
}

void BusRunner::unlock() {
  locked = false;
  busBatchesUnmask();
}

int32_t BusRunner::phi2Phase() {
  if (state != RUNNING || P > BUS_CPU_HZ / 1000u) return INT32_MIN;
  const uint32_t give = BUS_CPU_HZ / 500u;   // 2 ms
  busBatchesMask();
  if (extOpen || owed) {   // an access on the bus: masking now could clock it twice
    busBatchesUnmask();
    return INT32_MIN;
  }
  const uint32_t from = busNow();
  bool ok = true;
  while (!busPhi2High()) if ((uint32_t)(busNow() - from) > give) { ok = false; break; }
  while (ok && busPhi2High()) if ((uint32_t)(busNow() - from) > give) { ok = false; break; }
  const uint32_t fell = busNow();
  busBatchesUnmask();
  if (!ok) return INT32_MIN;
  // The fall ends a period: how far it is from the nearest period's start,
  // counted from the core's next period (a few at most away), as the counter
  // wraps at 2^32 and P needn't divide that.
  const int32_t d = (int32_t)(fell - start(B));
  int32_t off = d % (int32_t)P;
  if (off < 0) off += (int32_t)P;
  if (off > (int32_t)(P / 2)) off -= (int32_t)P;
  return off;
}

FASTRUN uint32_t BusRunner::batchInner() {
  batches++;
  const uint32_t entered = busNow();
  if (state == STOPPED) {
    if (!startWanted) return BUSLOG_RET(1, busNow() + IDLE_WAKE);
    startWanted = false;
    const uint32_t at = busNow() + BUS_START_DELAY;
    t0 = at - P * B;
    busPhi2Start(P, at);
    state = RUNNING;
  }
  MARK(14);
#ifdef DBC_BUSLOG
  __asm__ volatile("dmb" ::: "memory");
  MARK(18);
  const uint32_t rtcBefore = busRtcTicks();
  MARK(19);
  const uint16_t logEvents = machine.events.count();
  MARK(15);
#endif
  machine.takeEvents();
  MARK(1);
#ifdef DBC_BUSLOG
  if (markAt - entered > 1000000u) { statEventsAtGap = logEvents; statStageAtGap = dbcStage; statRtcAtGap = busRtcTicks() - rtcBefore; statStallAt = entered; }
#endif

  for (;;) {
    MARK(2);
    // An external cycle half done: IRQB and NMIB while it waits, then its
    // byte and RDY before PHI2 falls.
    if (extOpen) {
      if (!extLinesTaken) {
        extLines = pins.lines();
        extLinesTaken = true;
        MARK(3);
      }
      const uint32_t at = extStart + latchAt;
      if (until(at) > (int32_t)BUS_WAIT_MAX) return BUSLOG_RET(2, wake(at - BUS_MARGIN));
#ifdef DBC_BUSLOG
      busWaitUntil(at - 40);   // 67 ns before the byte is taken; past BOARD_ACCESS after the rise
      const uint8_t logEarly = pins.dataNow();
#endif
      busWaitUntil(at);
      if (until(extStart + P) <= 0) lateLatches++;
#ifdef DBC_BUSLOG
      const uint32_t logLatchFrom = busNow();
#endif
      uint8_t data;
      const bool rdy = pins.latch(data);
      latchedAt = busNow();
      MARK(4);
#ifdef DBC_BUSLOG
      const bool logPhiBefore = true;   // no read before the latch now: it would move it
      const bool logPhiAfter = busPhi2High();
      const uint8_t logLate = pins.dataNow();
      if (!busLogFrozen) {
        BusLogEntry &e = logOpen;
        e.latch = (int16_t)(latchedAt - extStart);
        e.latchFrom = (int16_t)(logLatchFrom - extStart);
        e.early = logEarly;
        e.late = logLate;
        if (e.ctrl & W65C02_RWB) e.data = data;
        e.flags |= (logPhiBefore ? BUSLOG_PHI2_BEFORE_LATCH : 0) | (logPhiAfter ? BUSLOG_PHI2_AFTER_LATCH : 0) | (rdy ? 0 : BUSLOG_RDY_LOW);
        e.idle = -1;
        const uint32_t slot = busLogNext % BUSLOG_SIZE;
        busLog[slot] = e;
        busLogNext++;
        logIdleSlot = (int32_t)slot;
        if (logFreezeNext) {
          busLogFrozen = true;
          logFreezeNext = false;
        }
      }
#endif
      extOpen = false;
      owed = true;
      idleAt = extStart + P + BUS_ADDR_AT;
      idleBy = extStart + P + P / 2 - BUS_IDLE_SETUP;
      held = !rdy;
      // Ending the cycle takes up to BUS_END_MAX. If that could run past the
      // idle's deadline, the idle goes out first.
      const bool idleFirst = !held && until(idleBy) < (int32_t)endBudget;
      if (idleFirst) {
        busWaitUntil(idleAt);
#ifdef DBC_BUSLOG
        if (logIdleSlot >= 0) busLog[logIdleSlot].flags |= BUSLOG_IDLE_FIRST;
#endif
        idleNow();
      }
      endCycle(data, (uint8_t)((extLines & ~W65C02_RDY) | (rdy ? W65C02_RDY : 0)), true);
      MARK(6);
      if (!idleFirst) {   // the time BUS_END_MAX stands for: from the byte to the next decision
        const uint32_t took = (uint32_t)(busNow() - latchedAt);
        if (took > worstEnd) worstEnd = took;
      }
      continue;
    }

    // Long enough: loop()'s turn, with the bus left idle.
    if ((uint32_t)(busNow() - entered) > BUS_BATCH_MAX) {
      if (owed) {
        if (until(idleAt) > (int32_t)BUS_WAIT_MAX) return BUSLOG_RET(3, wake(idleAt - BUS_MARGIN));
        busWaitUntil(idleAt);
        idleNow();
      }
      yields++;
      return BUSLOG_RET(4, busNow() + BUS_YIELD);
    }

    if (stopDue()) {
      // PHI2 stops in the low half that starts period B, once every cycle run
      // has had its period.
      const uint32_t s = start(B);
      if (until(s + BUS_ADDR_AT) > (int32_t)BUS_WAIT_MAX) return BUSLOG_RET(5, wake(s - BUS_MARGIN));
      busWaitUntil(s + BUS_ADDR_AT);
      const int32_t late = -until(s + P / 2 - BUS_STOP_SETUP);
      if (late > 0) {
        // Too late for this low half: PHI2 makes more periods first, idle ones.
        if (owed) idleNow();
        const uint32_t skip = ((uint32_t)-until(s + P / 2 - BUS_STOP_SETUP) + P - 1) / P;
        busTraceMove(B, B + skip, BUS_MOVE_STOP);
#ifdef DBC_MOVELOG
        moveLogAdd(BUS_MOVE_STOP, skip, 0, late);
#endif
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
      return BUSLOG_RET(6, busNow() + IDLE_WAKE);
    }

    MARK(7);
    const bool external = machine.cycleExternal();
    MARK(8);
    const uint32_t s = start(B);

    // The last external access is still on the bus. The next external cycle's
    // own access takes its place; anything else puts the idle out first, when
    // it is due, or now if the cycle might run past its deadline.
    if (owed && !(external && B == extB + 1)) {
      const int32_t toIdle = until(idleAt);
      if (toIdle <= 0) {
        idleNow();
      } else if (external || until(idleBy) < (int32_t)(BUS_INTERNAL_MAX + endBudget)) {
        if (toIdle > (int32_t)BUS_WAIT_MAX) return BUSLOG_RET(7, wake(idleAt - BUS_MARGIN));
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
#ifdef DBC_MOVELOG
          moveLogAdd(BUS_MOVE_HELD, skip, address, late);
#endif
          B += skip;
          moves += skip;
        }
        owed = false;
        extOpen = true;
        extLinesTaken = false;
        extStart = start(B);
        extB = B;
        busTraceClaim(B, address, ctrl, data);
#ifdef DBC_BUSLOG
        logIdleSlot = -1;
        logOpen = BusLogEntry{B, address, ctrl, data, 0, 0, BUSLOG_HELD, (int16_t)until(extStart), -1, -1, -1, -1, -1, -1, (uint16_t)batchLate};
#endif
        continue;
      }

      const int32_t ahead = until(s);
      if (ahead + (int32_t)BUS_ADDR_AT > (int32_t)BUS_WAIT_MAX) return BUSLOG_RET(8, wake(s - BUS_MARGIN));
      if (-ahead > (int32_t)addrBy) {
        // Too late for its period: it moves to the first it can make, with
        // the bus idle meanwhile.
        if (owed) idleNow();
        const uint32_t skip = ((uint32_t)(-until(s) - (int32_t)addrBy) + P - 1) / P;
        busTraceMove(B, B + skip, BUS_MOVE_ADDRESS);
#ifdef DBC_MOVELOG
        moveLogAdd(BUS_MOVE_ADDRESS, skip, address, -ahead);
#endif
        B += skip;
        moves += skip;
        continue;
      }
#ifdef DBC_BUSLOG
      // The pin writes begin when the wait below ends: at s + BUS_ADDR_AT, or now if that has passed.
      const uint32_t logPutFrom = (int32_t)(busNow() - (s + BUS_ADDR_AT)) > 0 ? busNow() : s + BUS_ADDR_AT;
#endif
      busWaitUntil(s + BUS_ADDR_AT);
      pins.putAccess(address, ctrl, data);
      MARK(9);
#ifdef DBC_MOVELOG
      if (address == MOVELOG_MARKER && !(ctrl & W65C02_RWB)) moveLogFrozen = true;
#endif
#ifdef DBC_BUSLOG
      {
        const uint32_t logPutTo = busNow();
        const bool phiAfter = busPhi2High();
        logOpen = BusLogEntry{B, address, ctrl, data, 0, 0, (uint8_t)(phiAfter ? BUSLOG_PHI2_AFTER_PUT : 0),
                              (int16_t)ahead, (int16_t)(logPutTo - s), -1, -1, (int16_t)(logPutFrom - s), -1, -1, (uint16_t)batchLate};
        if (address == BUSLOG_MARKER && !(ctrl & W65C02_RWB) && !busLogFrozen) logFreezeNext = true;
      }
#endif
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
    const int32_t lead = until(s);
    if (lead > (int32_t)BUS_LEAD) return BUSLOG_RET(9, wake(s - BUS_LEAD / 2));
    if (lead < lowestLead) lowestLead = lead;
    if (lead < -(int32_t)BUS_BEHIND_MAX) {
      // Far behind: on to the period under way (the bus is idle: an owed
      // idle went out above, its deadline long past).
      if (owed) idleNow();
      const uint32_t skip = (uint32_t)(-lead) / P;
      busTraceMove(B, B + skip, BUS_MOVE_BEHIND);
#ifdef DBC_MOVELOG
      moveLogAdd(BUS_MOVE_BEHIND, skip, 0, -lead);
#endif
      B += skip;
      moves += skip;
      continue;
    }
    const bool resb = (machine.cycleCtrl() & W65C02_RESB) != 0;
    if (resb != pins.resbHigh()) {
      // RESB changes with this cycle, in its period's low half.
      if (until(s + BUS_ADDR_AT) > (int32_t)BUS_WAIT_MAX) return BUSLOG_RET(10, wake(s + BUS_ADDR_AT - BUS_MARGIN));
      busWaitUntil(s + BUS_ADDR_AT);
      pins.putResb(resb);
    }
    // IRQB and NMIB, every fourth internal cycle: they are read up to the lead
    // early anyway, and NMIB's edges are latched by the pin.
    MARK(10);
    if (linesAge++ == 0) lines = pins.lines();
    else if ((lines & W65C02_NMIB) == 0) lines |= W65C02_NMIB;   // an edge counts once
    if (linesAge == 4) linesAge = 0;
    MARK(11);
    endCycle(0xFF, lines, false);
    MARK(12);
  }
}

#ifdef DBC_BUSLOG
FASTRUN void BusRunner::benchPins(uint32_t clocks[3]) {
  const uint32_t n = 32;
  uint32_t t;
  __disable_irq();
  t = busNow();
  for (uint32_t i = 0; i < n; i++) pins.putIdle();
  clocks[0] = (busNow() - t) / n;
  t = busNow();
  for (uint32_t i = 0; i < n; i++) {
    pins.putAccess(0x0000, W65C02_RWB | W65C02_RESB, 0);
    pins.putIdle();
  }
  clocks[1] = (busNow() - t) / n;
  t = busNow();
  for (uint32_t i = 0; i < n; i++) {
    pins.putAccess(0xFFFF, W65C02_RESB, 0xFF);   // a write's direction, RWB low, at $FFFF: the ROM's, nobody's on the bus
    pins.putIdle();
  }
  clocks[2] = (busNow() - t) / n;
  __enable_irq();
}
#endif
