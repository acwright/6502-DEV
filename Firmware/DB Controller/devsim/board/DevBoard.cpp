#include "DevBoard.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../../lib/bus/bus_hw.h"
#include "../../lib/bus/timing.h"

// The model's own map, not the firmware's (lib/bus/devboard.h), so a wrong one
// there shows here.
//
// From the DEV Board's netlist, Rev 1.0 and 1.1 alike: the Teensy pin of each
// bus line, through U1-U3, U5 and U6.
static const uint8_t PIN_A[16] = { 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 24, 25, 30, 31 };
static const uint8_t PIN_D[8] = { 19, 18, 14, 15, 40, 41, 17, 16 };
enum : uint8_t { PIN_PHI2 = 13, PIN_RWB = 32, PIN_IRQB = 33, PIN_NMIB = 34, PIN_BE = 35, PIN_RDY = 36,
                 PIN_SYNC = 37, PIN_RESB = 38 };

// From the Teensy 4.1 core's core_pins.h: each pin's fast port (0 = GPIO6 ...
// 3 = GPIO9) and bit. -1: a pin the bus doesn't use.
struct PortBit { int8_t port; uint8_t bit; };
static const PortBit TEENSY[42] = {
  {0, 3},  {-1, 0}, {3, 4},  {3, 5},  {3, 6},  {3, 8},  {1, 10}, {1, 17}, {1, 16}, {1, 11},   // 0-9
  {1, 0},  {1, 2},  {1, 1},  {1, 3},  {0, 18}, {0, 19}, {0, 23}, {0, 22}, {0, 17}, {0, 16},   // 10-19
  {0, 26}, {0, 27}, {0, 24}, {0, 25}, {0, 12}, {0, 13}, {-1, 0}, {-1, 0}, {-1, 0}, {-1, 0},   // 20-29
  {2, 23}, {2, 22}, {1, 12}, {3, 7},  {1, 29}, {1, 28}, {1, 18}, {1, 19}, {0, 28}, {-1, 0},   // 30-39
  {0, 20}, {0, 21},                                                                           // 40-41
};

static int lineOf(int pin, const uint32_t dr[4], const uint32_t gdir[4]) {
  const PortBit pb = TEENSY[pin];
  if (pb.port < 0 || !((gdir[pb.port] >> pb.bit) & 1)) return -1;
  return (int)((dr[pb.port] >> pb.bit) & 1);
}

static int addressOf(const uint32_t dr[4], const uint32_t gdir[4]) {
  int a = 0;
  for (int b = 0; b < 16; b++) {
    const int v = lineOf(PIN_A[b], dr, gdir);
    if (v < 0) return -1;
    a |= v << b;
  }
  return a;
}

// The byte the Teensy puts on the bus through U5: only with the bus's RWB low,
// and only if every data pin is an output.
static int teensyByte(const uint32_t dr[4], const uint32_t gdir[4]) {
  if (lineOf(PIN_RWB, dr, gdir) != 0) return -1;
  int d = 0;
  for (int b = 0; b < 8; b++) {
    const int v = lineOf(PIN_D[b], dr, gdir);
    if (v < 0) return -1;
    d |= v << b;
  }
  return d;
}

static bool teensyDrives(const uint32_t gdir[4]) {
  for (int b = 0; b < 8; b++) {
    const PortBit pb = TEENSY[PIN_D[b]];
    if ((gdir[pb.port] >> pb.bit) & 1) return true;
  }
  return false;
}

const char *DevBoard::ruleName(BoardRule rule) {
  static const char *names[RULE_COUNT] = { "FIGHT", "HIGH", "SETUP", "HOLD", "WRITE", "LATCH", "RESB",
                                           "FLOAT", "IDLE", "CLAIM", "RDY", "PERIOD", "MOVE", "PHI2" };
  return names[rule];
}

DevBoard::DevBoard() {}

