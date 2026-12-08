#include "Menu.h"

#include <stdio.h>
#include <string.h>

#include "../hal/hal.h"
#include "../hal/teensy/psram_plan.h"   // psramWhere(): no hardware in it

#define FILES_PER_PAGE 8

static const char *const BANNER[] = {
  "888888 888888     88888",
  "8    8 8    8     8     eeeee eeeee eeeee eeeee  eeeee e     e     eeeee eeeee",
  "8e   8 8eeee8ee   8e    8  88 8   8   8   8   8  8  88 8     8     8     8   8",
  "88   8 88     8   88    8   8 8e  8   8e  8eee8e 8   8 8e    8e    8eee  8eee8e",
  "88   8 88     8   88    8   8 88  8   88  88   8 8   8 88    88    88    88   8",
  "88eee8 88eeeee8   88eee 8eee8 88  8   88  88   8 8eee8 88eee 88eee 88eee 88   8",
};

// Seconds since 1970 as a date and time: the clock's own, local time as the
// Teensy Loader app sets it (hal.h), so no zone is named.
static void dateTime(uint32_t t, char *out, unsigned size) {
  int64_t days = t / 86400, rest = t % 86400;
  days += 719468;
  const int64_t era = days / 146097, doe = days - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  const int64_t d = doy - (153 * mp + 2) / 5 + 1, m = mp + (mp < 10 ? 3 : -9), y = yoe + era * 400 + (m <= 2);
  snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d", (int)y, (int)m, (int)d, (int)(rest / 3600),
           (int)(rest / 60 % 60), (int)(rest % 60));
}

void Menu::begin() { info(); }

bool Menu::ready() const { return waiting == W_NONE && cmd.settled(); }

void Menu::problem(CmdStatus status) {
  if (status == CMD_CART) out.printf("%s %s.\r\n", cmdSentence(status), cartStatusMessage(cmd.cartStatus()));
  else if (status == CMD_UPLOAD) out.printf("%s: %s.\r\n", cmdSentence(status), cmd.uploadProblem());
  else out.line(cmdSentence(status));
}

void Menu::feed(uint8_t byte) {
  switch (mode) {
    case KEYS: key((char)byte); break;
    case UPLOAD_FOLDER: {
      const char c = (char)(byte | 0x20);
      if (byte == 0x1B) { mode = KEYS; out.line("Cancelled."); break; }
      if (c != 'r' && c != 'c' && c != 'a') break;
      uploadFolder = c == 'r' ? FOLDER_ROMS : c == 'c' ? FOLDER_CARTS : FOLDER_PROGRAMS;
      nameLength = 0;
      mode = UPLOAD_NAME;
      out.printf("File name in %s: ", FOLDER_PATH[uploadFolder]);
      break;
    }
    case UPLOAD_NAME: uploadName(byte); break;
    case UPLOAD_XMODEM: uploadXmodem(byte); break;
  }
}

void Menu::service() {
  if (mode == UPLOAD_XMODEM) {
    const XmodemReceiver::Event e = xmodem.poll(hal_millis());
    if (e == XmodemReceiver::XM_FAILED) {
      cmd.uploadCancel();
      mode = KEYS;
      out.printf("\r\nThe upload went wrong: %s.\r\n", xmodem.problem());
    }
  }
  if (waiting != W_NONE && cmd.settled()) finished();
}

// A command that ended later, now that it has.
void Menu::finished() {
  const Waiting was = waiting;
  waiting = W_NONE;
  if (was == W_RUN) {
    out.line(cmd.running() ? "Running..." : "Stopped");
  } else if (was == W_SELFTEST) {
    selftest();
  } else {
    uint32_t ran = cmd.machine.traceNext - traceBefore;
    if (ran > MACHINE_TRACE) ran = MACHINE_TRACE;
    log(ran);
    registers();
  }
}

void Menu::button(char c) {
  if (mode == KEYS && ready()) key(c);
}

