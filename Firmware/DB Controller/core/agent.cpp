// agent.cpp: the core build's agent, on the Teensy's one USB serial port. A
// line in, one line of JSON out, as the release's agent answers:
// {"ok":true,...} or {"ok":false,"error":WORD,"message":TEXT}.
//
//   info                    everything below, at once: the guard, the runner, the figures
//   anomalies               the last 32 things a soak should hear about, oldest first
//   lates                   the last 16 batches that started late: by how much, and the code each interrupted
//   clear                   the figures, the anomalies, the guard's counts and the crash record forgotten
//   start [klaus|bios|idle] the workload from the beginning (default klaus); leaves safe mode
//   stop                    the same as start idle
//   freq HZ                 PHI2's frequency, 1 to 1,000,000; the workload starts again
//   regs                    the 6502's registers
//   peek ADDR [COUNT]       memory as the 6502 sees it: ADDR in hex, COUNT in decimal (the I/O windows read FF)
//   bootloader              the Teensy's bootloader, for an upload (the watchdog stretched first)
//   reboot                  a plain restart, in normal mode
//   sd on|off               the SD rung only: the card asked every half second as the release does, or left
//                           alone (the BIOS then from flash): a control on the same build
//   console, type TEXT      the cards rung only: the Serial Card's last output; TEXT and a CR typed to it
//   hang loop|isr|fault|bus a hang on purpose, to prove the recovery (guard.h):
//                           loop() spinning; a batch that never ends; a fault;
//                           a read of a peripheral whose clock is off (the bus
//                           waits for ever: the one only the watchdog's reset can end)
//
// Nothing here waits for the port: what it can't take now waits in a buffer.
#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"
#include "guard.h"
#if defined(DBC_CORE_SD) || defined(DBC_CORE_PORTS)
#include "../lib/hal/hal.h"
#endif

static char pending[8192];
static uint32_t pendingFrom = 0, pendingTo = 0;
static uint32_t dropped = 0;

// The agent's port: the one USB serial port; in the ports rung, the third, through
// the release's own hal_port_read/write (its part-filled packet sent by hal_poll()).
#ifdef DBC_CORE_PORTS
static int32_t agentRead(uint8_t *bytes, uint32_t size) { return hal_port_read(HAL_PORT_AGENT, bytes, size); }
static int32_t agentWrite(const char *bytes, uint32_t size) { return hal_port_write(HAL_PORT_AGENT, (const uint8_t *)bytes, size); }
static void agentFlush() { usb_serial3_flush_output(); }
#else
static int32_t agentRead(uint8_t *bytes, uint32_t size) { return usb_serial_read(bytes, size); }
static int32_t agentWrite(const char *bytes, uint32_t size) {
  if (!usb_configuration) return (int32_t)size;
  const int room = usb_serial_write_buffer_free();
  if (room <= 0) return 0;
  return usb_serial_write(bytes, size < (uint32_t)room ? size : (uint32_t)room);
}
static void agentFlush() { usb_serial_flush_output(); }
#endif

static void drain() {
  while (pendingFrom < pendingTo) {
    const int32_t took = agentWrite(pending + pendingFrom, pendingTo - pendingFrom);
    if (took <= 0) break;
    pendingFrom += (uint32_t)took;
  }
  if (pendingFrom == pendingTo) {
    // The ports rung leaves the part-filled packet to the release's own sending
    // (QuadTimer 1's interrupt, or hal_poll()'s flushAgentPort() 250 us on), as
    // the release does; in safe mode hal_poll() doesn't run, so it is sent now.
#ifdef DBC_CORE_PORTS
    if (pendingTo && !coreRungStarted()) agentFlush();
#else
    if (pendingTo) agentFlush();
#endif
    pendingFrom = pendingTo = 0;
  }
}

// One reply, built up, then queued whole.
static char reply[4096];
static uint32_t replyLen = 0;

static void add(const char *format, ...) {
  if (replyLen >= sizeof(reply) - 1) return;
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(reply + replyLen, sizeof(reply) - replyLen, format, args);
  va_end(args);
  if (n > 0) replyLen += (uint32_t)n;
  if (replyLen > sizeof(reply) - 1) replyLen = sizeof(reply) - 1;
}

