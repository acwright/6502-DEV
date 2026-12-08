// The command layer, the settings, the XMODEM receiver, the menu and the agent
// port, on the Mac: the firmware's loop() with its ports hooked to strings, the
// machine on the pins and the model of the board, and an SD card in a folder.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <string>

#include "../../devsim/board/DevBoard.h"
#include "../../lib/control/Firmware.h"
#include "../../lib/hal/mac/hal_mac.h"

static long failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static std::string sd;
static std::string portIn[HAL_PORTS], portOut[HAL_PORTS];
static int32_t hookRead(int p, uint8_t *b, uint32_t n) {
  uint32_t k = 0;
  while (k < n && !portIn[p].empty()) { b[k++] = (uint8_t)portIn[p][0]; portIn[p].erase(0, 1); }
  return (int32_t)k;
}
static int32_t hookWrite(int p, uint8_t *b, uint32_t n) { portOut[p].append((const char *)b, n); return (int32_t)n; }

static void writeFile(const char *path, const void *data, size_t n) {
  std::string full = sd + path;
  FILE *f = fopen(full.c_str(), "wb");
  fwrite(data, 1, n, f);
  fclose(f);
}
static std::string readFile(const char *path) {
  std::string full = sd + path, out;
  FILE *f = fopen(full.c_str(), "rb");
  if (!f) return "<none>";
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
  fclose(f);
  return out;
}

// A fresh SD card: a ROM that loops at $A000 and a cart.
static void freshCard(bool settings = false) {
  char tmpl[] = "/tmp/dbc-control-XXXXXX";
  sd = mkdtemp(tmpl);
  system(("mkdir -p '" + sd + "/ROMs' '" + sd + "/Carts' '" + sd + "/Programs'").c_str());
  static uint8_t rom[0x8000];
  memset(rom, 0xEA, sizeof(rom));
  rom[0x2000] = 0x4C; rom[0x2001] = 0x00; rom[0x2002] = 0xA0;   // $A000: JMP $A000
  rom[0x7FFC] = 0x00; rom[0x7FFD] = 0xA0;
  writeFile("/ROMs/BIOS.bin", rom, sizeof(rom));
  rom[0x2000] = 0xEA;                                           // another, that runs into NOPs
  writeFile("/ROMs/other.bin", rom, sizeof(rom));
  writeFile("/ROMs/aardvark.bin", rom, 16);
  static uint8_t cart[0x8000];
  memset(cart, 0xEA, sizeof(cart));
  writeFile("/Carts/Game.crt", cart, sizeof(cart));
  writeFile("/Carts/Short.crt", cart, 100);
  if (settings) {
    const char *text = "Clock = 1000\nRun at power-on = no\nGPIO Card = bus\nnonsense\nROM image = other.bin\n";
    writeFile("/Settings.ini", text, strlen(text));
  }
  hal_mac_set_sd(sd.c_str());
}

struct Rig {
  DevBoard board;
  Machine *m;
  BusRunner *runner;
  Firmware *fw;
  uint32_t wake;

  Rig() {
    busUseHardware(&board);
    hal_mac_hook_ports(hookRead, hookWrite);
    for (auto &s : portIn) s.clear();
    for (auto &s : portOut) s.clear();
    m = new Machine();
    m->begin();
    runner = new BusRunner(*m);
    runner->begin();
    fw = new Firmware(*m, *runner);
    fw->begin(1767225600);
    board.powerOn();
    wake = busNow();
  }
  ~Rig() { delete fw; delete runner; delete m; }

  // loop() passes, with batches between, until the menu and agent are idle.
  void pump(int passes = 200) {
    for (int i = 0; i < passes; i++) {
      for (int k = 0; k < 4; k++) { board.wakeAt(wake); wake = runner->batch(); }
      fw->pass();
      if (portIn[HAL_PORT_MENU].empty() && portIn[HAL_PORT_AGENT].empty() && fw->commands.settled() && i > 4) break;
    }
  }
  std::string menu(const std::string &keys) {
    portOut[HAL_PORT_MENU].clear();
    portIn[HAL_PORT_MENU] = keys;
    pump();
    return portOut[HAL_PORT_MENU];
  }
  std::string agent(const std::string &line) {
    portOut[HAL_PORT_AGENT].clear();
    portIn[HAL_PORT_AGENT] = line + "\n";
    pump();
    return portOut[HAL_PORT_AGENT];
  }
};