void DevBoard::lateness(uint32_t seed, uint32_t entry, uint32_t access, uint32_t oneIn, uint32_t psram) {
  rng = seed ? seed * 0x9E3779B97F4A7C15ull : 0x853C49E6748FEA9Bull;
  lateEntry = entry;
  lateAccess = access;
  psramOneIn = oneIn;
  psramCost = psram;
}

uint32_t DevBoard::random(uint32_t below) {
  if (below == 0) return 0;
  rng ^= rng << 13;
  rng ^= rng >> 7;
  rng ^= rng << 17;
  return (uint32_t)(rng % below);
}

void DevBoard::powerOn() {
  for (TestCard *card : slots) if (card) card->reset(true);
}

uint64_t DevBoard::totalFaults() const {
  uint64_t n = 0;
  for (uint64_t f : faults) n += f;
  return n;
}

std::string DevBoard::report() const {
  char line[200];
  std::string out;
  snprintf(line, sizeof(line), "periods %llu, accesses %llu, continued %llu, cycles %llu, moves %llu, stops %llu\n",
           (unsigned long long)periods, (unsigned long long)accesses, (unsigned long long)continued,
           (unsigned long long)cyclesTraced, (unsigned long long)movesTraced, (unsigned long long)stops);
  out += line;
  for (int r = 0; r < RULE_COUNT; r++) {
    if (!faults[r]) continue;
    snprintf(line, sizeof(line), "  %s broken %llu times\n", ruleName((BoardRule)r), (unsigned long long)faults[r]);
    out += line;
  }
  for (const std::string &m : messages) out += "  " + m + "\n";
  return out;
}

void DevBoard::fault(BoardRule rule, const char *what, ...) {
  faults[rule]++;
  if (messages.size() >= 12) return;
  char text[240];
  va_list args;
  va_start(args, what);
  vsnprintf(text, sizeof(text), what, args);
  va_end(args);
  char line[320];
  snprintf(line, sizeof(line), "%s at %llu clocks (period %llu, PHI2 %s): %s", ruleName(rule), (unsigned long long)T,
           (unsigned long long)periodNow(), running ? (high ? "high" : "low") : "stopped", text);
  messages.push_back(line);
}

int DevBoard::line(int pin) const { return lineOf(pin, dr, gdir); }
int DevBoard::address() const { return addressOf(dr, gdir); }
int DevBoard::dataDriven() const { return teensyByte(dr, gdir); }
bool DevBoard::teensyDrivesData() const { return teensyDrives(gdir); }

uint64_t DevBoard::periodNow() const {
  if (running && T >= segAt) return segBase + (T - segAt) / P;
  return periods;
}

//
// Time and PHI2
//

void DevBoard::step(uint64_t clocks) {
  const uint64_t target = T + clocks;
  while (running && nextEdge <= target) {
    T = nextEdge;
    if (high) fall();
    else rise();
  }
  T = target;
}

void DevBoard::advance(uint64_t clocks) { step(clocks); }

void DevBoard::wakeAt(uint32_t t) {
  const uint64_t at = full(t);
  step((at > T ? at - T : 0) + 124 + random(lateEntry + 1));  // the PIT's entry and its flag
  if (points++ == latePoint) step(lateClocks);
}

uint32_t DevBoard::now() {
  step(costNow);
  return (uint32_t)T;
}

void DevBoard::waitUntil(uint32_t t) {
  const uint64_t at = full(t);
  if (at > T) step(at - T);
}

void DevBoard::phi2Start(uint32_t period, uint32_t at) {
  step(costWrite);
  if (running) fault(RULE_PHI2, "PHI2 started while it was running");
  if (line(PIN_PHI2) != 0) fault(RULE_PHI2, "PHI2's pin wasn't held low while the clock was stopped");
  if (line(PIN_RESB) < 0) fault(RULE_RESB, "PHI2 started with RESB floating");
  P = period;
  segAt = full(at);
  if (segAt < T) fault(RULE_PHI2, "PHI2 started in the past");
  segBase = periods;
  running = true;
  high = false;
  nextEdge = segAt + P / 2;
}