static void send() {
  add("\n");
  if (pendingTo + replyLen > sizeof(pending)) {
    memmove(pending, pending + pendingFrom, pendingTo - pendingFrom);
    pendingTo -= pendingFrom;
    pendingFrom = 0;
  }
  if (pendingTo + replyLen <= sizeof(pending)) {
    memcpy(pending + pendingTo, reply, replyLen);
    pendingTo += replyLen;
  } else {
    dropped++;
  }
  replyLen = 0;
  drain();
}

// The reply out of the port before something that won't come back.
static void sendAndWait() {
  send();
  const uint32_t from = millis();
  while (pendingFrom < pendingTo && millis() - from < 200) {
    guardFeed();
    drain();
  }
  agentFlush();
  const uint32_t settle = millis();
  while (millis() - settle < 50) guardFeed();
}

static void fail(const char *error, const char *message) {
  replyLen = 0;
  add("{\"ok\":false,\"error\":\"%s\",\"message\":\"%s\"}", error, message);
  send();
}

static void addU64(const char *name, uint64_t v) {
  char digits[24];
  int i = sizeof(digits) - 1;
  digits[i] = 0;
  do {
    digits[--i] = (char)('0' + v % 10);
    v /= 10;
  } while (v && i > 0);
  add("\"%s\":%s", name, digits + i);
}

static uint64_t read64(const uint64_t &value) {
  const volatile uint64_t *v = &value;
  uint64_t a, b;
  do {
    a = *v;
    b = *v;
  } while (a != b);
  return a;
}

// The Teensy core's own crash record (its fault handler writes it, at the top
// of RAM2), if one is there and whole.
static const arm_fault_info_struct *crashRecord() {
  const arm_fault_info_struct *info = (const arm_fault_info_struct *)0x2027FF80;
  if (info->len != sizeof(*info) / 4) return nullptr;
  uint32_t crc = 0xFFFFFFFF;
  const uint32_t *p = (const uint32_t *)info, *end = p + (sizeof(*info) / 4 - 1);
  while (p < end) {
    crc ^= *p++;
    for (int i = 0; i < 32; i++) crc = (crc >> 1) ^ (crc & 1) * 0xEDB88320;
  }
  return crc == info->crc ? info : nullptr;
}

static void crashClear() {
  arm_fault_info_struct *info = (arm_fault_info_struct *)0x2027FF80;
  info->len = 0;
  info->crc = 0;
  arm_dcache_flush(info, sizeof(*info));
}

static void addSnapshot(const char *name, const GuardSnapshot &s) {
  add("\"%s\":{\"pc\":%lu,\"lr\":%lu,\"xpsr\":%lu,\"exc\":%lu,\"cyccnt\":%lu,\"uptimeMs\":%lu,\"boot\":%lu,\"batchUs\":%lu,"
      "\"loopPc\":%lu,\"loopLr\":%lu,\"bootMs\":%lu,\"stage\":%lu}",
      name, (unsigned long)s.pc, (unsigned long)s.lr, (unsigned long)s.xpsr, (unsigned long)(s.xpsr & 0x1FF),
      (unsigned long)s.cyccnt, (unsigned long)s.uptimeMs, (unsigned long)s.boot,
      (unsigned long)(s.batchClocks / (BUS_CPU_HZ / 1000000u)), (unsigned long)s.loopPc, (unsigned long)s.loopLr,
      (unsigned long)s.bootMs, (unsigned long)s.stage);
}