static bool has(const std::string &text, const char *what) { return text.find(what) != std::string::npos; }

//
// Settings
//

static void testSettings() {
  Settings s;
  s.parse("# a comment\nClock = 500\nRun at power-on = no\nRAM Card = bus\nROM image = x.bin\nClock = 7\nRTC Card = sideways\n");
  CHECK(s.frequency == 500 && !s.runAtPowerOn && !s.internal[SW_RAMCARD] && s.internal[SW_RTC] && !strcmp(s.romImage, "x.bin"),
        "settings parsed wrong");
  char text[1024];
  s.format(text, sizeof(text));
  Settings t;
  t.parse(text);
  CHECK(t.frequency == 500 && !t.runAtPowerOn && !t.internal[SW_RAMCARD] && !strcmp(t.romImage, "x.bin"), "settings don't survive a round trip");

  freshCard(true);
  {
    Rig rig;
    CHECK(!rig.fw->commands.running(), "Run at power-on = no, but it runs");
    CHECK(rig.fw->commands.frequency() == 1000 && rig.runner->period() == 600000, "the clock wasn't set from the settings");
    CHECK(!rig.fw->commands.internal(SW_GPIO) && rig.m->routeOf(0x9400) == ROUTE_BUS, "GPIO Card = bus wasn't applied");
    CHECK(!strcmp(rig.fw->commands.romName(), "other.bin") && rig.m->rom[0x2000] == 0xEA, "the ROM image setting wasn't loaded");
    rig.fw->commands.setSwitch(SW_RAMCARD, false);
    CHECK(has(readFile("/Settings.ini"), "RAM Card = bus") && !has(readFile("/Settings.ini"), "nonsense"),
          "a change wasn't written to the settings file");
  }
  freshCard();
  {
    Rig rig;
    CHECK(rig.fw->commands.running(), "with no settings file it should run at power-on");
    CHECK(has(readFile("/Settings.ini"), "ROM image = BIOS.bin"), "with no settings file, the defaults weren't written");
  }
}

//
// The command layer
//