void Menu::key(char c) {
  if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
  CmdStatus status;
  switch (c) {
    case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
      const uint8_t digit = (uint8_t)(c - '0');
      if (context == CTX_IO) {
        static const Switch which[8] = { SW_RAMCARD, SW_RAMCARD, SW_RTC, SW_STORAGE, SW_SERIAL, SW_GPIO, SW_RAM, SW_ROM };
        cmd.toggleSwitch(which[digit]);
        configureIO();
      } else if (context != CTX_MEM) {
        loadFile(digit);
      }
      break;
    }
    case 'a': listFiles(FOLDER_PROGRAMS); break;
    case 'c': listFiles(FOLDER_CARTS); break;
    case 'm': listFiles(FOLDER_ROMS); break;
    case 'd': context = CTX_MEM; dump(); break;
    case 'f': info(); break;
    case 'g': log(16); registers(); break;
    case 'i': context = CTX_IO; configureIO(); break;
    case 'k':
    case 's':
      traceBefore = cmd.machine.traceNext;
      status = c == 'k' ? cmd.stepCycle() : cmd.stepInstruction();
      if (status == CMD_RUNNING) out.line("Clock must be stopped before stepping!");
      else if (status != CMD_OK) problem(status);
      else waiting = c == 'k' ? W_TICK : W_STEP;
      break;
    case 'x':
      status = cmd.selftest();
      if (status == CMD_OK) {
        out.print("Self test: measuring for a second... ");
        waiting = W_SELFTEST;
      } else {
        problem(status);
      }
      break;
    case 'n':
      status = cmd.setNetwork(!cmd.network());
      if (status == CMD_OK) networkLine();
      else problem(status);
      break;
    case 'l':
      mode = UPLOAD_FOLDER;
      out.line();
      out.line("Upload to (R)OMs, (C)arts or Progr(A)ms? (Escape cancels)");
      break;
    case 'p': {
      char path[64];
      out.print("Creating snapshot... ");
      status = cmd.snapshot(path, sizeof(path));
      if (status == CMD_OK) out.printf("Success! (%s)\r\n", path);
      else problem(status);
      break;
    }
    case 'r':
      status = cmd.toggleRun();
      if (status == CMD_OK) waiting = W_RUN;
      else problem(status);
      break;
    case 't':
      out.print("Resetting... ");
      cmd.reset();
      out.line("Done");
      break;
    case 'u': {
      char line[96];
      status = cmd.unloadCart();
      if (status == CMD_OK) out.printf("Cart: %s\r\n", cmd.cartLine(line, sizeof(line)));
      else problem(status);
      break;
    }
    case 'v': {
      char line[96];
      status = cmd.saveCart();
      if (status == CMD_OK) out.printf("Saved cart data: %s\r\n", cmd.cartLine(line, sizeof(line)));
      else problem(status);
      break;
    }
    case '+':
    case '-': {
      char label[16];
      status = c == '+' ? cmd.faster() : cmd.slower();
      if (status == CMD_OK) out.printf("Frequency: %s\r\n", frequencyLabel(cmd.frequency(), label, sizeof(label)));
      else problem(status);
      break;
    }
    case '[':
    case ']':
      if (context == CTX_MEM) {
        memoryPage = (uint8_t)(memoryPage + (c == ']' ? 1 : -1));
        dump();
      } else if (context != CTX_IO) {
        const uint16_t pages = (uint16_t)((cmd.fileCount() + FILES_PER_PAGE - 1) / FILES_PER_PAGE);
        if (c == ']' && filePage + 1 < pages) filePage++;
        if (c == '[' && filePage > 0) filePage--;
        showFiles();
      }
      break;
    default:
      break;
  }
}

void Menu::info() {
  char text[96];
  out.line();
  for (const char *line : BANNER) out.line(line);
  out.line();
  out.printf("DB Controller | Version: %s\r\n", DBC_VERSION);
  out.line("---------------------------------");
  out.line("| \xC2\xA9 2026 A.C. Wright Design     |");
  out.line("---------------------------------");
  out.line();
  out.printf("ROM: %s\r\n", cmd.romName());
  out.printf("Cart: %s\r\n", cmd.cartLine(text, sizeof(text)));
  out.printf("Program: %s\r\n", cmd.programName());
  const uint32_t psram = hal_psram_size();
  uint8_t pads[2];
  hal_psram_pads(pads);
  if (psram) out.printf("PSRAM: %u MB%s\r\n", (unsigned)(psram >> 20), psramWhere(pads));
  else out.line("PSRAM: None. The RAM Card has 32 KB");
  out.printf("Frequency: %s\r\n", frequencyLabel(cmd.frequency(), text, sizeof(text)));
  out.printf("State: %s\r\n", cmd.running() ? "Running" : "Stopped");
  dateTime(hal_clock_get(), text, sizeof(text));
  out.printf("Date / Time: %s\r\n", text);
  networkLine();
  out.line();
  keys();
}