void DevBoard::phi2Stop() {
  step(costWrite);
  if (!running) fault(RULE_PHI2, "PHI2 stopped while stopped");
  else if (high) fault(RULE_PHI2, "PHI2 stopped while high");
  running = false;
}

void DevBoard::rise() {
  high = true;
  lastRise = T;
  nextEdge = T + (P - P / 2);
  const uint64_t k = periods++;

  const int resb = line(PIN_RESB), rwb = line(PIN_RWB), sync = line(PIN_SYNC), a = address();
  if (resb < 0) fault(RULE_RESB, "PHI2 rose with RESB floating");
  if (k == 0 && resb != 0) fault(RULE_RESB, "the first period ran with RESB high");
  if (a < 0 || rwb < 0 || sync < 0) fault(RULE_FLOAT, "PHI2 rose with the address, RWB or SYNC floating");
  if (T - lastBusChange < BOARD_SETUP) fault(RULE_SETUP, "the address, RWB or SYNC changed %llu clocks before PHI2 rose",
                                             (unsigned long long)(T - lastBusChange));

  Access seen;
  seen.address = (uint16_t)(a < 0 ? 0xFFFF : a);
  seen.read = rwb != 0;
  seen.sync = sync == 1;
  seen.resb = resb == 1;

  // RDY was low as PHI2 last fell: the CPU holds, and the access goes on.
  const bool same = seen.address == now_.address && seen.read == now_.read && seen.sync == now_.sync;
  bool continuing = false;
  if (rdyLowAtFall) {
    if (same) continuing = true;
    else fault(RULE_RDY, "RDY was low, but $%04X %s became $%04X %s", now_.address, now_.read ? "read" : "write",
               seen.address, seen.read ? "read" : "write");
  }

  // What the pin code claimed for this period.
  while (!claims.empty() && claims.front().period < k) {
    fault(RULE_CLAIM, "period %llu was claimed for $%04X but went by without it",
          (unsigned long long)claims.front().period, claims.front().address);
    claims.erase(claims.begin());
  }
  bool claimed = false;
  curClaimData = -1;
  if (!claims.empty() && claims.front().period == k) {
    const Claim c = claims.front();
    claims.erase(claims.begin());
    claimed = true;
    const bool cRead = (c.ctrl & 0x01) != 0, cSync = (c.ctrl & 0x02) != 0, cResb = (c.ctrl & 0x80) != 0;
    if (c.address != seen.address || cRead != seen.read || cSync != seen.sync || cResb != seen.resb) {
      fault(RULE_CLAIM, "claimed $%04X %s%s, the bus shows $%04X %s%s", c.address, cRead ? "read" : "write",
            cSync ? " SYNC" : "", seen.address, seen.read ? "read" : "write", seen.sync ? " SYNC" : "");
    }
    if (!cRead) curClaimData = c.data;
  }

  const bool selects = seen.address >= 0x8000 && seen.address <= 0x9FFF;
  if (!claimed && !continuing) {
    if (selects || !seen.read) {
      fault(RULE_IDLE, "a card sees $%04X %s, which no cycle made", seen.address, seen.read ? "read" : "write");
    } else if (seen.address != 0xFFFF || seen.sync) {
      fault(RULE_IDLE, "the idle bus shows $%04X%s, not $FFFF", seen.address, seen.sync ? " with SYNC" : "");
    }
  }

  if (continuing) {
    continued++;
    return;  // the card keeps driving its byte, or waits for the write
  }

  // A new access: who answers.
  now_ = seen;
  now_.valid = false;
  now_.window = -1;
  now_.ram = now_.rom = false;
  now_.data = 0xFF;  // nothing answers: the lines float high, as in devsim
  writeDataChanged = false;
  holdLeft = 0;
  if (a >= 0 && rwb >= 0) {
    if (selects) {
      now_.window = (seen.address - 0x8000) >> 10;
      if (slots[now_.window]) {
        now_.valid = true;
        if (seen.read) now_.data = slots[now_.window]->read(seen.address & 0x3FF);
        if (now_.window == rdyWindow) holdLeft = rdyPeriods;
      }
    } else if (memory && seen.address < 0x8000 && memory->ramOn) {
      now_.valid = now_.ram = true;
      if (seen.read) now_.data = memory->ram[seen.address];
    } else if (memory && seen.address >= 0xA000 && memory->romOn && seen.read) {
      now_.valid = now_.rom = true;
      now_.data = memory->rom[seen.address - 0x8000];
    }
  }
  if (claimed) accesses++;
}