static void testCommands() {
  freshCard();
  Rig rig;
  Commands &c = rig.fw->commands;

  CHECK(c.list(FOLDER_ROMS) == CMD_OK && c.fileCount() == 3 && !strcmp(c.fileName(0), "aardvark.bin") &&
        !strcmp(c.fileName(1), "BIOS.bin") && !strcmp(c.fileName(2), "other.bin"), "ROMs not listed in order of name");
  CHECK(c.loadROM("nothing.bin") == CMD_NOT_FOUND && c.loadROM("../ROMs/BIOS.bin") == CMD_NOT_FOUND, "a bad ROM name loaded");
  CHECK(c.loadCart("Short.crt") == CMD_CART && c.cartStatus() == CART_ERR_SIZE, "a short cart wasn't refused as the wrong size");
  CHECK(c.loadCart("Game.crt") == CMD_OK && rig.m->cartLoaded(), "a cart didn't load");
  char line[96];
  CHECK(!strcmp(c.cartLine(line, sizeof(line)), "Game.crt (32K)"), "the cart's line is %s", line);
  CHECK(c.saveCart() == CMD_NOTHING_TO_SAVE, "a clean cart had something to save");
  CHECK(c.unloadCart() == CMD_OK && !rig.m->cartLoaded() && c.unloadCart() == CMD_NO_CART, "unload");
  writeFile("/Programs/p.bin", "\xA9\x42", 2);
  CHECK(c.loadProgram("p.bin") == CMD_OK && rig.m->ram[0x0800] == 0xA9 && !strcmp(c.programName(), "p.bin"), "a program didn't load at $0800");

  // The switches reach the router; IO 1 and IO 2 go together.
  c.setSwitch(SW_RAMCARD, false);
  CHECK(rig.m->routeOf(0x8000) == ROUTE_BUS && rig.m->routeOf(0x8400) == ROUTE_BUS, "the RAM Card's switch");
  c.toggleSwitch(SW_RAMCARD);
  CHECK(rig.m->routeOf(0x8000) != ROUTE_BUS, "the RAM Card's switch back");
  c.setSwitch(SW_RAM, false);
  CHECK(!c.readable(0x0000) && c.readable(0xA000), "RAM on the bus is read");
  c.setSwitch(SW_RAM, true);
  rig.m->ram[0x1234] = 0x5A;
  CHECK(c.readable(0x1234) && c.peek(0x1234) == 0x5A && !c.readable(0x9000), "peek");

  // The clock: the list, round at both ends, and a change while running.
  CHECK(c.setFrequency(3) == CMD_BAD, "3 Hz isn't one of the speeds");
  CHECK(c.faster() == CMD_OK && c.frequency() == 1, "faster from 1 MHz goes round to 1 Hz");
  rig.pump();
  CHECK(c.slower() == CMD_OK && c.frequency() == 1000000, "slower from 1 Hz goes round to 1 MHz");
  rig.pump();
  CHECK(c.setFrequency(500000) == CMD_OK, "500 kHz");
  rig.pump();
  CHECK(c.settled() && c.running() && rig.runner->period() == 1200, "the clock changed while running: period %u", rig.runner->period());

  // Steps only while stopped.
  CHECK(c.stepInstruction() == CMD_RUNNING && c.stepCycle() == CMD_RUNNING, "a step while running");
  c.stop();
  rig.pump();
  CHECK(c.settled() && rig.runner->stopped(), "stop");
  uint64_t before = rig.m->cycles;
  CHECK(c.stepCycle() == CMD_OK, "a cycle step");
  rig.pump();
  CHECK(rig.m->cycles == before + 1, "a cycle step ran %llu cycles", (unsigned long long)(rig.m->cycles - before));
  CHECK(c.stepInstruction() == CMD_OK, "an instruction step");
  rig.pump();
  CHECK(rig.m->pins.ctrl & W65C02_SYNC, "an instruction step stops before an opcode fetch");

  // Reset while stopped holds RESB two cycles; the program starts again.
  c.reset();
  for (int i = 0; i < 12; i++) { c.stepCycle(); rig.pump(); }
  CHECK(rig.m->cpu.pc >= 0xA000 && rig.m->cpu.pc <= 0xA003, "after a reset the program isn't at $A000: $%04X", rig.m->cpu.pc);

  // A snapshot.
  char path[64];
  CHECK(c.snapshot(path, sizeof(path)) == CMD_OK && readFile(path).size() == 0x8000, "a snapshot");
  char again[64];
  CHECK(c.snapshot(again, sizeof(again)) == CMD_OK && strcmp(path, again), "a second snapshot in the same second overwrote the first");
}

