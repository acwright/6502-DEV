// devsim: the DB Controller's firmware on the Mac.
//
// The same machine as on the Teensy, with the Mac's hardware layer (the SD card
// is a folder) and test cards on the bus: a TMS9918A at IO 8 and a SID at IO 7.
// With --pins, the bus is the Teensy's pin code driving a model of the DEV
// Board, which checks every rule of the bus as it runs (devsim/board/); without
// it, the cards are called directly. It runs what its arguments say, in order,
// so a test or a person can boot a ROM, type, wait for the screen, and look at
// it:
//
//   devsim --sd FOLDER [options] [steps]
//
// Options:
//   --sd FOLDER         the SD card (required)
//   --psram BYTES       PSRAM's size (8 MB unless set; 0 is a Teensy with no chip)
//   --clock UNIX        the clock chip's time at power-on (the Mac's unless set)
//   --frequency HZ      PHI2 (1,000,000 unless set)
//   --off WHAT          switch one off: ram, rom, ramcard, rtc, storage, serial, gpio
//   --echo              copy the Serial Card's output to stdout as it comes
//   --pins              run through the pin code and the model of the board
//   --late SEED         with --pins: late where the Teensy can be, at random
//   --report            with --pins: the model's counts at the end
//   --via               with --pins or --serve: a 65C22 at IO 6 on the bus, as the
//                       GPIO Card is with its stand-in switched off
//   --memory-card ROM   with --pins or --serve: the COB Memory Card on the bus, its
//                       EEPROM holding ROM (an image for $8000-$FFFF)
//
// Or, as the board, until Ctrl-C:
//   devsim --sd FOLDER --serve PORTS [--fast] [--late SEED] [--net PORT] [--net-delay MS]
// runs the firmware's own loop through the pins, in real time at its clock,
// with its three USB serial ports as pseudo-terminals linked from the folder
// PORTS: PORTS/menu, PORTS/console and PORTS/agent. A terminal, devctl or the
// bench tools open them as the board's. The settings, the ROM and the clock come
// from the SD card's /Settings.ini, as on the board. --fast runs as fast as the
// Mac can instead of in real time.
//
// The network listens on 127.0.0.1, on --net PORT, or on any free port without
// it; once it does, devsim says where, and writes "127.0.0.1:PORT" to PORTS/net
// for devctl --net. --net-delay holds the address back that long, as DHCP can.
//
// Steps, run in order after power-on, which loads /ROMs/BIOS.bin if it is there:
//   --rom PATH          load a ROM image
//   --cart PATH         load a cart (a --reset starts it)
//   --unload            unload the cart, saving what it wrote to itself
//   --program PATH      load a program at $0800
//   --reset             press RESET
//   --run CYCLES        run that many cycles
//   --type TEXT         type TEXT at the Serial Card, a character every 20,000 cycles
//   --key TEXT          type TEXT on the USB keyboard, the same way
//   --until TEXT        run until the screen shows TEXT; fail after --limit cycles
//   --until-serial TEXT run until the Serial Card has sent TEXT; the same
//   --limit CYCLES      the most an --until may run (30,000,000 unless set)
//   --screen            print the screen as text
//   --picture FILE      save the screen as it stands, as a PNG
//   --vram FILE         save the TMS9918A's 16 KB of video memory
//
// In TEXT, \r is Return, \e Escape, \n a line feed and \\ a backslash.
// devsim exits 0 when every step succeeded, and 1 at the first that didn't, or
// as soon as the model of the board finds a rule broken.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include "../lib/machine/machine.h"
#include "../lib/hal/hal.h"
#include "../lib/hal/mac/hal_mac.h"
#include "../lib/machine/cards/gpio/utilities.h"
#include "../lib/bus/BusRunner.h"
#include "../lib/control/Firmware.h"
#include "DevsimBus.h"
#include "board/DevBoard.h"
#include "board/IOCard.h"
#include "cards/SID.h"
#include "cards/TMS9918A.h"
#include "png.h"