void Menu::keys() {
  out.line("--------------------------------------------------------------");
  out.line("| (R)un / Stop       | (S)tep / Tic(K)     | Rese(T)         |");
  out.line("--------------------------------------------------------------");
  out.line("| (+/-) Clk Freq     | (D)ump / Sna(P)shot | In(F)o / Lo(G)  |");
  out.line("--------------------------------------------------------------");
  out.line("| List RO(M)s / (C)arts / Progr(A)ms       | Configure (I)O  |");
  out.line("--------------------------------------------------------------");
  out.line("| Unload Cart (U)    | Sa(V)e Cart Data    | Up(L)oad File   |");
  out.line("--------------------------------------------------------------");
  out.line("| (N)etwork On / Off                       | Self Te(X)t     |");
  out.line("--------------------------------------------------------------");
  out.line();
}

// selftest's result, a line a measure, and what's wrong, if anything.
void Menu::selftest() {
  const SelfTestResult &r = cmd.selftestResult();
  out.line("Done");
  out.line();
  if (r.running) {
    out.printf("Cycles: %llu in %u ms at %u Hz; %llu external, %llu moved, %llu yields\r\n", (unsigned long long)r.cycles,
               (unsigned)r.millis, (unsigned)r.frequency, (unsigned long long)r.externals, (unsigned long long)r.moves,
               (unsigned long long)r.yields);
  } else {
    out.line("Cycles: none, the machine was stopped (run it for a full test)");
  }
  out.printf("CPU in batches: %.1f%%; worst batch late %u clocks; lowest lead %d clocks\r\n", (double)r.cpuShare * 100,
             (unsigned)r.worstWakeLate, (int)r.lowestLead);
  out.printf("Ending a cycle: worst %u clocks of %u; late idles %llu, late bytes %llu\r\n", (unsigned)r.worstEnd,
             (unsigned)BUS_END_MAX, (unsigned long long)r.lateIdles, (unsigned long long)r.lateLatches);
  if (r.phi2Measured) out.printf("PHI2: falls %d clocks from its schedule\r\n", (int)r.phi2Phase);
  else out.line("PHI2: not measured (stopped, or under 1 kHz)");
  out.printf("Clocks: CPU %u MHz, bus %u MHz; PSRAM %u MB\r\n", (unsigned)(r.cpuHz / 1000000), (unsigned)(r.busHz / 1000000),
             (unsigned)(r.psram >> 20));
  if (r.sdReadMicros >= 0) out.printf("SD card: 4 KB of Storage.bin in %d us\r\n", (int)r.sdReadMicros);
  else if (r.sd && r.sdReadMicros == -2) out.printf("SD card: Storage.bin is %u bytes\r\n", (unsigned)r.storageBytes);
  else out.printf("SD card: %s\r\n", r.sd ? "Storage.bin couldn't be opened" : "none");
  out.printf("loop(): longest pass %u us\r\n", (unsigned)r.longestPass);
  const char *problems[SELFTEST_PROBLEMS];
  const int n = cmd.selftestProblems(problems);
  if (n == 0) out.line("Problems: none");
  for (int i = 0; i < n; i++) out.printf("Problem: %s.\r\n", problems[i]);
  out.line();
}

// "Network: http://192.168.1.5/", or why not.
void Menu::networkLine() {
  const NetState *n = cmd.net;
  char text[16];
  if (n == nullptr) out.line("Network: None in this build");
  else if (!cmd.network()) out.line("Network: Off");
  else if (n->address == 0) out.line("Network: On, waiting for an address");
  else if (!n->listening) out.line("Network: On, starting");
  else if (n->port == 80) out.printf("Network: http://%s/\r\n", addressText(n->address, text, sizeof(text)));
  else out.printf("Network: http://%s:%u/\r\n", addressText(n->address, text, sizeof(text)), (unsigned)n->port);
}