void DevBoard::fall() {
  high = false;
  lastFall = T;
  fallen = true;
  nextEdge = T + P / 2;
  const uint64_t k = periods - 1;

  if (!now_.read) {
    const int d = dataDriven();
    if (d < 0) fault(RULE_WRITE, "PHI2 fell on a write to $%04X with no byte on the bus", now_.address);
    if (writeDataChanged) fault(RULE_WRITE, "the byte for $%04X changed while PHI2 was high", now_.address);
    if (curClaimData >= 0 && d >= 0 && d != curClaimData) {
      fault(RULE_CLAIM, "claimed $%02X for $%04X, the bus shows $%02X", curClaimData, now_.address, d);
    }
    if (holdLeft == 0 && d >= 0) {
      if (now_.window >= 0 && slots[now_.window]) slots[now_.window]->write(now_.address & 0x3FF, (uint8_t)d);
      else if (now_.ram) memory->ram[now_.address] = (uint8_t)d;
    }
  }
  lastWasWrite = !now_.read;
  rdyLowAtFall = holdLeft > 0;
  if (holdLeft) holdLeft--;
  writeDataChanged = false;

  irq = 0;
  for (TestCard *card : slots) if (card) irq |= card->tick(frequency) & 0x80;
  if (onFall) onFall(*this, k);
  watchNmi();
}

// NMIB's pin latches a falling edge, as the GPIO's interrupt status does.
void DevBoard::watchNmi() {
  if (pullNmi && !nmiWasLow && nmiLatching) nmiLatched = true;
  nmiWasLow = pullNmi;
}

bool DevBoard::nmiEdge() {
  step(costRead + random(lateAccess + 1));
  watchNmi();
  const bool edge = nmiLatched;
  if (edge) {
    step(costWrite);  // writing 1 clears it
    nmiLatched = false;
  }
  return edge;
}

//
// The registers
//

void DevBoard::busChanged(uint32_t oldDr[4], uint32_t oldGdir[4]) {
  // RESB before anything else.
  const int resbNow = line(PIN_RESB);
  for (int p = 0; p < 4; p++) {
    const uint32_t newOut = gdir[p] & ~oldGdir[p];
    if (!newOut) continue;
    for (int pin = 0; pin < 42; pin++) {
      if (TEENSY[pin].port != p || !((newOut >> TEENSY[pin].bit) & 1)) continue;
      if (pin == PIN_RESB) {
        if (resbNow != 0 && !resbSeenLow) fault(RULE_RESB, "RESB was first driven high");
      } else if (!resbSeenLow && resbNow != 0) {
        fault(RULE_RESB, "pin %d was driven before RESB was low", pin);
      }
    }
  }
  if (resbNow == 0) resbSeenLow = true;
  if (lineOf(PIN_RESB, oldDr, oldGdir) == 1 && resbNow == 0) {
    for (TestCard *card : slots) if (card) card->reset(false);
  }

  // The address, RWB and SYNC.
  const bool busMoved = addressOf(oldDr, oldGdir) != address() || lineOf(PIN_RWB, oldDr, oldGdir) != line(PIN_RWB) ||
                        lineOf(PIN_SYNC, oldDr, oldGdir) != line(PIN_SYNC);
  if (busMoved) {
    if (running && high) fault(RULE_HIGH, "the address, RWB or SYNC changed while PHI2 was high: $%04X", address() & 0xFFFF);
    else if (fallen && T - lastFall < BOARD_HOLD) fault(RULE_HOLD, "the address, RWB or SYNC changed %llu clocks after PHI2 fell",
                                                        (unsigned long long)(T - lastFall));
    lastBusChange = T;
  }

  // The byte the Teensy drives.
  if (teensyByte(oldDr, oldGdir) != dataDriven()) {
    if (running && high && !now_.read) writeDataChanged = true;
    else if (fallen && lastWasWrite && T - lastFall < BOARD_HOLD) {
      fault(RULE_HOLD, "the written byte changed %llu clocks after PHI2 fell", (unsigned long long)(T - lastFall));
    }
  }

  // The Teensy and U5 on the same pins.
  if (teensyDrivesData() && line(PIN_RWB) != 0) {
    fault(RULE_FIGHT, "the data pins are outputs with the bus's RWB %s", line(PIN_RWB) < 0 ? "floating" : "high");
  }

  if (!running && line(PIN_PHI2) == 1) fault(RULE_PHI2, "PHI2's pin driven high while the clock is stopped");
}

