#include "Agent.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../hal/hal.h"
#ifdef DBC_GUARD
#include "../../core/guard.h"
#include "../../core/lates.h"
extern "C" void usb_serial3_flush_output(void);
extern volatile bool dbcHangInBatch;
extern uint32_t dbcGuardSeconds, dbcGuardSlowSeconds, dbcGuardMinRate, dbcGuardRate, dbcGuardMaxGapUs, dbcGuardMaxGapAt;
void dbcGuardClear();
#endif

static const char *const HELP[] = {
  "help", "info", "registers", "log [COUNT]", "run", "stop", "step", "tick", "reset",
  "clock", "clock HZ", "clock faster", "clock slower", "switches", "switch NAME internal|bus",
  "list roms|carts|programs", "load rom|cart|program NAME", "unload", "save", "read ADDRESS [COUNT]",
  "snapshot", "upload SIZE CRC32 PATH", "data OFFSET HEX [CRC32]", "end", "cancel", "network", "network on|off|renew", "selftest", "counts [phase]",
#ifdef DBC_BUSLOG
  "buslog [COUNT]", "buslog clear", "pinbench", "batchstats", "usbhost on|off", "pitflag early|late",
#endif
#ifdef DBC_GUARD
  "guard", "guardclear", "lates", "bootloader", "reboot", "hang loop|isr",
#endif
#ifdef DBC_MOVELOG
  "movelog [COUNT]", "movelog clear",
#endif
};

bool Agent::ready() const { return waiting == W_NONE && cmd.settled(); }

void Agent::feed(uint8_t byte) {
  if (byte == '\r') return;
  if (byte == '\n') {
    line[length] = 0;
    if (overflow) failWith("bad", "The line was too long.");
    else execute(line);
    length = 0;
    overflow = false;
    return;
  }
  if (length < AGENT_LINE_MAX) line[length++] = (char)byte;
  else overflow = true;
}

void Agent::service() {
  if (waiting != W_NONE && cmd.settled()) finished();
}

//
// JSON
//

void Agent::string(const char *s) {
  out.print("\"");
  for (; *s; s++) {
    const unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') out.printf("\\%c", c);
    else if (c < 0x20) out.printf("\\u%04x", c);
    else out.write((const char *)&c, 1);
  }
  out.print("\"");
}

void Agent::failWith(const char *word, const char *message) {
  out.print("{\"ok\":false,\"error\":");
  string(word);
  out.print(",\"message\":");
  string(message);
  out.print("}\n");
}

void Agent::fail(CmdStatus status) {
  char message[160];
  if (status == CMD_CART) snprintf(message, sizeof(message), "%s %s.", cmdSentence(status), cartStatusMessage(cmd.cartStatus()));
  else if (status == CMD_UPLOAD) snprintf(message, sizeof(message), "%s: %s.", cmdSentence(status), cmd.uploadProblem());
  else snprintf(message, sizeof(message), "%s", cmdSentence(status));
  failWith(cmdWord(status), message);
}

void Agent::registersObject() {
  const w65c02_t &c = cmd.machine.cpu;
  out.printf("{\"pc\":%u,\"a\":%u,\"x\":%u,\"y\":%u,\"s\":%u,\"p\":%u,\"cycles\":%llu}", c.pc, c.a, c.x, c.y, c.s, c.p,
             (unsigned long long)cmd.machine.cycles);
}

// The last `count` cycles, oldest first.
void Agent::cycles(uint32_t count) {
  const Machine &m = cmd.machine;
  if (count > MACHINE_TRACE) count = MACHINE_TRACE;
  if (count > m.traceNext) count = m.traceNext;
  out.print("[");
  for (uint32_t i = count; i > 0; i--) {
    const TraceEntry &e = m.trace[(m.traceNext - i) & (MACHINE_TRACE - 1)];
    out.printf("%s{\"address\":%u,\"data\":%u,\"read\":%s,\"sync\":%s}", i == count ? "" : ",", e.address, e.data,
               (e.ctrl & W65C02_RWB) ? "true" : "false", (e.ctrl & W65C02_SYNC) ? "true" : "false");
  }
  out.print("]");
}