void Menu::configureIO() {
  static const char *const card[6] = { "RAM Card", "RAM Card", "RTC Card", "Storage Card", "Serial Card", "GPIO Card" };
  static const Switch which[6] = { SW_RAMCARD, SW_RAMCARD, SW_RTC, SW_STORAGE, SW_SERIAL, SW_GPIO };
  char left[40], right[40];
  out.line();
  for (int row = 0; row < 4; row++) {
    snprintf(left, sizeof(left), "(%d) IO %d $%04X - %s", row, row + 1, 0x8000 + 0x400 * row,
             cmd.internal(which[row]) ? card[row] : "Bus");
    if (row < 2) {
      const int r = row + 4;
      snprintf(right, sizeof(right), "(%d) IO %d $%04X - %s", r, r + 1, 0x8000 + 0x400 * r,
               cmd.internal(which[r]) ? card[r] : "Bus");
    } else {
      snprintf(right, sizeof(right), "    IO %d $%04X - Bus (always)", row + 5, 0x8000 + 0x400 * (row + 4));
    }
    out.printf("%-34s %s\r\n", left, right);
  }
  snprintf(left, sizeof(left), "(6) RAM  $0000 - %s", cmd.internal(SW_RAM) ? "Internal" : "Bus");
  snprintf(right, sizeof(right), "(7) ROM  $A000 - %s", cmd.internal(SW_ROM) ? "Internal" : "Bus");
  out.printf("%-34s %s\r\n", left, right);
  out.line();
}

void Menu::listFiles(Folder folder) {
  context = folder == FOLDER_ROMS ? CTX_ROM : folder == FOLDER_CARTS ? CTX_CART : CTX_PROG;
  filePage = 0;
  const CmdStatus status = cmd.list(folder);
  if (status != CMD_OK) {
    problem(status);
    return;
  }
  showFiles();
}

void Menu::showFiles() {
  static const char *const title[FOLDERS] = { "ROMs:", "Carts:", "Programs:" };
  out.line();
  out.line(title[cmd.listed()]);
  out.line();
  for (int i = 0; i < FILES_PER_PAGE; i++) {
    const uint16_t n = (uint16_t)(filePage * FILES_PER_PAGE + i);
    out.printf("(%d) - %s\r\n", i, n < cmd.fileCount() ? cmd.fileName(n) : "?");
  }
  out.line();
  out.printf("Page: %u | ([) Prev Page | Next Page (]) |\r\n", filePage);
  out.line();
}

void Menu::loadFile(uint8_t digit) {
  const uint16_t n = (uint16_t)(filePage * FILES_PER_PAGE + digit);
  if (n >= cmd.fileCount()) return;
  const char *name = cmd.fileName(n);
  char line[96];
  CmdStatus status;
  switch (context) {
    case CTX_ROM:
      status = cmd.loadROM(name);
      if (status == CMD_OK) out.printf("Loaded ROM: %s\r\n", name);
      break;
    case CTX_CART:
      status = cmd.loadCart(name);
      if (status == CMD_OK) out.printf("Loaded Cart: %s\r\n", cmd.cartLine(line, sizeof(line)));
      break;
    default:
      status = cmd.loadProgram(name);
      if (status == CMD_OK) out.printf("Loaded Program: %s\r\n", name);
      break;
  }
  if (status != CMD_OK) problem(status);
}

void Menu::dump() {
  out.line();
  out.printf("Memory, page $%02X (\"--\" is on the bus or an I/O window, not read):\r\n", memoryPage);
  out.line();
  for (int row = 0; row < 16; row++) {
    const uint16_t base = (uint16_t)(memoryPage * 256 + row * 16);
    char hex[64], ascii[17];
    int n = 0;
    for (int i = 0; i < 16; i++) {
      const uint16_t a = (uint16_t)(base + i);
      if (cmd.readable(a)) {
        const uint8_t v = cmd.peek(a);
        n += snprintf(hex + n, sizeof(hex) - n, "%02X ", v);
        ascii[i] = (v >= 0x20 && v <= 0x7E) ? (char)v : '.';
      } else {
        n += snprintf(hex + n, sizeof(hex) - n, "-- ");
        ascii[i] = ' ';
      }
    }
    ascii[16] = 0;
    out.printf("$%04X : %s| %s |\r\n", base, hex, ascii);
  }
  out.line();
  out.printf("Page: %u | ([) Prev Page | Next Page (]) |\r\n", memoryPage);
  out.line();
}