static void info() {
  const GuardState &g = guard();
  add("{\"ok\":true,\"fw\":\"dbc-core\",\"build\":\"%08lx\",\"mode\":\"%s\",\"reason\":\"%s\",\"srsr\":%lu,\"gpr5\":%lu,"
      "\"fresh\":%s,\"boots\":%lu,\"watchdogResets\":%lu,\"faultResets\":%lu,\"warnings\":%lu,\"warningsThisBoot\":%lu,",
      (unsigned long)g.build, g.safe ? "safe" : "normal", g.reason, (unsigned long)g.srsr, (unsigned long)g.gpr5,
      g.fresh ? "true" : "false", (unsigned long)g.boots, (unsigned long)g.watchdogResets, (unsigned long)g.faultResets,
      (unsigned long)g.warnings, (unsigned long)g.warningsThisBoot);
  if (g.haveLast) addSnapshot("lastWarning", g.last);
  else add("\"lastWarning\":null");
  const arm_fault_info_struct *crash = crashRecord();
  if (crash) {
    add(",\"crash\":{\"ipsr\":%lu,\"cfsr\":%lu,\"hfsr\":%lu,\"mmfar\":%lu,\"bfar\":%lu,\"ret\":%lu,\"xpsr\":%lu,\"time\":%lu}",
        (unsigned long)crash->ipsr, (unsigned long)crash->cfsr, (unsigned long)crash->hfsr, (unsigned long)crash->mmfar,
        (unsigned long)crash->bfar, (unsigned long)crash->ret, (unsigned long)crash->xpsr, (unsigned long)crash->time);
  } else {
    add(",\"crash\":null");
  }
  add(",\"srcScr\":%lu,\"uptimeMs\":%lu,\"cyccnt\":%lu,\"workload\":\"%s\",\"loading\":%s,\"running\":%s,\"hz\":%lu,",
      (unsigned long)SRC_SCR, (unsigned long)millis(), (unsigned long)ARM_DWT_CYCCNT, workloadName(coreWorkload()),
      coreLoading() ? "true" : "false", runner.stopped() ? "false" : "true", (unsigned long)coreFrequency());
#if defined(DBC_CORE_PORTS)
  add("\"psram\":%lu,", (unsigned long)hal_psram_size());
  add("\"rung\":\"ports\",\"sd\":%s,\"console\":%lu,\"serviceMaxUs\":%lu,\"net\":\"%s\",\"netAddress\":%lu,",
      hal_sd_present() ? "true" : "false", (unsigned long)coreConsoleTotal(), (unsigned long)coreServiceMaxUs, coreNetState(),
      (unsigned long)coreNetAddress());
#elif defined(DBC_CORE_NET)
  add("\"rung\":\"net\",\"sd\":%s,\"console\":%lu,\"serviceMaxUs\":%lu,\"net\":\"%s\",\"netAddress\":%lu,",
      hal_sd_present() ? "true" : "false", (unsigned long)coreConsoleTotal(), (unsigned long)coreServiceMaxUs, coreNetState(),
      (unsigned long)coreNetAddress());
#elif defined(DBC_CORE_USBHOST)
  add("\"rung\":\"usbhost\",\"sd\":%s,\"console\":%lu,\"serviceMaxUs\":%lu,", hal_sd_present() ? "true" : "false",
      (unsigned long)coreConsoleTotal(), (unsigned long)coreServiceMaxUs);
#elif defined(DBC_CORE_CARDS)
  add("\"rung\":\"cards\",\"sd\":%s,\"console\":%lu,\"serviceMaxUs\":%lu,", hal_sd_present() ? "true" : "false",
      (unsigned long)coreConsoleTotal(), (unsigned long)coreServiceMaxUs);
#elif defined(DBC_CORE_SD)
  add("\"rung\":\"sd\",\"sd\":%s,", hal_sd_present() ? "true" : "false");
#else
  add("\"rung\":\"core\",\"sd\":null,");
#endif
  add("\"romSource\":\"%s\",\"romCrc\":\"%08lx\",\"romIsBuiltInBios\":%s,\"sdPolling\":%s,", coreRomSource(),
      (unsigned long)coreRomCrc(), coreRomIsBuiltInBios() ? "true" : "false", coreSdPolling() ? "true" : "false");
  addU64("cycles", read64(runner.cyclesRun));
  add(",");
  addU64("batches", read64(runner.batches));
  add(",");
  addU64("yields", read64(runner.yields));
  add(",");
  addU64("moves", read64(runner.moves));
  add(",");
  addU64("externals", read64(runner.externals));
  add(",");
  addU64("lateIdles", read64(runner.lateIdles));
  add(",");
  addU64("lateLatches", read64(runner.lateLatches));
  add(",\"worstWakeLate\":%lu,\"lowestLead\":%ld,\"worstEnd\":%lu,\"endBudget\":%lu,", (unsigned long)runner.worstWakeLate,
      (long)runner.lowestLead, (unsigned long)runner.worstEnd, (unsigned long)runner.endBudget);
  add("\"seconds\":%lu,\"slowSeconds\":%lu,\"rate\":%lu,\"minRate\":%lu,\"busyPermille\":%lu,\"maxBusyPermille\":%lu,",
      (unsigned long)stats.seconds, (unsigned long)stats.slowSeconds, (unsigned long)stats.lastRate,
      (unsigned long)(stats.minRate == UINT32_MAX ? 0 : stats.minRate), (unsigned long)stats.lastBusyPermille,
      (unsigned long)stats.maxBusyPermille);
  add("\"lates\":%lu,\"longestBatchUs\":%lu,\"longestBatchAt\":%lu,\"longestBatchPc6502\":%u,\"longestBatchAddr\":%u,",
      (unsigned long)coreLateCount, (unsigned long)(coreLongestBatch / (BUS_CPU_HZ / 1000000u)), (unsigned long)coreLongestBatchAt,
      (unsigned)coreLongestBatchPc, (unsigned)coreLongestBatchAddr);
  add("\"maxGapUs\":%lu,\"maxGapAtCyccnt\":%lu,\"maxGapAtMs\":%lu,\"noBatch\":%lu,\"anomalies\":%lu,\"dropped\":%lu,",
      (unsigned long)stats.maxGapUs, (unsigned long)stats.maxGapAtCyccnt, (unsigned long)stats.maxGapAtMs,
      (unsigned long)stats.noBatch, (unsigned long)stats.anomalyCount, (unsigned long)dropped);
  add("\"klaus\":{\"test\":\"%s\",\"passes\":[%lu,%lu],\"failures\":%lu,\"lost\":%lu,",
      coreKlausTest() ? "extended" : "functional", (unsigned long)stats.passes[0], (unsigned long)stats.passes[1],
      (unsigned long)stats.failures, (unsigned long)stats.lost);
  addU64("sinceLoad", coreCyclesSinceLoad());
  add(",\"lastFail\":{\"pc\":%u,\"test\":%u,\"case\":%u}}}", stats.lastFailPc, stats.lastFailTest, stats.lastFailCase);
  send();
}