static const uint32_t CYCLES_PER_KEYSTROKE = 20000;
static const uint32_t SLICE = 1000;   // cycles between passes of the main loop

static Machine *machine;
static DevsimBus bus;
static DevBoard board;
static BusRunner *runner = nullptr;   // with --pins
static TMS9918A video;
static SID sound;
static GPIOCard via;              // --via
static IOCard viaCard(via);
static MemoryCard memoryCard;     // --memory-card

// The cards on the board's far side, for --pins and --serve.
static void fitBoard(bool withVia, const char *memoryRom) {
  board.slots[SLOT_SOUND] = &sound;
  board.slots[SLOT_VIDEO] = &video;
  if (withVia) board.slots[SLOT_GPIO] = &viaCard;
  if (memoryRom) {
    FILE *f = fopen(memoryRom, "rb");
    if (!f) {
      fprintf(stderr, "devsim: the Memory Card's ROM image isn't there: %s\n", memoryRom);
      exit(1);
    }
    memset(memoryCard.rom, 0xFF, sizeof(memoryCard.rom));
    const size_t n = fread(memoryCard.rom, 1, sizeof(memoryCard.rom), f);
    fclose(f);
    if (n < sizeof(memoryCard.rom)) memmove(memoryCard.rom + sizeof(memoryCard.rom) - n, memoryCard.rom, n);   // a short image ends at $FFFF
    memset(memoryCard.ram, 0, sizeof(memoryCard.ram));
    board.memory = &memoryCard;
  }
}
static bool echo = false;
static std::string serialText;   // everything the Serial Card has sent
static uint64_t limit = 30000000;

static void fail(const char *what, const char *detail) {
  fprintf(stderr, "devsim: %s%s%s\n", what, detail ? ": " : "", detail ? detail : "");
  exit(1);
}

// The main loop's share, as on the Teensy: the mailboxes, after each slice.
static void loopPass() {
  machine->service();
  uint8_t byte;
  while (machine->serialOut.pop(byte)) {
    serialText.push_back((char)byte);
    if (echo) fputc(byte, stdout);
  }
  if (serialText.size() > (1u << 20)) serialText.erase(0, serialText.size() - (1u << 19));
}

// The model found a rule broken: say which, and stop.
static void checkBoard() {
  if (board.totalFaults() == 0 && runner->lateIdles == 0 && runner->lateLatches == 0) return;
  fprintf(stderr, "devsim: the bus broke a rule (late idles %llu, late bytes %llu):\n%s",
          (unsigned long long)runner->lateIdles, (unsigned long long)runner->lateLatches, board.report().c_str());
  exit(1);
}

static void run(uint64_t cycles) {
  if (runner == nullptr) {
    while (cycles) {
      uint32_t n = cycles < SLICE ? (uint32_t)cycles : SLICE;
      machine->run(n);
      cycles -= n;
      loopPass();
    }
    return;
  }
  // Through the pins: batches when the runner asks to be woken, as the PIT
  // would, and loop()'s share between them.
  runner->run(cycles);
  uint32_t wake = busNow();
  uint64_t served = machine->cycles;
  while (!runner->stopped()) {
    board.wakeAt(wake);
    wake = runner->batch();
    if (machine->cycles - served >= SLICE) {
      loopPass();
      served = machine->cycles;
    }
  }
  loopPass();
  checkBoard();
}

static std::string screenText() {
  char lines[24][41];
  video.textGrid(lines);
  std::string text;
  for (auto &line : lines) {
    std::string row(line);
    while (!row.empty() && row.back() == ' ') row.pop_back();
    text += row + "\n";
  }
  return text;
}

static std::string unescape(const char *text) {
  std::string out;
  for (const char *p = text; *p; p++) {
    if (*p == '\\' && p[1]) {
      p++;
      out += *p == 'r' ? '\r' : *p == 'n' ? '\n' : *p == 'e' ? '\x1B' : *p;
    } else {
      out += *p;
    }
  }
  return out;
}