static void testUploads() {
  freshCard();
  Rig rig;
  Commands &c = rig.fw->commands;
  const char *data = "hello, the DEV Board";
  const uint32_t n = (uint32_t)strlen(data), crc = crc32Update(0, (const uint8_t *)data, n);
  CHECK(crc32Update(0, (const uint8_t *)"123456789", 9) == 0xCBF43926, "CRC-32 of the check string");

  CHECK(c.uploadBegin("/Programs/h.txt", n, true, crc, true) == CMD_OK, "upload begin");
  CHECK(c.uploadData(0, (const uint8_t *)data, 5) == CMD_OK, "a piece");
  CHECK(c.uploadData(0, (const uint8_t *)data, 5) == CMD_UPLOAD, "a piece again at the same offset was taken");
  CHECK(c.uploadData(5, (const uint8_t *)data + 5, n - 5) == CMD_OK && c.uploadEnd() == CMD_OK, "the rest, and end");
  CHECK(readFile("/Programs/h.txt") == data && readFile("/Programs/h.txt.part") == "<none>", "the upload isn't the file");

  // A wrong CRC, or a short file: the old file stays, and no .part is left.
  CHECK(c.uploadBegin("/Programs/h.txt", n, true, crc ^ 1, true) == CMD_OK, "begin");
  c.uploadData(0, (const uint8_t *)"HELLO, THE DEV BOARD", n);
  CHECK(c.uploadEnd() == CMD_UPLOAD && readFile("/Programs/h.txt") == data && readFile("/Programs/h.txt.part") == "<none>",
        "a wrong CRC replaced the file or left its .part");
  c.uploadBegin("/Programs/h.txt", n, true, crc, true);
  c.uploadData(0, (const uint8_t *)data, 3);
  CHECK(c.uploadEnd() == CMD_UPLOAD && readFile("/Programs/h.txt") == data, "a short upload replaced the file");
  c.uploadBegin("/Programs/h.txt", 3, true, 0, false);
  CHECK(c.uploadData(0, (const uint8_t *)data, 4) == CMD_UPLOAD && !c.uploading(), "more than the size was taken");

  // Paths it refuses.
  CHECK(c.uploadBegin("ROMs/x", 1, true, 0, false) == CMD_UPLOAD, "a path not from the root");
  CHECK(c.uploadBegin("/ROMs/../x", 1, true, 0, false) == CMD_UPLOAD, "a path with ..");
  CHECK(c.uploadBegin("/Storage.bin", 1, true, 0, false) == CMD_UPLOAD, "over the Storage Card's image");
  CHECK(c.uploadBegin("/Settings.ini", 1, true, 0, false) == CMD_UPLOAD, "over the settings");
  CHECK(c.uploadBegin("/Nowhere/x.bin", 1, true, 0, false) == CMD_UPLOAD, "into a folder that isn't there");
  CHECK(c.uploadData(0, (const uint8_t *)data, 1) == CMD_UPLOAD && c.uploadEnd() == CMD_UPLOAD, "data with no upload begun");
}

//
// XMODEM
//