void Menu::logLine(const TraceEntry &e) {
  char bits[17], data[9];
  for (int b = 0; b < 16; b++) bits[b] = (e.address >> (15 - b)) & 1 ? '1' : '0';
  for (int b = 0; b < 8; b++) data[b] = (e.data >> (7 - b)) & 1 ? '1' : '0';
  bits[16] = data[8] = 0;
  out.printf("| %s | %s | 0x%04X | 0x%02X | %c |%s\r\n", bits, data, e.address, e.data,
             (e.ctrl & W65C02_RWB) ? 'R' : 'W', (e.ctrl & W65C02_SYNC) ? " SYNC" : "");
}

void Menu::log(uint32_t count) {
  const Machine &m = cmd.machine;
  if (count > MACHINE_TRACE) count = MACHINE_TRACE;
  if (count > m.traceNext) count = m.traceNext;
  for (uint32_t i = count; i > 0; i--) logLine(m.trace[(m.traceNext - i) & (MACHINE_TRACE - 1)]);
}

void Menu::registers() {
  const w65c02_t &c = cmd.machine.cpu;
  static const char flags[] = "NV-BDIZC";
  char p[9];
  for (int b = 0; b < 8; b++) p[b] = (c.p >> (7 - b)) & 1 ? flags[b] : (char)(flags[b] | 0x20);
  p[8] = 0;
  out.printf("PC: $%04X  A: $%02X  X: $%02X  Y: $%02X  S: $%02X  P: %s  Cycles: %llu\r\n", c.pc, c.a, c.x, c.y, c.s,
             p, (unsigned long long)cmd.machine.cycles);
}

void Menu::uploadName(uint8_t byte) {
  if (byte == 0x1B) {
    mode = KEYS;
    out.line();
    out.line("Cancelled.");
  } else if (byte == 0x08 || byte == 0x7F) {
    if (nameLength) {
      nameLength--;
      out.print("\b \b");
    }
  } else if (byte == '\r' || byte == '\n') {
    out.line();
    if (nameLength == 0) {
      mode = KEYS;
      out.line("Cancelled.");
      return;
    }
    name[nameLength] = 0;
    char path[96];
    snprintf(path, sizeof(path), "%s/%s", FOLDER_PATH[uploadFolder], name);
    const CmdStatus status = cmd.uploadBegin(path, 0, false, 0, false);
    if (status != CMD_OK) {
      mode = KEYS;
      problem(status);
      return;
    }
    out.printf("Send %s by XMODEM now. Escape or a minute's wait cancels.\r\n", path);
    mode = UPLOAD_XMODEM;
    xmodem.begin(out, hal_millis());
  } else if (byte >= 0x20 && byte < 0x7F && byte != '/' && nameLength < FILE_NAME_MAX - 1) {
    name[nameLength++] = (char)byte;
    char c = (char)byte;
    out.write(&c, 1);
  }
}

void Menu::uploadXmodem(uint8_t byte) {
  if (byte == 0x1B && xmodem.idle()) {   // Escape, before anything came
    xmodem.cancel();
    cmd.uploadCancel();
    mode = KEYS;
    out.line();
    out.line("Cancelled.");
    return;
  }
  const XmodemReceiver::Event e = xmodem.feed(byte, hal_millis());
  if (e == XmodemReceiver::XM_WAITING) return;
  if (e == XmodemReceiver::XM_BLOCK) {
    const CmdStatus status = cmd.uploadData(cmd.uploaded(), xmodem.block(), xmodem.blockLength());
    if (status == CMD_OK) return;
    xmodem.cancel();
    cmd.uploadCancel();
    mode = KEYS;
    out.line();
    problem(status);
    return;
  }
  mode = KEYS;
  out.line();
  if (e == XmodemReceiver::XM_DONE) {
    const uint32_t size = cmd.uploaded();
    const CmdStatus status = cmd.uploadEnd();
    if (status == CMD_OK) out.printf("Uploaded %s/%s, %u bytes.\r\n", FOLDER_PATH[uploadFolder], name, (unsigned)size);
    else problem(status);
  } else {
    cmd.uploadCancel();
    out.printf("The upload went wrong: %s.\r\n", xmodem.problem()[0] ? xmodem.problem() : "cancelled");
  }
}