// The USB keycode for a character, and whether Shift is wanted: the GPIO
// Card's own table, read backwards, and its list of shifted symbols.
static bool keycodeFor(char c, uint8_t &code, bool &shift) {
  static const char shifted[] = "!@#$%^&*()_+{}|:\"<>?~";
  static const char plain[]   = "1234567890-=[]\\;',./`";
  if (c >= 'a' && c <= 'z') c = (char)(c - 32);
  shift = false;
  const char *s = strchr(shifted, c);
  if (c && s) { c = plain[s - shifted]; shift = true; }
  for (int k = 0; k < 256; k++) {
    if (USB_HID_TO_ASCII[k] == (uint8_t)c) { code = (uint8_t)k; return true; }
  }
  return false;
}

static void typeSerial(const std::string &text) {
  for (char c : text) {
    while (!machine->serialIn.push((uint8_t)c)) run(SLICE);
    run(CYCLES_PER_KEYSTROKE);
  }
}

static void typeKeyboard(const std::string &text) {
  for (char c : text) {
    uint8_t code;
    bool shift;
    if (!keycodeFor(c, code, shift)) fail("no key for a character in --key", text.c_str());
    if (shift) machine->events.push({INPUT_KEY_DOWN, 0xE1});
    machine->events.push({INPUT_KEY_DOWN, code});
    run(CYCLES_PER_KEYSTROKE / 2);
    machine->events.push({INPUT_KEY_UP, code});
    if (shift) machine->events.push({INPUT_KEY_UP, 0xE1});
    run(CYCLES_PER_KEYSTROKE / 2);
  }
}

static void until(const std::string &text, bool serial) {
  uint64_t start = machine->cycles;
  while (true) {
    bool seen = serial ? serialText.find(text) != std::string::npos : screenText().find(text) != std::string::npos;
    if (seen) return;
    if (machine->cycles - start >= limit) {
      fprintf(stderr, "devsim: \"%s\" not seen after %llu cycles. The screen:\n%s", text.c_str(),
              (unsigned long long)(machine->cycles - start), screenText().c_str());
      exit(1);
    }
    run(10000);
  }
}

static bool switchOff(MachineConfig &c, const char *what) {
  if (!strcmp(what, "ram")) c.ram = false;
  else if (!strcmp(what, "rom")) c.rom = false;
  else if (!strcmp(what, "ramcard")) c.ramCard = false;
  else if (!strcmp(what, "rtc")) c.rtc = false;
  else if (!strcmp(what, "storage")) c.storage = false;
  else if (!strcmp(what, "serial")) c.serial = false;
  else if (!strcmp(what, "gpio")) c.gpio = false;
  else return false;
  return true;
}

static volatile sig_atomic_t quit = 0;
static void onSignal(int) { quit = 1; }

static uint64_t nanoseconds() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

// The board, until Ctrl-C: the firmware's loop() between batches, in real time.
static int serve(const char *ports, bool fast, uint16_t netPort) {
  if (!hal_mac_open_ports(ports)) fail("the serial ports couldn't be made in", ports);
  const std::string netFile = std::string(ports) + "/net";
  unlink(netFile.c_str());
  runner = new BusRunner(*machine);
  runner->begin();
  Firmware *firmware = new Firmware(*machine, *runner);
  firmware->begin(hal_clock_get(), netPort);
  board.powerOn();
  printf("devsim: the DEV's ports are %s/menu, %s/console and %s/agent. Ctrl-C stops it.\n", ports, ports, ports);
  fflush(stdout);
  signal(SIGINT, onSignal);
  signal(SIGTERM, onSignal);

  const uint64_t startNs = nanoseconds(), startClock = board.time();
  uint32_t wake = busNow();
  uint16_t listening = 0;
  while (!quit) {
    if (firmware->net.state.listening && firmware->net.state.port != listening) {
      listening = firmware->net.state.port;
      printf("devsim: the network is http://127.0.0.1:%u/\n", (unsigned)listening);
      fflush(stdout);
      FILE *f = fopen(netFile.c_str(), "w");
      if (f) {
        fprintf(f, "127.0.0.1:%u\n", (unsigned)listening);
        fclose(f);
      }
    }
    const uint64_t target = fast ? board.time() + BUS_CPU_HZ / 1000 : startClock + (nanoseconds() - startNs) * 3 / 5;
    while (board.time() < target) {
      board.wakeAt(wake);
      wake = runner->batch();
    }
    firmware->pass();
    board.frequency = machine->getFrequency();   // the cards' own timing follows the clock
    checkBoard();
    if (!fast) usleep(1000);
  }
  if (machine->cartLoaded()) machine->unloadCart();
  printf("devsim: stopped.\n");
  return 0;
}