void Agent::info() {
  char text[96];
  out.print("{\"ok\":true,\"firmware\":\"DB Controller\",\"version\":");
  string(DBC_VERSION);
  out.printf(",\"running\":%s,\"frequency\":%u,\"clock\":", cmd.running() ? "true" : "false", (unsigned)cmd.frequency());
  string(frequencyLabel(cmd.frequency(), text, sizeof(text)));
  out.print(",\"rom\":");
  string(cmd.romName());
  out.print(",\"cart\":");
  if (cmd.machine.cartLoaded()) string(cmd.cartLine(text, sizeof(text)));
  else out.print("null");
  out.print(",\"program\":");
  string(cmd.programName());
  uint8_t pads[2];
  hal_psram_pads(pads);
  out.printf(",\"psram\":%u,\"psramPads\":[%u,%u],\"sd\":%s,\"time\":%u,\"heap\":%u,\"network\":", (unsigned)hal_psram_size(),
             (unsigned)pads[0], (unsigned)pads[1], hal_sd_present() ? "true" : "false", (unsigned)hal_clock_get(),
             (unsigned)hal_heap_used());
  network();
#ifdef DBC_PSRAM_DIAG
  psramDiag();
#endif
  out.print(",\"registers\":");
  registersObject();
  out.print("}\n");
}

#ifdef DBC_PSRAM_DIAG
// Diagnostic (Q12): FlexSPI2's chip-select sizes and state, the MPU's FlexSPI2
// region, where the first PSRAM allocation went, and the core's crash record
// (hal_teensy.cpp reads them).
extern const char *dbcPsramMode;
uint32_t dbcPsramDiag(uint32_t w[16]);
uint32_t dbcCrashRecord(uint32_t w[16]);
void Agent::psramDiag() {
  static const char *const NAMES[16] = { "mb", "pads", "first", "a1", "a2", "b1", "b2", "mcr0", "mcr1", "ahbcr",
                                         "sts0", "sts1", "sts2", "intr", "mpuBase", "mpuAttr" };
  uint32_t w[16];
  const uint32_t n = dbcPsramDiag(w);
  out.printf(",\"psdiag\":{\"mode\":\"%s\"", dbcPsramMode);
  for (uint32_t i = 0; i < n; i++) out.printf(",\"%s\":\"%08lX\"", NAMES[i], (unsigned long)w[i]);
  out.print(",\"crash\":");
  const uint32_t c = dbcCrashRecord(w);
  if (!c) { out.print("null}"); return; }
  out.print("[");
  for (uint32_t i = 0; i < c; i++) out.printf("%s\"%08lX\"", i ? "," : "", (unsigned long)w[i]);
  out.print("]}");
}
#endif

void Agent::selftest() {
  const SelfTestResult &r = cmd.selftestResult();
  out.printf("{\"ok\":true,\"selftest\":{\"running\":%s,\"frequency\":%u,\"millis\":%u,\"cycles\":%llu,\"externals\":%llu,"
             "\"moves\":%llu,\"yields\":%llu,\"batches\":%llu,\"lateIdles\":%llu,\"lateLatches\":%llu,",
             r.running ? "true" : "false", (unsigned)r.frequency, (unsigned)r.millis, (unsigned long long)r.cycles,
             (unsigned long long)r.externals, (unsigned long long)r.moves, (unsigned long long)r.yields,
             (unsigned long long)r.batches, (unsigned long long)r.lateIdles, (unsigned long long)r.lateLatches);
  out.printf("\"cpuShare\":%.3f,\"worstWakeLate\":%u,\"lowestLead\":%d,\"worstEnd\":%u,\"endMax\":%u,\"phi2Phase\":",
             (double)r.cpuShare, (unsigned)r.worstWakeLate, (int)r.lowestLead, (unsigned)r.worstEnd, (unsigned)BUS_END_MAX);
  if (r.phi2Measured) out.printf("%d", (int)r.phi2Phase);
  else out.print("null");
  out.printf(",\"cpuHz\":%u,\"busHz\":%u,\"psram\":%u,\"sd\":%s,\"sdReadMicros\":%d,\"storageBytes\":%u,\"longestPass\":%u,\"problems\":[",
             (unsigned)r.cpuHz, (unsigned)r.busHz, (unsigned)r.psram, r.sd ? "true" : "false", (int)r.sdReadMicros,
             (unsigned)r.storageBytes, (unsigned)r.longestPass);
  const char *problems[SELFTEST_PROBLEMS];
  const int n = cmd.selftestProblems(problems);
  for (int i = 0; i < n; i++) {
    if (i) out.print(",");
    string(problems[i]);
  }
  out.print("]}}\n");
}

// The network: null in a build without it.
void Agent::network() {
  const NetState *n = cmd.net;
  if (n == nullptr) return out.print("null");
  char text[16];
  out.printf("{\"on\":%s,\"listening\":%s,\"address\":", cmd.network() ? "true" : "false", n->listening ? "true" : "false");
  if (n->address) string(addressText(n->address, text, sizeof(text)));
  else out.print("null");
  out.printf(",\"port\":%u,\"answered\":%u,\"refused\":%u,\"dropped\":%u,\"renewals\":%u,\"renewed\":%u}", (unsigned)n->port,
             (unsigned)n->answered, (unsigned)n->refused, (unsigned)n->dropped, (unsigned)n->renewals, (unsigned)n->renewed);
}