static uint16_t crc16(const uint8_t *b, int n) {
  uint16_t c = 0;
  for (int i = 0; i < n; i++) {
    c ^= (uint16_t)(b[i] << 8);
    for (int k = 0; k < 8; k++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
  }
  return c;
}

static std::string packet(int number, const std::string &payload, bool crc, int size = 128) {
  std::string p;
  p += (char)(size == 1024 ? 0x02 : 0x01);
  p += (char)number;
  p += (char)(0xFF - (number & 0xFF));
  std::string body = payload;
  body.resize(size, '\x1A');
  p += body;
  if (crc) {
    const uint16_t c = crc16((const uint8_t *)body.data(), size);
    p += (char)(c >> 8);
    p += (char)c;
  } else {
    uint8_t sum = 0;
    for (char ch : body) sum = (uint8_t)(sum + (uint8_t)ch);
    p += (char)sum;
  }
  return p;
}

static void testXmodem() {
  Output out(HAL_PORT_MENU);
  hal_mac_hook_ports(hookRead, hookWrite);
  portOut[HAL_PORT_MENU].clear();
  XmodemReceiver x;
  std::string got;
  auto feed = [&](const std::string &bytes, uint32_t t) {
    XmodemReceiver::Event last = XmodemReceiver::XM_WAITING;
    for (char ch : bytes) {
      const XmodemReceiver::Event e = x.feed((uint8_t)ch, t);
      if (e == XmodemReceiver::XM_BLOCK) got.append((const char *)x.block(), x.blockLength());
      if (e != XmodemReceiver::XM_WAITING && e != XmodemReceiver::XM_BLOCK) last = e;
    }
    return last;
  };

  x.begin(out, 0);
  CHECK(portOut[HAL_PORT_MENU] == "C", "it doesn't ask for CRC first");
  std::string damaged = packet(2, "second", true);
  damaged[10] ^= 1;
  feed(packet(1, "first", true), 10);
  feed(damaged, 20);
  feed(packet(2, "second", true), 30);
  feed(packet(2, "second", true), 40);                       // a repeat, after a lost ACK
  feed(packet(3, std::string(1000, 'k'), true, 1024), 50);
  const XmodemReceiver::Event end = feed("\x04", 60);
  CHECK(end == XmodemReceiver::XM_DONE, "EOT didn't end it");
  CHECK(got.size() == 128 + 128 + 1024 && got.compare(0, 5, "first") == 0 && got.compare(128, 6, "second") == 0 &&
        got[256] == 'k', "the blocks received are wrong (%zu bytes)", got.size());
  CHECK(portOut[HAL_PORT_MENU] == std::string("C\x06\x15\x06\x06\x06\x06", 7), "the answers to the sender are wrong");

  // Checksum mode, once the sender has ignored 'C' for half a minute.
  portOut[HAL_PORT_MENU].clear();
  got.clear();
  x.begin(out, 0);
  for (uint32_t t = 3000; t <= 33000; t += 3000) x.poll(t);
  CHECK(portOut[HAL_PORT_MENU].back() == 0x15, "it never fell back to the checksum kind");
  feed(packet(1, "sum", false), 34000);
  CHECK(feed("\x04", 34100) == XmodemReceiver::XM_DONE && got.compare(0, 3, "sum") == 0, "a checksum block wasn't taken");

  // Out of order, cancelled, and nothing sent.
  x.begin(out, 0);
  feed(packet(1, "a", true), 1);
  CHECK(feed(packet(3, "c", true), 2) == XmodemReceiver::XM_FAILED, "a block out of order wasn't refused");
  x.begin(out, 0);
  CHECK(feed("\x18", 1) == XmodemReceiver::XM_CANCELLED, "CAN didn't cancel");
  x.begin(out, 0);
  XmodemReceiver::Event e = XmodemReceiver::XM_WAITING;
  for (uint32_t t = 0; t <= 61000 && e == XmodemReceiver::XM_WAITING; t += 1000) e = x.poll(t);
  CHECK(e == XmodemReceiver::XM_FAILED, "a minute of nothing didn't give up");
}

//
// The menu and the agent
//

static void testMenu() {
  freshCard();
  Rig rig;
  std::string s = rig.menu("f");
  CHECK(has(s, "DB Controller | Version: " DBC_VERSION) && has(s, "ROM: BIOS.bin") && has(s, "Configure (I)O"), "the Info screen");
  CHECK(has(rig.menu("s"), "Clock must be stopped before stepping!"), "a step while running");
  CHECK(has(rig.menu("r"), "Stopped") && has(rig.menu("R"), "Running...") && has(rig.menu("r"), "Stopped"), "run and stop");
  s = rig.menu("k");
  CHECK(has(s, "| R |") && has(s, "PC: $"), "a cycle step's log line and registers");
  s = rig.menu("i5");
  CHECK(has(s, "(5) IO 6 $9400 - Bus") && rig.m->routeOf(0x9400) == ROUTE_BUS, "Configure I/O didn't switch the GPIO Card to the bus");
  s = rig.menu("6");
  CHECK(has(s, "(6) RAM  $0000 - Bus"), "Configure I/O: RAM");
  rig.menu("56");
  s = rig.menu("m");
  CHECK(has(s, "(0) - aardvark.bin") && has(s, "(1) - BIOS.bin") && has(s, "(3) - ?"), "the ROM list");
  CHECK(has(rig.menu("2"), "Loaded ROM: other.bin"), "a ROM loaded from the list");
  CHECK(has(rig.menu("c1"), "The cart wouldn't load. ") , "a short cart");
  CHECK(has(rig.menu("0"), "Loaded Cart: Game.crt (32K)") && has(rig.menu("u"), "Cart: None"), "a cart loaded and unloaded");
  CHECK(has(rig.menu("v"), "No cart loaded."), "save with no cart");
  s = rig.menu("d");
  CHECK(has(s, "Memory, page $00") && has(s, "$0000 : "), "the dump");
  s = rig.menu("[");
  CHECK(has(s, "Memory, page $FF") && has(s, "$FFF0 : "), "the dump's page wraps back to $FF");
  for (int i = 0; i < 0x91; i++) s = rig.menu("]");
  CHECK(has(s, "$9000 : -- -- --"), "an I/O window is dumped as --");
  CHECK(has(rig.menu("+"), "Frequency: 1 Hz") && has(rig.menu("-"), "Frequency: 1 MHz"), "the clock keys");
  CHECK(has(rig.menu("p"), "Success! (/Snapshots/"), "a snapshot");
  CHECK(has(rig.menu("g"), "Cycles: "), "the log");
  CHECK(has(rig.menu("n"), "This build has no network."), "N in a build without the network");
  {
    // selftest's second is real time: the menu waits for it.
    std::string out = rig.menu("x");
    for (int i = 0; i < 400 && !has(out, "Problems") && !has(out, "Problem:"); i++) { usleep(5000); out += rig.menu(""); }
    CHECK(has(out, "Self test: measuring for a second... Done") && has(out, "CPU in batches:") && has(out, "PHI2:"), "the menu's self test: %s", out.c_str());
  }
  CHECK(has(rig.menu("f"), "Network: None in this build"), "Info in a build without the network");

  // An upload by XMODEM.
  s = rig.menu("l");
  CHECK(has(s, "Upload to (R)OMs"), "the upload's first question");
  s = rig.menu("aNEW.BIN\r");
  CHECK(has(s, "Send /Programs/NEW.BIN by XMODEM now.") && s.back() == 'C', "the upload's prompt, and its 'C'");
  rig.menu(packet(1, std::string("uploaded by XMODEM\x1b\x1b", 20), true) + packet(2, "the second block", true));
  s = rig.menu("\x04");
  CHECK(has(s, "Uploaded /Programs/NEW.BIN, 256 bytes."), "the XMODEM upload didn't end: %s", s.c_str());
  const std::string file = readFile("/Programs/NEW.BIN");
  CHECK(file.size() == 256 && file.compare(0, 18, "uploaded by XMODEM") == 0 && file.compare(128, 16, "the second block") == 0,
        "the file uploaded by XMODEM");
  s = rig.menu("lrX\r\x1b");
  CHECK(has(s, "Cancelled.") && readFile("/ROMs/X.part") == "<none>", "Escape before the first block doesn't cancel");
  s = rig.menu("lr\x1b");
  CHECK(has(s, "Cancelled."), "Escape at the name doesn't cancel");
  s = rig.menu("lc\r");
  CHECK(has(s, "Cancelled."), "an empty name doesn't cancel");
}

static void testAgent() {
  freshCard();
  Rig rig;
  // Every command the agent knows, and what each must say.
  struct { const char *line, *answer; } cases[] = {
    { "help", "{\"ok\":true,\"commands\":[\"help\"," },
    { "info", "\"firmware\":\"DB Controller\"" },
    { "registers", "{\"ok\":true,\"registers\":{\"pc\":" },
    { "log 2", "{\"ok\":true,\"cycles\":[{\"address\":" },
    { "log 65", "\"error\":\"bad\"" },
    { "step", "\"error\":\"running\"" },
    { "stop", "{\"ok\":true,\"running\":false}" },
    { "tick", "{\"ok\":true,\"cycles\":[{" },
    { "step", "\"registers\":{\"pc\":" },
    { "run", "{\"ok\":true,\"running\":true}" },
    { "reset", "{\"ok\":true}" },
    { "clock", "\"choices\":[1,2,5," },
    { "clock 2000", "{\"ok\":true,\"frequency\":2000,\"clock\":\"2 kHz\"}" },
    { "clock faster", "\"frequency\":5000" },
    { "clock slower", "\"frequency\":2000" },
    { "clock 3", "\"error\":\"bad\"" },
    { "clock 1000000", "\"frequency\":1000000" },
    { "switches", "\"switches\":{\"ram\":\"internal\"" },
    { "switch gpio bus", "\"gpio\":\"bus\"" },
    { "switch gpio internal", "\"gpio\":\"internal\"" },
    { "switch flux bus", "\"error\":\"bad\"" },
    { "list roms", "\"files\":[\"aardvark.bin\",\"BIOS.bin\",\"other.bin\"]" },
    { "list carts", "\"files\":[\"Game.crt\",\"Short.crt\"]" },
    { "list programs", "\"files\":[]" },
    { "list socks", "\"error\":\"bad\"" },
    { "load rom other.bin", "{\"ok\":true,\"rom\":\"other.bin\"}" },
    { "load cart Short.crt", "\"error\":\"cart\"" },
    { "load cart Game.crt", "{\"ok\":true,\"cart\":\"Game.crt (32K)\"}" },
    { "save", "\"error\":\"nothing-to-save\"" },
    { "unload", "{\"ok\":true}" },
    { "unload", "\"error\":\"no-cart\"" },
    { "load program nothing", "\"error\":\"not-found\"" },
    { "read $A000 3", "{\"ok\":true,\"address\":40960,\"bytes\":\"EA00A0\"}" },
    { "read 0x9000 2", "\"bytes\":\"----\"" },
    { "read 70000", "\"error\":\"bad\"" },
    { "snapshot", "{\"ok\":true,\"path\":\"/Snapshots/" },
    { "upload 3 352441C2 /Programs/abc.bin", "{\"ok\":true,\"path\":\"/Programs/abc.bin\"}" },
    { "data 0 616263", "{\"ok\":true,\"received\":3}" },
    { "end", "{\"ok\":true,\"size\":3}" },
    { "upload 3 0 /Programs/abc.bin", "{\"ok\":true" },
    { "data 0 61626", "\"error\":\"bad\"" },
    { "cancel", "{\"ok\":true}" },
    { "end", "\"error\":\"upload\"" },
    { "frobnicate", "\"error\":\"bad\"" },
    { "network", "{\"ok\":true,\"network\":null}" },
    { "network on", "\"error\":\"no-network\"" },
    { "network renew", "\"error\":\"no-network\"" },
    { "counts", "{\"ok\":true,\"counts\":{\"running\":true" },
    { "counts phase", "\"phi2Phase\":" },
    { "counts sideways", "\"error\":\"bad\"" },
    { "upload 3 352441C2 /Programs/abc.bin", "{\"ok\":true" },
    { "data 0 616263 352441C3", "\"error\":\"piece\"" },
    { "data 0 616263 352441C2", "{\"ok\":true,\"received\":3}" },
    { "end", "{\"ok\":true,\"size\":3}" },
    { "data 0 61 0", "\"error\":\"upload\"" },
  };
  for (const auto &c : cases) {
    const std::string answer = rig.agent(c.line);
    CHECK(has(answer, c.answer) && answer.back() == '\n' && std::count(answer.begin(), answer.end(), '\n') == 1,
          "agent \"%s\" answered %s", c.line, answer.c_str());
  }
  CHECK(readFile("/Programs/abc.bin") == "abc", "the agent's upload");
  {
    // selftest measures for a real second.
    std::string out = rig.agent("selftest");
    for (int i = 0; i < 400 && out.empty(); i++) { usleep(5000); rig.pump(); out = portOut[HAL_PORT_AGENT]; }
    CHECK(has(out, "{\"ok\":true,\"selftest\":{\"running\":") && has(out, "\"problems\":[") && out.back() == '\n',
          "agent selftest answered %s", out.c_str());
  }
  // A blank line says nothing; a line too long says so.
  CHECK(rig.agent("") == "", "a blank line was answered");
  CHECK(has(rig.agent(std::string(1200, 'x')), "too long"), "a long line");
}

int main() {
  testSettings();
  testCommands();
  testUploads();
  testXmodem();
  testMenu();
  testAgent();
  printf("control: %ld checks, %ld failures\n", checks, failures);
  return failures ? 1 : 0;
}