int main(int argc, char **argv) {
  const char *sd = nullptr;
  uint32_t clock = 0;
  uint32_t frequency = 1000000;
  MachineConfig config;
  bool pins = false, report = false, fast = false;
  uint32_t lateSeed = 0;
  const char *servePorts = nullptr;
  uint16_t netPort = 0;
  bool withVia = false;
  const char *memoryRom = nullptr;

  // Options first, wherever they are
  for (int i = 1; i < argc; i++) {
    const char *a = argv[i];
    bool hasValue = i + 1 < argc;
    if (!strcmp(a, "--sd") && hasValue) sd = argv[++i];
    else if (!strcmp(a, "--psram") && hasValue) hal_mac_set_psram((uint32_t)strtoul(argv[++i], nullptr, 0));
    else if (!strcmp(a, "--clock") && hasValue) clock = (uint32_t)strtoul(argv[++i], nullptr, 0);
    else if (!strcmp(a, "--frequency") && hasValue) frequency = (uint32_t)strtoul(argv[++i], nullptr, 0);
    else if (!strcmp(a, "--off") && hasValue) { if (!switchOff(config, argv[++i])) fail("--off takes ram, rom, ramcard, rtc, storage, serial or gpio", argv[i]); }
    else if (!strcmp(a, "--echo")) echo = true;
    else if (!strcmp(a, "--pins")) pins = true;
    else if (!strcmp(a, "--late") && hasValue) lateSeed = (uint32_t)strtoul(argv[++i], nullptr, 0);
    else if (!strcmp(a, "--report")) report = true;
    else if (!strcmp(a, "--serve") && hasValue) servePorts = argv[++i];
    else if (!strcmp(a, "--fast")) fast = true;
    else if (!strcmp(a, "--net") && hasValue) netPort = (uint16_t)strtoul(argv[++i], nullptr, 0);
    else if (!strcmp(a, "--net-delay") && hasValue) hal_mac_net_delay((uint32_t)strtoul(argv[++i], nullptr, 0));
    else if (!strcmp(a, "--via")) withVia = true;
    else if (!strcmp(a, "--memory-card") && hasValue) memoryRom = argv[++i];
  }
  if (sd == nullptr) fail("--sd FOLDER is needed", nullptr);
  hal_mac_set_sd(sd);
  if (clock) hal_mac_fix_clock(clock);

  machine = new Machine();
  if (!machine->begin()) fail("no memory for the RAM Card", nullptr);
  machine->configure(config);
  machine->setFrequency(frequency);
  if (servePorts) {
    busUseHardware(&board);
    fitBoard(withVia, memoryRom);
    if (lateSeed) {
      board.lateness(lateSeed, 400, 4, 50);
      board.jitterCycle = 60;
    }
    return serve(servePorts, fast, netPort);
  }
  if (pins) {
    busUseHardware(&board);
    board.frequency = frequency;
    fitBoard(withVia, memoryRom);
    if (lateSeed) {
      board.lateness(lateSeed, 400, 4, 50);
      board.jitterCycle = 60;
    }
    runner = new BusRunner(*machine);
    runner->begin();
    runner->setFrequency(frequency);
  } else {
    bus.frequency = frequency;
    bus.slots[SLOT_SOUND] = &sound;
    bus.slots[SLOT_VIDEO] = &video;
    machine->setBus(&bus);
  }
  if (hal_exists("/ROMs/BIOS.bin")) machine->loadROM("/ROMs/BIOS.bin");
  machine->powerOn(hal_clock_get());
  if (pins) board.powerOn();
  else bus.powerOn();
  loopPass();

  for (int i = 1; i < argc; i++) {
    const char *a = argv[i];
    const char *value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (!strcmp(a, "--sd") || !strcmp(a, "--psram") || !strcmp(a, "--clock") || !strcmp(a, "--frequency") ||
        !strcmp(a, "--off") || !strcmp(a, "--late") || !strcmp(a, "--memory-card") || !strcmp(a, "--net") || !strcmp(a, "--net-delay")) {
      i++;
    } else if (!strcmp(a, "--echo") || !strcmp(a, "--pins") || !strcmp(a, "--report") || !strcmp(a, "--via")) {
    } else if (!strcmp(a, "--rom") && value) {
      if (!machine->loadROM(value)) fail("the ROM didn't load", value);
      i++;
    } else if (!strcmp(a, "--cart") && value) {
      CartStatus status = machine->loadCart(value);
      if (status != CART_OK) fail(cartStatusMessage(status), value);
      i++;
    } else if (!strcmp(a, "--unload")) {
      machine->unloadCart();
    } else if (!strcmp(a, "--program") && value) {
      if (!machine->loadProgram(value)) fail("the program didn't load", value);
      i++;
    } else if (!strcmp(a, "--reset")) {
      machine->reset(2);
    } else if (!strcmp(a, "--run") && value) {
      run(strtoull(value, nullptr, 0));
      i++;
    } else if (!strcmp(a, "--type") && value) {
      typeSerial(unescape(value));
      i++;
    } else if (!strcmp(a, "--key") && value) {
      typeKeyboard(unescape(value));
      i++;
    } else if (!strcmp(a, "--until") && value) {
      until(unescape(value), false);
      i++;
    } else if (!strcmp(a, "--until-serial") && value) {
      until(unescape(value), true);
      i++;
    } else if (!strcmp(a, "--limit") && value) {
      limit = strtoull(value, nullptr, 0);
      i++;
    } else if (!strcmp(a, "--screen")) {
      fputs(screenText().c_str(), stdout);
    } else if (!strcmp(a, "--vram") && value) {
      FILE *f = fopen(value, "wb");
      if (!f || fwrite(video.vram, 1, sizeof(video.vram), f) != sizeof(video.vram) || fclose(f) != 0) fail("the VRAM wasn't saved", value);
      i++;
    } else if (!strcmp(a, "--picture") && value) {
      // The screen as it stands, as --screen shows it: drawn from a copy, so
      // the card's own scanline and status aren't moved. The last frame the
      // card finished can be up to 1/60 s older, and miss what was just written.
      static uint8_t rgb[TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT * 3];
      static TMS9918A now;
      now = video;
      now.renderFrame();
      now.frameRGB(rgb);
      if (!writePNG(value, rgb, TMS_FRAME_WIDTH, TMS_FRAME_HEIGHT)) fail("the picture wasn't saved", value);
      i++;
    } else {
      fail("not understood", a);
    }
  }

  // A cart's own writes go back to the SD card, as on the Teensy's unload
  if (machine->cartLoaded()) machine->unloadCart();
  if (runner && report) {
    fprintf(stderr, "devsim: %llu cycles, %llu external, %llu moved, %llu yields; the board: %s",
            (unsigned long long)runner->cyclesRun, (unsigned long long)runner->externals,
            (unsigned long long)runner->moves, (unsigned long long)runner->yields, board.report().c_str());
  }
  fflush(stdout);
  return 0;
}