void Agent::clock(bool choices) {
  char label[16];
  out.printf("{\"ok\":true,\"frequency\":%u,\"clock\":", (unsigned)cmd.frequency());
  string(frequencyLabel(cmd.frequency(), label, sizeof(label)));
  if (choices) {
    out.print(",\"choices\":[");
    for (int i = 0; i < FREQUENCIES; i++) out.printf("%s%u", i ? "," : "", (unsigned)FREQUENCY[i]);
    out.print("]");
  }
  out.print("}\n");
}

void Agent::switches() {
  out.print("{\"ok\":true,\"switches\":{");
  for (int s = 0; s < SWITCHES; s++) {
    out.printf("%s\"%s\":\"%s\"", s ? "," : "", SWITCH_WORD[s], cmd.internal((Switch)s) ? "internal" : "bus");
  }
  out.print("}}\n");
}

void Agent::finished() {
  const Waiting was = waiting;
  waiting = W_NONE;
  if (was == W_RUN) {
    out.printf("{\"ok\":true,\"running\":%s}\n", cmd.running() ? "true" : "false");
  } else if (was == W_CLOCK) {
    clock(false);
  } else if (was == W_SELFTEST) {
    selftest();
  } else {
    uint32_t ran = cmd.machine.traceNext - traceBefore;
    out.print("{\"ok\":true,\"cycles\":");
    cycles(ran);
    out.print(",\"registers\":");
    registersObject();
    out.print("}\n");
  }
}

//
// The commands
//

// A number: decimal, or hexadecimal after $ or 0x.
static bool number(const char *s, uint32_t &value) {
  if (s == NULL || !*s) return false;
  char *end;
  if (s[0] == '$') value = (uint32_t)strtoul(s + 1, &end, 16);
  else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) value = (uint32_t)strtoul(s + 2, &end, 16);
  else value = (uint32_t)strtoul(s, &end, 10);
  return *end == 0 && end != s;
}

static char *word(char **rest) {
  char *s = *rest;
  while (*s == ' ' || *s == '\t') s++;
  if (!*s) return NULL;
  char *start = s;
  while (*s && *s != ' ' && *s != '\t') s++;
  if (*s) *s++ = 0;
  *rest = s;
  return start;
}

static char *remainder(char **rest) {
  char *s = *rest;
  while (*s == ' ' || *s == '\t') s++;
  size_t n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
  return *s ? s : NULL;
}