void DevBoard::writeDR(uint8_t port, uint32_t value) {
  step(costWrite + random(lateAccess + 1));
  uint32_t oldDr[4], oldGdir[4];
  memcpy(oldDr, dr, sizeof(dr));
  memcpy(oldGdir, gdir, sizeof(gdir));
  dr[port] = value;
  busChanged(oldDr, oldGdir);
}

void DevBoard::writeGDIR(uint8_t port, uint32_t value) {
  step(costWrite + random(lateAccess + 1));
  uint32_t oldDr[4], oldGdir[4];
  memcpy(oldDr, dr, sizeof(dr));
  memcpy(oldGdir, gdir, sizeof(gdir));
  gdir[port] = value;
  busChanged(oldDr, oldGdir);
}

uint32_t DevBoard::readPSR(uint8_t port) {
  step(costRead + random(lateAccess + 1));
  uint32_t v = dr[port] & gdir[port];  // an output reads back its own level

  if (port == 0 && line(PIN_RWB) != 0) {
    // U5 drives the data pins from the bus. The byte is the card's, once it
    // has had time to drive it; otherwise the lines float.
    const bool ready = running && high && T >= lastRise + BOARD_ACCESS;
    if (!ready) fault(RULE_LATCH, "a byte taken from the bus %s", !running || !high ? "with PHI2 low" : "before the card drove it");
    const uint8_t byte = ready ? now_.data : (uint8_t)random(256);
    for (int b = 0; b < 8; b++) {
      const PortBit pb = TEENSY[PIN_D[b]];
      if (!((gdir[0] >> pb.bit) & 1) && ((byte >> b) & 1)) v |= 1u << pb.bit;
    }
  }
  if (port == TEENSY[PIN_RDY].port) {
    if (holdLeft == 0) v |= 1u << TEENSY[PIN_RDY].bit;
    if (!pullNmi) v |= 1u << TEENSY[PIN_NMIB].bit;
    v |= 1u << TEENSY[PIN_BE].bit;
    if (running && high) v |= 1u << TEENSY[PIN_PHI2].bit;
  }
  if (port == TEENSY[PIN_IRQB].port && !pullIrq && !irq) v |= 1u << TEENSY[PIN_IRQB].bit;
  return v;
}

//
// What the pin code meant
//