static void listAnomalies() {
  add("{\"ok\":true,\"anomalies\":[");
  const uint32_t total = stats.anomalyCount;
  const uint32_t n = total < CORE_ANOMALIES ? total : CORE_ANOMALIES;
  for (uint32_t i = 0; i < n; i++) {
    const Anomaly &a = anomalies[(total - n + i) % CORE_ANOMALIES];
    add("%s{\"n\":%lu,\"kind\":\"%s\",\"uptimeMs\":%lu,\"cyccnt\":%lu,\"value\":%lu,\"extra\":%lu}", i ? "," : "",
        (unsigned long)(total - n + i + 1), a.kind, (unsigned long)a.uptimeMs, (unsigned long)a.cyccnt,
        (unsigned long)a.value, (unsigned long)a.extra);
  }
  add("]}");
  send();
}

static char *word(char **rest) {
  char *s = *rest;
  while (*s == ' ') s++;
  if (!*s) return nullptr;
  char *w = s;
  while (*s && *s != ' ') s++;
  if (*s) *s++ = 0;
  *rest = s;
  return w;
}

static bool number(const char *text, uint32_t &value, int base = 10) {
  if (!text || !*text) return false;
  if (base == 16 && text[0] == '$') text++;
  else if (base == 16 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text += 2;
  char *end;
  const unsigned long v = strtoul(text, &end, base);
  if (*end || end == text) return false;
  value = (uint32_t)v;
  return true;
}

static void execute(char *line) {
  char *rest = line;
  const char *verb = word(&rest);
  if (!verb) return;
  replyLen = 0;

  if (!strcasecmp(verb, "info")) {
    info();
  } else if (!strcasecmp(verb, "anomalies")) {
    listAnomalies();
  } else if (!strcasecmp(verb, "lates")) {
    add("{\"ok\":true,\"count\":%lu,\"lates\":[", (unsigned long)coreLateCount);
    const uint32_t total = coreLateCount, n = total < CORE_LATES ? total : CORE_LATES;
    for (uint32_t i = 0; i < n; i++) {
      const volatile CoreLate &l = coreLate[(total - n + i) % CORE_LATES];
      add("%s{\"us\":%lu,\"pc\":%lu,\"lr\":%lu,\"exc\":%lu,\"cyccnt\":%lu,\"progClocks\":%lu}", i ? "," : "",
          (unsigned long)(l.clocks / (BUS_CPU_HZ / 1000000u)), (unsigned long)l.pc, (unsigned long)l.lr,
          (unsigned long)(l.xpsr & 0x1FF), (unsigned long)l.cyccnt, (unsigned long)l.progClocks);
    }
    add("]}");
    send();
  } else if (!strcasecmp(verb, "clear")) {
    coreClearStats();
    guardClear();
    crashClear();
    add("{\"ok\":true}");
    send();
  } else if (!strcasecmp(verb, "start") || !strcasecmp(verb, "stop")) {
    const char *what = !strcasecmp(verb, "stop") ? "idle" : word(&rest);
    Workload w = WORK_KLAUS;
    if (what && !strcasecmp(what, "bios")) w = WORK_BIOS;
    else if (what && !strcasecmp(what, "idle")) w = WORK_IDLE;
    else if (what && strcasecmp(what, "klaus")) return fail("bad", "start klaus, bios or idle");
    coreStart(w);
    add("{\"ok\":true,\"workload\":\"%s\"}", workloadName(w));
    send();
  } else if (!strcasecmp(verb, "freq")) {
    uint32_t hz;
    if (!number(word(&rest), hz) || hz < 1 || hz > 1000000) return fail("bad", "freq 1 to 1000000");
    coreSetFrequency(hz);
    add("{\"ok\":true,\"hz\":%lu}", (unsigned long)hz);
    send();
  } else if (!strcasecmp(verb, "regs")) {
    const w65c02_t &c = machine.cpu;
    add("{\"ok\":true,\"pc\":%u,\"a\":%u,\"x\":%u,\"y\":%u,\"s\":%u,\"p\":%u,", c.pc, c.a, c.x, c.y, c.s, c.p);
    addU64("cycles", read64(runner.cyclesRun));
    add("}");
    send();
  } else if (!strcasecmp(verb, "peek")) {
    uint32_t address, count = 1;
    if (!number(word(&rest), address, 16) || address > 0xFFFF) return fail("bad", "peek ADDR [COUNT]: ADDR in hex");
    const char *n = word(&rest);
    if (n && (!number(n, count) || count < 1 || count > 256)) return fail("bad", "COUNT 1 to 256");
    add("{\"ok\":true,\"address\":%lu,\"bytes\":\"", (unsigned long)address);
    for (uint32_t i = 0; i < count; i++) {
      const uint16_t a = (uint16_t)(address + i);
      uint8_t b = 0xFF;
      if (a < MACHINE_RAM_SIZE) b = machine.ram[a];
      else if (a >= MACHINE_ROM_SEEN) b = machine.rom[a - MACHINE_ROM_BASE];
      add("%02X", b);
    }
    add("\"}");
    send();
  } else if (!strcasecmp(verb, "bootloader")) {
    add("{\"ok\":true,\"bootloader\":true}");
    sendAndWait();
    guardBootloader();
  } else if (!strcasecmp(verb, "reboot")) {
    add("{\"ok\":true,\"reboot\":true}");
    sendAndWait();
    guardReboot();
  } else if (!strcasecmp(verb, "hang")) {
    const char *how = word(&rest);
    if (!how) return fail("bad", "hang loop, isr, fault or bus");
    if (!strcasecmp(how, "isr") && runner.stopped()) return fail("stopped", "hang isr needs the batches running: start first");
    if (strcasecmp(how, "loop") && strcasecmp(how, "isr") && strcasecmp(how, "fault") && strcasecmp(how, "bus")) {
      return fail("bad", "hang loop, isr, fault or bus");
    }
    add("{\"ok\":true,\"hang\":\"%s\"}", how);
    sendAndWait();
    if (!strcasecmp(how, "loop")) {
      for (;;) __asm__ volatile("");                  // loop() never returns; USB stays alive
    } else if (!strcasecmp(how, "isr")) {
      coreHangInBatch = true;                         // the next batch never ends; USB starves
      for (;;) __asm__ volatile("");
    } else if (!strcasecmp(how, "fault")) {
      *(volatile uint32_t *)0 = 1;                    // the MPU's null trap: the core's fault handler
      for (;;) __asm__ volatile("");
    } else {
      CCM_CCGR5 &= ~CCM_CCGR5_FLEXIO1(CCM_CCGR_ON);    // FlexIO 1's clock off...
      __asm__ volatile("dsb" ::: "memory");
      (void)*(volatile uint32_t *)&FLEXIO1_VERID;     // ...and a read of it: no answer, ever
      for (;;) __asm__ volatile("");
    }
#ifdef DBC_CORE_CARDS
  } else if (!strcasecmp(verb, "console")) {
    // The newest 512 bytes at most: escaped, each takes up to 6 characters, and
    // 3 KB of them fits the reply with room for its newline.
    static char text[512];
    const uint32_t n = coreConsole(text, sizeof(text));
    add("{\"ok\":true,\"total\":%lu,\"text\":\"", (unsigned long)coreConsoleTotal());
    for (uint32_t i = 0; i < n; i++) {
      const uint8_t c = (uint8_t)text[i];
      if (c == '"' || c == '\\') add("\\%c", c);
      else if (c == '\r') add("\\r");
      else if (c == '\n') add("\\n");
      else if (c == '\t') add("\\t");
      else if (c >= 0x20 && c < 0x7F) add("%c", c);
      else add("\\u%04x", c);
    }
    add("\"}");
    send();
  } else if (!strcasecmp(verb, "type")) {
    // Everything after "type " as it is, spaces included, then a CR.
    if (!coreType(rest)) return fail("full", "the Serial Card's input hasn't room for the line");
    add("{\"ok\":true}");
    send();
#endif
#if defined(DBC_CORE_SD) && !defined(DBC_CORE_CARDS)
  } else if (!strcasecmp(verb, "sd")) {
    const char *how = word(&rest);
    if (how && !strcasecmp(how, "off")) coreSdPolling(false);
    else if (how && !strcasecmp(how, "on")) coreSdPolling(true);
    else if (how) return fail("bad", "sd on or off");
    add("{\"ok\":true,\"sdPolling\":%s}", coreSdPolling() ? "true" : "false");
    send();
#endif
  } else if (!strcasecmp(verb, "help")) {
    add("{\"ok\":true,\"commands\":\"info anomalies lates clear start stop freq regs peek bootloader reboot hang help"
#if defined(DBC_CORE_CARDS)
        " console type"
#elif defined(DBC_CORE_SD)
        " sd"
#endif
        "\"}");
    send();
  } else {
    fail("unknown", "not a command: help lists them");
  }
}

static char line[256];
static uint32_t lineLen = 0;
static bool lineTooLong = false;

void agentPoll() {
  drain();
  uint8_t bytes[64];
  const int32_t n = agentRead(bytes, sizeof(bytes));
  for (int i = 0; i < n; i++) {
    const char c = (char)bytes[i];
    if (c == '\n' || c == '\r') {
      if (lineTooLong) fail("long", "a line of 255 characters at most");
      else if (lineLen) {
        line[lineLen] = 0;
        execute(line);
      }
      lineLen = 0;
      lineTooLong = false;
    } else if (lineLen < sizeof(line) - 1) {
      line[lineLen++] = c;
    } else {
      lineTooLong = true;
    }
  }
}