void Agent::execute(char *text) {
  char *rest = text;
  const char *verb = word(&rest);
  if (verb == NULL) return;   // a blank line: nothing
  CmdStatus status;

  if (!strcasecmp(verb, "help")) {
    out.print("{\"ok\":true,\"commands\":[");
    for (unsigned i = 0; i < sizeof(HELP) / sizeof(HELP[0]); i++) {
      if (i) out.print(",");
      string(HELP[i]);
    }
    out.print("]}\n");
  } else if (!strcasecmp(verb, "info")) {
    info();
  } else if (!strcasecmp(verb, "registers")) {
    out.print("{\"ok\":true,\"registers\":");
    registersObject();
    out.print("}\n");
  } else if (!strcasecmp(verb, "log")) {
    uint32_t count = 16;
    const char *n = word(&rest);
    if (n && (!number(n, count) || count < 1 || count > MACHINE_TRACE)) return failWith("bad", "The count is 1 to 64.");
    out.print("{\"ok\":true,\"cycles\":");
    cycles(count);
    out.print("}\n");
#ifdef DBC_BUSLOG
  } else if (!strcasecmp(verb, "dbgregs")) {
#if defined(__IMXRT1062__)
    // The core's debug state: DHCSR, DEMCR, DWT_CTRL and the four comparators.
    volatile uint32_t *r = (volatile uint32_t *)0;
    (void)r;
    const uint32_t dhcsr = *(volatile uint32_t *)0xE000EDF0, demcr = *(volatile uint32_t *)0xE000EDFC, ctrl = *(volatile uint32_t *)0xE0001000;
    out.printf("{\"ok\":true,\"dhcsr\":%lu,\"demcr\":%lu,\"dwtctrl\":%lu,\"cyccnt\":%lu,\"comp\":[", (unsigned long)dhcsr, (unsigned long)demcr, (unsigned long)ctrl,
               (unsigned long)ARM_DWT_CYCCNT);
    for (int i = 0; i < 4; i++) {
      const uint32_t base = 0xE0001020u + 16u * (uint32_t)i;
      out.printf("%s[%lu,%lu,%lu]", i ? "," : "", (unsigned long)*(volatile uint32_t *)base, (unsigned long)*(volatile uint32_t *)(base + 4),
                 (unsigned long)*(volatile uint32_t *)(base + 8));
    }
    out.printf("],\"shcsr\":%lu,\"shpr3\":%lu}\n", (unsigned long)*(volatile uint32_t *)0xE000ED24, (unsigned long)*(volatile uint32_t *)0xE000ED20);
#else
    return failWith("bad", "Only on the Teensy.");
#endif
  } else if (!strcasecmp(verb, "pitflag")) {
#if defined(__IMXRT1062__)
    extern volatile bool dbcPitFlagLate;
    const char *n = word(&rest);
    if (n) dbcPitFlagLate = !strcasecmp(n, "late");
    out.printf("{\"ok\":true,\"pitflag\":\"%s\"}\n", dbcPitFlagLate ? "late" : "early");
#else
    return failWith("bad", "Only on the Teensy.");
#endif
  } else if (!strcasecmp(verb, "usbhost")) {
#if defined(__IMXRT1062__)
    extern volatile bool dbcUsbHostOff;
    const char *n = word(&rest);
    if (n) dbcUsbHostOff = !strcasecmp(n, "off");
    out.printf("{\"ok\":true,\"usbhost\":\"%s\"}\n", dbcUsbHostOff ? "off" : "on");
#else
    return failWith("bad", "Only on the Teensy.");
#endif
  } else if (!strcasecmp(verb, "batchstats")) {
    BusRunner &r = cmd.runner;
    out.printf("{\"ok\":true,\"longBatch\":%lu,\"longSite\":%u,\"farWake\":%lu,\"farSite\":%u,\"farB\":%lu,\"farS\":%ld,\"period\":%lu,\"B\":%lu,\"longEnd\":%lu,\"longEndAddr\":%u,\"longEndCtrl\":%u,\"longEndExternal\":%d,\"endBudget\":%lu,\"maxGap\":%lu,\"gapFrom\":%u,\"gapTo\":%u,\"events\":%u,\"stage\":%u,\"rtcTicks\":%lu,\"stallAt\":%lu}\n",
               (unsigned long)r.statLongBatch, r.statLongSite, (unsigned long)r.statFarWake, r.statFarSite, (unsigned long)r.statFarB,
               (long)r.statFarS, (unsigned long)r.period(), (unsigned long)r.nextPeriod(), (unsigned long)r.statLongEnd, r.statLongEndAddr,
               r.statLongEndCtrl, r.statLongEndExternal ? 1 : 0, (unsigned long)r.endBudget, (unsigned long)r.statMaxGap, r.statGapFrom, r.statGapTo, r.statEventsAtGap, r.statStageAtGap, (unsigned long)r.statRtcAtGap, (unsigned long)r.statStallAt);
    r.statsClear();
  } else if (!strcasecmp(verb, "pinbench")) {
#if defined(__IMXRT1062__)
    uint32_t c[BUS_PINBENCH];
    uint32_t p[3];
    cmd.runner.lock();
    busPinBench(c);
    cmd.runner.benchPins(p);
    cmd.runner.unlock();
    out.print("{\"ok\":true,\"clocks\":[");
    for (int k = 0; k < BUS_PINBENCH; k++) out.printf("%s%lu", k ? "," : "", (unsigned long)c[k]);
    out.printf("],\"putIdle\":%lu,\"readThenIdle\":%lu,\"writeThenIdle\":%lu}\n", (unsigned long)p[0], (unsigned long)p[1], (unsigned long)p[2]);
#else
    return failWith("bad", "Only on the Teensy.");
#endif
  } else if (!strcasecmp(verb, "buslog")) {
    // The diagnostic build's record of external cycles, oldest first.
    BusRunner &r = cmd.runner;
    const char *n = word(&rest);
    if (n && !strcasecmp(n, "clear")) {
      r.busLogClear();
      out.print("{\"ok\":true}\n");
      return;
    }
    uint32_t count = BUSLOG_SIZE;
    if (n && (!number(n, count) || count < 1 || count > BUSLOG_SIZE)) return failWith("bad", "The count is 1 to 64.");
    const uint32_t have = r.busLogNext < BUSLOG_SIZE ? r.busLogNext : BUSLOG_SIZE;
    if (count > have) count = have;
    out.printf("{\"ok\":true,\"frozen\":%s,\"written\":%lu,\"entries\":[", r.busLogFrozen ? "true" : "false", (unsigned long)r.busLogNext);
    for (uint32_t i = 0; i < count; i++) {
      const BusLogEntry &e = r.busLog[(r.busLogNext - count + i) % BUSLOG_SIZE];
      out.printf("%s{\"period\":%lu,\"address\":%u,\"rwb\":%d,\"data\":%u,\"early\":%u,\"late\":%u,\"flags\":%u,\"ahead\":%d,\"putFrom\":%d,\"put\":%d,\"latchFrom\":%d,\"latch\":%d,\"idleFrom\":%d,\"idle\":%d,\"wakeLate\":%u}",
                 i ? "," : "", (unsigned long)e.period, e.address, (e.ctrl & W65C02_RWB) ? 1 : 0, e.data, e.early, e.late, e.flags,
                 e.ahead, e.putFrom, e.put, e.latchFrom, e.latch, e.idleFrom, e.idle, e.wakeLate);
    }
    out.print("]}\n");
#endif
#ifdef DBC_MOVELOG
  } else if (!strcasecmp(verb, "movelog")) {
    // The diagnostic build's record of moved cycles, oldest first.
    BusRunner &r = cmd.runner;
    const char *n = word(&rest);
    if (n && !strcasecmp(n, "clear")) {
      r.moveLogClear();
      out.print("{\"ok\":true}\n");
      return;
    }
    uint32_t count = BusRunner::MOVELOG_SIZE;
    if (n && (!number(n, count) || count < 1 || count > BusRunner::MOVELOG_SIZE)) return failWith("bad", "The count is 1 to 32.");
    const uint32_t have = r.moveLogNext < BusRunner::MOVELOG_SIZE ? r.moveLogNext : BusRunner::MOVELOG_SIZE;
    if (count > have) count = have;
    out.printf("{\"ok\":true,\"frozen\":%s,\"written\":%lu,\"entries\":[", r.moveLogFrozen ? "true" : "false", (unsigned long)r.moveLogNext);
    for (uint32_t i = 0; i < count; i++) {
      const BusRunner::MoveLogEntry &e = r.moveLog[(r.moveLogNext - count + i) % BusRunner::MOVELOG_SIZE];
      out.printf("%s{\"period\":%lu,\"address\":%u,\"reason\":%u,\"skip\":%u,\"past\":%ld,\"batchLate\":%lu,\"sinceEntry\":%lu,\"pc\":%lu}",
                 i ? "," : "", (unsigned long)e.period, e.address, e.reason, e.skip, (long)e.past, (unsigned long)e.batchLate,
                 (unsigned long)e.sinceEntry, (unsigned long)e.pc);
    }
    out.print("]}\n");
#endif
  } else if (!strcasecmp(verb, "run") || !strcasecmp(verb, "stop")) {
    status = !strcasecmp(verb, "run") ? cmd.run() : cmd.stop();
    if (status != CMD_OK) return fail(status);
    waiting = W_RUN;
    if (cmd.settled()) finished();
  } else if (!strcasecmp(verb, "step") || !strcasecmp(verb, "tick")) {
    traceBefore = cmd.machine.traceNext;
    status = !strcasecmp(verb, "step") ? cmd.stepInstruction() : cmd.stepCycle();
    if (status != CMD_OK) return fail(status);
    waiting = W_STEP;
  } else if (!strcasecmp(verb, "reset")) {
    cmd.reset();
    out.print("{\"ok\":true}\n");
  } else if (!strcasecmp(verb, "clock")) {
    const char *arg = word(&rest);
    if (arg == NULL) return clock(true);
    uint32_t hz = 0;
    if (!strcasecmp(arg, "faster")) status = cmd.faster();
    else if (!strcasecmp(arg, "slower")) status = cmd.slower();
    else if (number(arg, hz)) status = cmd.setFrequency(hz);
    else status = CMD_BAD;
    if (status != CMD_OK) return fail(status);
    waiting = W_CLOCK;
    if (cmd.settled()) finished();
  } else if (!strcasecmp(verb, "switches")) {
    switches();
  } else if (!strcasecmp(verb, "switch")) {
    const char *name = word(&rest), *how = word(&rest);
    const int s = name ? switchFromWord(name) : -1;
    if (s < 0 || how == NULL || (strcasecmp(how, "internal") && strcasecmp(how, "bus"))) {
      return failWith("bad", "switch ram|rom|ramcard|rtc|storage|serial|gpio internal|bus");
    }
    cmd.setSwitch((Switch)s, !strcasecmp(how, "internal"));
    switches();
  } else if (!strcasecmp(verb, "list")) {
    const char *what = word(&rest);
    int folder = -1;
    if (what && !strcasecmp(what, "roms")) folder = FOLDER_ROMS;
    if (what && !strcasecmp(what, "carts")) folder = FOLDER_CARTS;
    if (what && !strcasecmp(what, "programs")) folder = FOLDER_PROGRAMS;
    if (folder < 0) return failWith("bad", "list roms|carts|programs");
    status = cmd.list((Folder)folder);
    if (status != CMD_OK) return fail(status);
    out.print("{\"ok\":true,\"folder\":");
    string(FOLDER_PATH[folder]);
    out.print(",\"files\":[");
    for (uint16_t i = 0; i < cmd.fileCount(); i++) {
      if (i) out.print(",");
      string(cmd.fileName(i));
    }
    out.print("]}\n");
  } else if (!strcasecmp(verb, "load")) {
    const char *what = word(&rest);
    const char *name = remainder(&rest);
    if (what == NULL || name == NULL) return failWith("bad", "load rom|cart|program NAME");
    char line[96];
    if (!strcasecmp(what, "rom")) status = cmd.loadROM(name);
    else if (!strcasecmp(what, "cart")) status = cmd.loadCart(name);
    else if (!strcasecmp(what, "program")) status = cmd.loadProgram(name);
    else return failWith("bad", "load rom|cart|program NAME");
    if (status != CMD_OK) return fail(status);
    out.printf("{\"ok\":true,\"%s\":", !strcasecmp(what, "rom") ? "rom" : !strcasecmp(what, "cart") ? "cart" : "program");
    string(!strcasecmp(what, "cart") ? cmd.cartLine(line, sizeof(line)) : name);
    out.print("}\n");
  } else if (!strcasecmp(verb, "unload") || !strcasecmp(verb, "save")) {
    status = !strcasecmp(verb, "unload") ? cmd.unloadCart() : cmd.saveCart();
    if (status != CMD_OK) return fail(status);
    out.print("{\"ok\":true}\n");
  } else if (!strcasecmp(verb, "read")) {
    uint32_t address = 0, count = 1;
    const char *a = word(&rest), *n = word(&rest);
    if (!number(a, address) || address > 0xFFFF || (n && (!number(n, count) || count < 1 || count > 256))) {
      return failWith("bad", "read ADDRESS [COUNT], the count 1 to 256");
    }
    out.printf("{\"ok\":true,\"address\":%u,\"bytes\":\"", (unsigned)address);
    for (uint32_t i = 0; i < count; i++) {
      const uint16_t at = (uint16_t)(address + i);
      if (cmd.readable(at)) out.printf("%02X", cmd.peek(at));
      else out.print("--");
    }
    out.print("\"}\n");
  } else if (!strcasecmp(verb, "snapshot")) {
    char path[64];
    status = cmd.snapshot(path, sizeof(path));
    if (status != CMD_OK) return fail(status);
    out.print("{\"ok\":true,\"path\":");
    string(path);
    out.print("}\n");
  } else if (!strcasecmp(verb, "upload")) {
    uint32_t size, crc;
    const char *s = word(&rest), *c = word(&rest);
    const char *path = remainder(&rest);
    char *end;
    crc = c ? (uint32_t)strtoul(c, &end, 16) : 0;
    if (!number(s, size) || c == NULL || *end || path == NULL) return failWith("bad", "upload SIZE CRC32 PATH, the CRC in hexadecimal");
    status = cmd.uploadBegin(path, size, true, crc, true);
    if (status != CMD_OK) return fail(status);
    out.print("{\"ok\":true,\"path\":");
    string(path);
    out.print("}\n");
  } else if (!strcasecmp(verb, "data")) {
    uint32_t offset;
    const char *o = word(&rest), *hex = word(&rest), *c = word(&rest);
    const size_t digits = hex ? strlen(hex) : 0;
    if (!number(o, offset) || digits == 0 || digits % 2 || digits > 512 || word(&rest)) {
      return failWith("bad", "data OFFSET HEX [CRC32], up to 256 bytes");
    }
    uint8_t bytes[256];
    for (size_t i = 0; i < digits / 2; i++) {
      char pair[3] = { hex[2 * i], hex[2 * i + 1], 0 };
      char *end;
      bytes[i] = (uint8_t)strtoul(pair, &end, 16);
      if (*end || !isxdigit((unsigned char)pair[0])) return failWith("bad", "data OFFSET HEX [CRC32], up to 256 bytes");
    }
    // The piece's own CRC-32, when given: a piece that doesn't match is
    // refused and the upload left where it was, so it can be sent again.
    if (c && cmd.uploading()) {
      char *end;
      const uint32_t crc = (uint32_t)strtoul(c, &end, 16);
      if (*end || !isxdigit((unsigned char)c[0])) return failWith("bad", "data OFFSET HEX [CRC32], the CRC in hexadecimal");
      if (crc32Update(0, bytes, (uint32_t)(digits / 2)) != crc) {
        return failWith("piece", "The piece's CRC-32 isn't the one given: send it again.");
      }
    }
    status = cmd.uploadData(offset, bytes, (uint32_t)(digits / 2));
    if (status != CMD_OK) return fail(status);
    out.printf("{\"ok\":true,\"received\":%u}\n", (unsigned)cmd.uploaded());
  } else if (!strcasecmp(verb, "end")) {
    const uint32_t size = cmd.uploaded();
    status = cmd.uploadEnd();
    if (status != CMD_OK) return fail(status);
    out.printf("{\"ok\":true,\"size\":%u}\n", (unsigned)size);
  } else if (!strcasecmp(verb, "cancel")) {
    cmd.uploadCancel();
    out.print("{\"ok\":true}\n");
  } else if (!strcasecmp(verb, "selftest")) {
    status = cmd.selftest();
    if (status != CMD_OK) return fail(status);
    waiting = W_SELFTEST;
  } else if (!strcasecmp(verb, "counts")) {
    const char *what = word(&rest);
    if (what && strcasecmp(what, "phase")) return failWith("bad", "counts [phase]");
    RunCounts c;
    cmd.counts(c, what != NULL);
    out.printf("{\"ok\":true,\"counts\":{\"running\":%s,\"frequency\":%u,\"millis\":%u,\"cpuHz\":%u,\"cycles\":%llu,"
               "\"externals\":%llu,\"moves\":%llu,\"yields\":%llu,\"batches\":%llu,\"lateIdles\":%llu,\"lateLatches\":%llu,"
               "\"busyClocks\":%llu,\"phi2Phase\":",
               c.running ? "true" : "false", (unsigned)c.frequency, (unsigned)c.millis, (unsigned)c.cpuHz,
               (unsigned long long)c.cycles, (unsigned long long)c.externals, (unsigned long long)c.moves,
               (unsigned long long)c.yields, (unsigned long long)c.batches, (unsigned long long)c.lateIdles,
               (unsigned long long)c.lateLatches, (unsigned long long)c.busyClocks);
    if (c.phi2Measured) out.printf("%d", (int)c.phi2Phase);
    else out.print("null");
    out.print("}}\n");
  } else if (!strcasecmp(verb, "network")) {
    const char *how = word(&rest);
    if (how) {
      if (!strcasecmp(how, "renew")) status = cmd.renewNetwork();
      else if (!strcasecmp(how, "on") || !strcasecmp(how, "off")) status = cmd.setNetwork(!strcasecmp(how, "on"));
      else return failWith("bad", "network on|off|renew");
      if (status != CMD_OK) return fail(status);
    }
    out.print("{\"ok\":true,\"network\":");
    network();
    out.print("}\n");
#ifdef DBC_GUARD
  // The guarded release's (src/main.cpp, DBC_GUARD): the guard and the figures a soak watches.
  } else if (!strcasecmp(verb, "guard")) {
    const GuardState &g = guard();
    out.printf("{\"ok\":true,\"fw\":\"dbc-guard\",\"build\":\"%08lx\",\"mode\":\"%s\",\"reason\":\"%s\",\"srsr\":%lu,\"boots\":%lu,"
               "\"watchdogResets\":%lu,\"faultResets\":%lu,\"warnings\":%lu,\"warningsThisBoot\":%lu,", (unsigned long)g.build,
               g.safe ? "safe" : "normal", g.reason, (unsigned long)g.srsr, (unsigned long)g.boots, (unsigned long)g.watchdogResets,
               (unsigned long)g.faultResets, (unsigned long)g.warnings, (unsigned long)g.warningsThisBoot);
    uint32_t crash[7];
    if (guardCrash(crash)) {
      out.printf("\"crash\":{\"cfsr\":%lu,\"hfsr\":%lu,\"mmfar\":%lu,\"bfar\":%lu,\"ret\":%lu,\"xpsr\":%lu,\"time\":%lu},",
                 (unsigned long)crash[0], (unsigned long)crash[1], (unsigned long)crash[2], (unsigned long)crash[3],
                 (unsigned long)crash[4], (unsigned long)crash[5], (unsigned long)crash[6]);
    } else {
      out.print("\"crash\":null,");
    }
    if (g.haveLast) {
      out.printf("\"lastWarning\":{\"pc\":%lu,\"lr\":%lu,\"exc\":%lu,\"cyccnt\":%lu,\"uptimeMs\":%lu,\"boot\":%lu,\"batchUs\":%lu,"
                 "\"loopPc\":%lu,\"loopLr\":%lu,\"bootMs\":%lu,\"stage\":%lu},",
                 (unsigned long)g.last.pc, (unsigned long)g.last.lr, (unsigned long)(g.last.xpsr & 0x1FF), (unsigned long)g.last.cyccnt,
                 (unsigned long)g.last.uptimeMs, (unsigned long)g.last.boot, (unsigned long)(g.last.batchClocks / 600u),
                 (unsigned long)g.last.loopPc, (unsigned long)g.last.loopLr, (unsigned long)g.last.bootMs, (unsigned long)g.last.stage);
    } else {
      out.print("\"lastWarning\":null,");
    }
    // The batches write these 64-bit counters: read twice until they agree.
    uint64_t cyclesRun, moves;
    do { cyclesRun = *(volatile uint64_t *)&cmd.runner.cyclesRun; } while (cyclesRun != *(volatile uint64_t *)&cmd.runner.cyclesRun);
    do { moves = *(volatile uint64_t *)&cmd.runner.moves; } while (moves != *(volatile uint64_t *)&cmd.runner.moves);
    out.printf("\"running\":%s,\"hz\":%lu,\"cycles\":%llu,\"seconds\":%lu,\"slowSeconds\":%lu,\"rate\":%lu,\"minRate\":%lu,",
               cmd.runner.stopped() ? "false" : "true", (unsigned long)(600000000u / cmd.runner.period()),
               (unsigned long long)cyclesRun, (unsigned long)dbcGuardSeconds, (unsigned long)dbcGuardSlowSeconds,
               (unsigned long)dbcGuardRate, (unsigned long)(dbcGuardMinRate == UINT32_MAX ? 0 : dbcGuardMinRate));
    out.printf("\"maxGapUs\":%lu,\"maxGapAtCyccnt\":%lu,\"lates\":%lu,\"longestBatchUs\":%lu,\"longestBatchPc6502\":%u,\"moves\":%llu,"
               "\"worstWakeLate\":%lu,\"lowestLead\":%ld}\n",
               (unsigned long)dbcGuardMaxGapUs, (unsigned long)dbcGuardMaxGapAt, (unsigned long)coreLateCount,
               (unsigned long)(coreLongestBatch / 600u), (unsigned)coreLongestBatchPc, (unsigned long long)moves,
               (unsigned long)cmd.runner.worstWakeLate, (long)cmd.runner.lowestLead);
  } else if (!strcasecmp(verb, "guardclear")) {
    dbcGuardClear();
    guardClear();
    cmd.runner.clearWorst();
    out.print("{\"ok\":true}\n");
  } else if (!strcasecmp(verb, "lates")) {
    const uint32_t total = coreLateCount, n = total < CORE_LATES ? total : CORE_LATES;
    out.printf("{\"ok\":true,\"count\":%lu,\"lates\":[", (unsigned long)total);
    for (uint32_t i = 0; i < n; i++) {
      const volatile CoreLate &l = coreLate[(total - n + i) % CORE_LATES];
      out.printf("%s{\"us\":%lu,\"pc\":%lu,\"lr\":%lu,\"exc\":%lu,\"cyccnt\":%lu,\"progClocks\":%lu}", i ? "," : "",
                 (unsigned long)(l.clocks / 600u), (unsigned long)l.pc, (unsigned long)l.lr, (unsigned long)(l.xpsr & 0x1FF),
                 (unsigned long)l.cyccnt, (unsigned long)l.progClocks);
    }
    out.print("]}\n");
  } else if (!strcasecmp(verb, "bootloader") || !strcasecmp(verb, "reboot") || !strcasecmp(verb, "hang")) {
    // Only from a USB port: over the network the answer could never leave, and nobody on the LAN should.
    if (out.portNumber() == OUTPUT_KEPT) return failWith("bad", "Only on the agent's USB port.");
    const char *how = !strcasecmp(verb, "hang") ? word(&rest) : nullptr;
    if (!strcasecmp(verb, "hang") && (!how || (strcasecmp(how, "loop") && strcasecmp(how, "isr")))) return failWith("bad", "hang loop or isr.");
    if (how) out.printf("{\"ok\":true,\"hang\":\"%s\"}\n", how);
    else out.printf("{\"ok\":true,\"%s\":true}\n", verb);
    // The answer out of the port before what doesn't come back.
    const uint32_t from = hal_millis();
    while (hal_millis() - from < 200) {
      guardFeed();
      out.flush();
    }
    usb_serial3_flush_output();
    const uint32_t settle = hal_millis();
    while (hal_millis() - settle < 50) guardFeed();
    if (!strcasecmp(verb, "bootloader")) guardBootloader();
    if (!strcasecmp(verb, "reboot")) guardReboot();
    if (how && !strcasecmp(how, "isr")) dbcHangInBatch = true;
    for (;;) __asm__ volatile("");
#endif
  } else {
    failWith("bad", "Not a command: help lists them.");
  }
}
