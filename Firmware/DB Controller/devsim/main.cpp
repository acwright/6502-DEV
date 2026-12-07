// devsim: the DB Controller's firmware on the Mac.
//
// The same machine as on the Teensy, with the Mac's hardware layer (the SD card
// is a folder) and test cards on the bus: a TMS9918A at IO 8 and a SID at IO 7.
// It runs what its arguments say, in order, so a test or a person can boot a
// ROM, type, wait for the screen, and look at it:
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
// devsim exits 0 when every step succeeded, and 1 at the first that didn't.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>

#include "../lib/machine/machine.h"
#include "../lib/hal/hal.h"
#include "../lib/hal/mac/hal_mac.h"
#include "../lib/machine/cards/gpio/utilities.h"
#include "DevsimBus.h"
#include "cards/SID.h"
#include "cards/TMS9918A.h"
#include "png.h"

static const uint32_t CYCLES_PER_KEYSTROKE = 20000;
static const uint32_t SLICE = 1000;   // cycles between passes of the main loop

static Machine *machine;
static DevsimBus bus;
static TMS9918A video;
static SID sound;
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

static void run(uint64_t cycles) {
  while (cycles) {
    uint32_t n = cycles < SLICE ? (uint32_t)cycles : SLICE;
    machine->run(n);
    cycles -= n;
    loopPass();
  }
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

int main(int argc, char **argv) {
  const char *sd = nullptr;
  uint32_t clock = 0;
  uint32_t frequency = 1000000;
  MachineConfig config;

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
  }
  if (sd == nullptr) fail("--sd FOLDER is needed", nullptr);
  hal_mac_set_sd(sd);
  if (clock) hal_mac_fix_clock(clock);

  machine = new Machine();
  if (!machine->begin()) fail("no memory for the RAM Card", nullptr);
  machine->configure(config);
  machine->setFrequency(frequency);
  bus.frequency = frequency;
  bus.slots[SLOT_SOUND] = &sound;
  bus.slots[SLOT_VIDEO] = &video;
  machine->setBus(&bus);
  if (hal_exists("/ROMs/BIOS.bin")) machine->loadROM("/ROMs/BIOS.bin");
  machine->powerOn(hal_clock_get());
  bus.powerOn();
  loopPass();

  for (int i = 1; i < argc; i++) {
    const char *a = argv[i];
    const char *value = i + 1 < argc ? argv[i + 1] : nullptr;
    if (!strcmp(a, "--sd") || !strcmp(a, "--psram") || !strcmp(a, "--clock") || !strcmp(a, "--frequency") || !strcmp(a, "--off")) {
      i++;
    } else if (!strcmp(a, "--echo")) {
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
  fflush(stdout);
  return 0;
}