void DevBoard::traceCycle(uint32_t period, bool external) {
  cyclesTraced++;
  const uint64_t b = period;  // runs here are far shorter than 2^32 periods
  if (!running) fault(RULE_PERIOD, "cycle of period %llu ran while PHI2 was stopped", (unsigned long long)b);
  if (lastCycle != UINT64_MAX) {
    if (b <= lastCycle) fault(RULE_PERIOD, "a cycle on period %llu, after one on %llu", (unsigned long long)b, (unsigned long long)lastCycle);
    else if (b - lastCycle - 1 != movesSinceCycle) {
      fault(RULE_PERIOD, "%llu periods between two cycles, %llu traced as moves", (unsigned long long)(b - lastCycle - 1),
            (unsigned long long)movesSinceCycle);
    }
  } else if (b != movesSinceCycle) {
    fault(RULE_PERIOD, "the first cycle is on period %llu", (unsigned long long)b);
  }
  if (running && b >= segBase && startOf(b) > T + BUS_LEAD) {
    fault(RULE_PERIOD, "a cycle ran %llu clocks ahead of its period", (unsigned long long)(startOf(b) - T));
  }
  if (running && b < segBase) fault(RULE_PERIOD, "a cycle ran in a period from before PHI2 last started");
  if (external && lastClaim != b) fault(RULE_CLAIM, "an external cycle on period %llu was never claimed", (unsigned long long)b);
  if (!firstCycleChecked) {
    firstCycleChecked = true;
    if (line(PIN_RESB) != 0) fault(RULE_RESB, "the first cycle ran with RESB high");
  }
  movesSinceCycle = 0;
  lastCycle = b;
  lastTracedExternal = external;
}

void DevBoard::traceClaim(uint32_t period, uint16_t address, uint8_t ctrl, uint8_t data) {
  if (period < periods) fault(RULE_CLAIM, "period %u claimed after PHI2 rose in it", period);
  claims.push_back({period, address, ctrl, data});
  lastClaim = period;
}

void DevBoard::traceMove(uint32_t from, uint32_t to, uint8_t why) {
  movesTraced += to - from;
  if (why == BUS_MOVE_STOP) movesStop += to - from;
  movesSinceCycle += to - from;
  if (!running || from < segBase || to <= from) {
    fault(RULE_MOVE, "a move from period %u to %u", from, to);
    return;
  }
  if (why == BUS_MOVE_BEHIND) {   // to the period under way, from one long gone
    if (T - startOf(from) <= BUS_BEHIND_MAX) fault(RULE_MOVE, "a catch-up move from period %u, only %llu clocks behind", from, (unsigned long long)(T - startOf(from)));
    else if (startOf(to) > T || T - startOf(to) >= P) fault(RULE_MOVE, "a catch-up move to period %u, not the one under way", to);
    return;
  }
  // The deadline the pin code says it missed, in each period.
  uint32_t offset = why == BUS_MOVE_ADDRESS ? busAddrBy(P) : why == BUS_MOVE_HELD ? busLatchAt(P) : P / 2 - BUS_STOP_SETUP;
  const uint64_t missed = startOf(from) + offset, made = startOf(to) + offset, before = startOf(to - 1) + offset;
  if (T <= missed) fault(RULE_MOVE, "moved from period %u, %llu clocks before its deadline", from, (unsigned long long)(missed - T));
  else if (T > made) fault(RULE_MOVE, "moved to period %u, already %llu clocks late for it", to, (unsigned long long)(T - made));
  else if (T <= before) fault(RULE_MOVE, "moved to period %u, though period %u could still be made", to, to - 1);
}

void DevBoard::traceStop(uint32_t period) {
  stops++;
  if (periods != period) {
    fault(RULE_PERIOD, "PHI2 stopped after %llu periods; the cycles and moves made %u", (unsigned long long)periods, period);
  }
  if (lastCycle != UINT64_MAX && (uint64_t)period != lastCycle + 1 + movesSinceCycle) {
    fault(RULE_PERIOD, "PHI2 stopped at period %u, after a cycle on %llu and %llu moves", period, (unsigned long long)lastCycle,
          (unsigned long long)movesSinceCycle);
  }
  if (!claims.empty()) {
    fault(RULE_CLAIM, "PHI2 stopped with period %llu's access still claimed", (unsigned long long)claims.front().period);
    claims.clear();
  }
}

void DevBoard::spendCycle() {
  uint64_t cost = costCycle + random(jitterCycle + 1);
  if (!lastTracedExternal && psramOneIn && random(psramOneIn) == 0) cost += psramCost;
  if (!lastTracedExternal && points++ == latePoint) cost += lateClocks;
  step(cost);
}
