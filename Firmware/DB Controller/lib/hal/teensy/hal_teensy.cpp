// hal_teensy.cpp: hal.h on the Teensy 4.1. The only file of the firmware's,
// with startup.cpp and src/main.cpp, that includes Arduino's headers or a
// library's. Called from loop() and setup(), never from a batch.
#include <Arduino.h>
#include <SD.h>
#include <USBHost_t36.h>
#include <atomic>
#include <string.h>

#include "../hal.h"
#include "hal_teensy.h"

extern "C" {
  extern uint8_t external_psram_size;   // MB, set by the core or startup.cpp
  void *extmem_malloc(size_t size);
  void extmem_free(void *ptr);
}

//
// The SD card: SdFat through Teensy's SD, on the built-in socket (SDIO).
//

struct hal_file {
  FsFile file;
  bool inUse = false;
};
static hal_file files[HAL_MAX_FILES];
static bool sdBegun = false, sdPresent = false;
static uint32_t sdCheckedAt = 0;

void hal_teensy_sd_begin() {
  sdBegun = SD.begin(BUILTIN_SDCARD);
  sdPresent = sdBegun && SD.mediaPresent();
  sdCheckedAt = millis();
}

// Asking the card costs a command, so the answer is kept for half a second.
bool hal_sd_present(void) {
  if (millis() - sdCheckedAt >= 500) {
    sdCheckedAt = millis();
    sdPresent = SD.mediaPresent();
  }
  return sdPresent;
}

hal_file_t *hal_open(const char *path, int mode) {
  if (!hal_sd_present()) return nullptr;
  hal_file *f = nullptr;
  for (auto &candidate : files) {
    if (!candidate.inUse) { f = &candidate; break; }
  }
  if (f == nullptr) return nullptr;
  const oflag_t flags = mode == HAL_READ ? O_RDONLY : mode == HAL_UPDATE ? O_RDWR : (O_RDWR | O_CREAT | O_TRUNC);
  if (mode != HAL_CREATE && !SD.sdfs.exists(path)) return nullptr;
  f->file = SD.sdfs.open(path, flags);
  if (!f->file || f->file.isDirectory()) {
    if (f->file) f->file.close();
    return nullptr;
  }
  f->inUse = true;
  return f;
}

int32_t hal_read(hal_file_t *file, void *buffer, uint32_t length) {
  const int n = file->file.read(buffer, length);
  return n < 0 ? -1 : (int32_t)n;
}

int32_t hal_write(hal_file_t *file, const void *buffer, uint32_t length) {
  return file->file.write(buffer, length) == length ? (int32_t)length : -1;
}

bool hal_seek(hal_file_t *file, uint32_t position) { return file->file.seekSet(position); }
uint32_t hal_size(hal_file_t *file) { return (uint32_t)file->file.fileSize(); }

void hal_close(hal_file_t *file) {
  if (file == nullptr) return;
  file->file.close();
  file->inUse = false;
}

bool hal_exists(const char *path) { return hal_sd_present() && SD.sdfs.exists(path); }
bool hal_remove(const char *path) { return hal_sd_present() && SD.sdfs.remove(path); }

// The Storage Card's image: written with zeros, 32 KB at a time, as the DB
// Emulator always made it. About half a minute for 256 MB, once.
bool hal_make_zeroed(const char *path, uint32_t size) {
  if (!hal_sd_present()) return false;
  FsFile f = SD.sdfs.open(path, O_RDWR | O_CREAT | O_TRUNC);
  if (!f) return false;
  static uint8_t zeros[32768] DMAMEM;
  memset(zeros, 0, sizeof(zeros));
  f.preAllocate(size);
  bool ok = true;
  for (uint32_t done = 0; ok && done < size; done += sizeof(zeros)) {
    const uint32_t n = size - done < sizeof(zeros) ? size - done : sizeof(zeros);
    ok = f.write(zeros, n) == n;
  }
  f.close();
  if (!ok) SD.sdfs.remove(path);
  return ok;
}

bool hal_mkdir(const char *path) { return hal_sd_present() && (SD.sdfs.exists(path) || SD.sdfs.mkdir(path)); }

bool hal_rename(const char *from, const char *to) {
  if (!hal_sd_present()) return false;
  if (SD.sdfs.exists(to)) SD.sdfs.remove(to);
  return SD.sdfs.rename(from, to);
}

struct hal_dir {
  FsFile dir;
  bool open = false;
};
static hal_dir oneDir;

hal_dir_t *hal_dir_open(const char *path) {
  if (!hal_sd_present() || oneDir.open) return nullptr;
  oneDir.dir = SD.sdfs.open(path, O_RDONLY);
  if (!oneDir.dir || !oneDir.dir.isDirectory()) {
    if (oneDir.dir) oneDir.dir.close();
    return nullptr;
  }
  oneDir.open = true;
  return &oneDir;
}

bool hal_dir_next(hal_dir_t *dir, char *name, uint32_t size) {
  FsFile entry;
  while (entry.openNext(&dir->dir, O_RDONLY)) {
    char found[256];
    const size_t n = entry.getName(found, sizeof(found));
    const bool file = !entry.isDirectory();
    entry.close();
    if (!file || n == 0 || found[0] == '.' || n >= size) continue;
    memcpy(name, found, n + 1);
    return true;
  }
  return false;
}

void hal_dir_close(hal_dir_t *dir) {
  if (dir == nullptr || !dir->open) return;
  dir->dir.close();
  dir->open = false;
}

//
// The three USB serial ports. Reads take what has come; writes take what the
// port has room for, and nothing waits. What the computer hasn't read waits on
// the Teensy, as on any USB serial port: a port that takes nothing holds the
// Serial Card up, as CTS would, and the menu's and the agent's words wait in
// their 16 KB (Output.h). Only with USB not set up at all is anything dropped.
//

int32_t hal_port_read(int port, uint8_t *buffer, uint32_t length) {
  switch (port) {
    case HAL_PORT_MENU: return usb_serial_read(buffer, length);
    case HAL_PORT_CONSOLE: return usb_serial2_read(buffer, length);
    case HAL_PORT_AGENT: return usb_serial3_read(buffer, length);
    default: return 0;
  }
}

static uint32_t agentWrittenAt = 0;
static bool agentUnflushed = false;

int32_t hal_port_write(int port, const uint8_t *buffer, uint32_t length) {
  if (!usb_configuration) return (int32_t)length;
  int room;
  switch (port) {
    case HAL_PORT_MENU: room = usb_serial_write_buffer_free(); break;
    case HAL_PORT_CONSOLE: room = usb_serial2_write_buffer_free(); break;
    case HAL_PORT_AGENT: room = usb_serial3_write_buffer_free(); break;
    default: return (int32_t)length;
  }
  if (room <= 0) return 0;
  if ((uint32_t)room < length) length = (uint32_t)room;
  switch (port) {
    case HAL_PORT_MENU: return usb_serial_write(buffer, length);
    case HAL_PORT_CONSOLE: return usb_serial2_write(buffer, length);
    default:
      agentWrittenAt = micros();
      agentUnflushed = true;
      return usb_serial3_write(buffer, length);
  }
}

// The core sends a part-filled packet from a timer: for the third port it
// borrows QuadTimer 1, whose interrupt never came here, so an answer waited
// for the next to push it out. loop() sends it instead, 250 us after the
// last write to the port.
static void flushAgentPort() {
  if (agentUnflushed && micros() - agentWrittenAt >= 250) {
    agentUnflushed = false;
    usb_serial3_flush_output();
  }
}

//
// The clock chip, PSRAM, the time and the clocks.
//

uint32_t hal_clock_get(void) { return (uint32_t)rtc_get(); }
void hal_clock_set(uint32_t unix_seconds) { rtc_set(unix_seconds); }

uint32_t hal_psram_size(void) { return (uint32_t)external_psram_size << 20; }
void *hal_psram_alloc(uint32_t size) { return external_psram_size ? extmem_malloc(size) : nullptr; }
void hal_psram_free(void *memory) { if (memory) extmem_free(memory); }

uint32_t hal_millis(void) { return millis(); }
uint32_t hal_micros(void) { return micros(); }
uint32_t hal_cpu_hz(void) { return F_CPU_ACTUAL; }
uint32_t hal_bus_hz(void) { return F_BUS_ACTUAL; }

//
// The USB keyboard and joysticks (USB host), for the GPIO Card: as the DB
// Emulator read them. The keyboard's callbacks come from USB host's
// interrupt; a ring takes them to loop().
//

static USBHost usb;
static USBHub hub1(usb), hub2(usb);
static KeyboardController keyboard(usb);
static JoystickController joystick(usb);

struct HalEvent { uint8_t kind, value; };
static HalEvent ring[64];
static std::atomic<uint8_t> ringHead{0}, ringTail{0};

static void pushEvent(uint8_t kind, uint8_t value) {
  const uint8_t h = ringHead.load(std::memory_order_relaxed);
  if ((uint8_t)(h - ringTail.load(std::memory_order_acquire)) >= 64) return;
  ring[h & 63] = {kind, value};
  ringHead.store((uint8_t)(h + 1), std::memory_order_release);
}

// USBHost_t36 gives the modifiers as 0x67-0x6E; the GPIO Card wants their
// HID codes, 0xE0-0xE7.
static uint8_t hidCode(uint8_t keycode) { return keycode >= 0x67 && keycode <= 0x6E ? (uint8_t)(keycode - 0x67 + 0xE0) : keycode; }
static void onKeyDown(uint8_t keycode) { pushEvent(0 /* INPUT_KEY_DOWN */, hidCode(keycode)); }
static void onKeyUp(uint8_t keycode) { pushEvent(1 /* INPUT_KEY_UP */, hidCode(keycode)); }

// An Xbox controller as the DB joystick: bits A, B, X, Y, up, down, left,
// right, from the buttons and the left stick or the D-pad.
static void readJoystick() {
  if (!joystick.available()) return;
  const uint32_t buttons = joystick.getButtons();
  if (joystick.joystickType() == JoystickController::XBOX360 || joystick.joystickType() == JoystickController::XBOXONE) {
    uint8_t b = (uint8_t)(buttons & 0x0F);
    const int x = joystick.getAxis(0), y = joystick.getAxis(1);
    const int t = 128;
    if ((buttons & 0x0100) || y < -t) b |= 0x10;
    if ((buttons & 0x0200) || y > t) b |= 0x20;
    if ((buttons & 0x0400) || x < -t) b |= 0x40;
    if ((buttons & 0x0800) || x > t) b |= 0x80;
    pushEvent(2 /* INPUT_JOYSTICK */, b);
  }
  joystick.joystickDataClear();
}

void hal_teensy_usb_begin() {
  usb.begin();
  keyboard.attachRawPress(onKeyDown);
  keyboard.attachRawRelease(onKeyUp);
}

bool hal_input_next(uint8_t *kind, uint8_t *value) {
  const uint8_t t = ringTail.load(std::memory_order_relaxed);
  if (t == ringHead.load(std::memory_order_acquire)) return false;
  *kind = ring[t & 63].kind;
  *value = ring[t & 63].value;
  ringTail.store((uint8_t)(t + 1), std::memory_order_release);
  return true;
}

#ifdef DBC_BUSLOG
extern volatile uint8_t dbcStage;
#define HAL_STAGE(n) (dbcStage = (n))
#else
#define HAL_STAGE(n) ((void)0)
#endif

#ifdef DBC_BUSLOG
volatile bool dbcUsbHostOff = false;   // the diagnostic build's switch: no USB host work in loop()
#endif

void hal_poll(void) {
  HAL_STAGE(1);
  flushAgentPort();
#ifdef DBC_BUSLOG
  if (dbcUsbHostOff) return;
#endif
  HAL_STAGE(2);
  usb.Task();
  HAL_STAGE(3);
  readJoystick();
}

//
// The DEV Board's buttons (Rev 1.0 and 1.1): pressed is low, with the pads'
// pull-ups. A press counts once it has held 20 ms.
//

static const uint8_t BUTTON_PIN[4] = { 20, 21, 22, 23 };   // Run/Stop, Step, Clock, Reset
static uint8_t buttonStable = 0, buttonSeen = 0;
static uint32_t buttonSince = 0;

void hal_teensy_buttons_begin() {
  for (uint8_t pin : BUTTON_PIN) pinMode(pin, INPUT_PULLUP);
}

uint8_t hal_buttons(void) {
  uint8_t now = 0;
  for (int i = 0; i < 4; i++) {
    if (!digitalReadFast(BUTTON_PIN[i])) now |= (uint8_t)(1u << i);
  }
  if (now != buttonSeen) {
    buttonSeen = now;
    buttonSince = millis();
    return 0;
  }
  if (now == buttonStable || millis() - buttonSince < 20) return 0;
  const uint8_t pressed = (uint8_t)(now & ~buttonStable);
  buttonStable = now;
  return pressed;
}

//
// The network: QNEthernet, its calls none that wait. In a build without the
// network, there's no hardware.
//

#ifdef DBC_NET
#include <QNEthernet.h>
using namespace qindesign::network;

static EthernetServer server;
static bool listening = false;
static EthernetClient clients[HAL_NET_CONNECTIONS];
static bool clientInUse[HAL_NET_CONNECTIONS];

bool hal_net_begin(void) {
  Ethernet.setHostname("6502");
  if (!Ethernet.begin()) return false;                  // DHCP started, not waited for
  if (Ethernet.hardwareStatus() == EthernetNoHardware) return false;
  MDNS.begin("6502");                                   // 6502.local
  MDNS.addService("_http", "_tcp", 80);
  return true;
}

void hal_net_poll(void) { Ethernet.loop(); }

uint32_t hal_net_address(void) {
  if (!Ethernet.linkState()) return 0;
  const IPAddress ip = Ethernet.localIP();
  return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3];
}

uint16_t hal_net_listen(uint16_t port) {
  if (!listening) listening = server.begin(port);
  return listening ? port : 0;
}

void hal_net_unlisten(void) {
  if (listening) server.end();
  listening = false;
}

int hal_net_accept(void) {
  if (!listening) return -1;
  int c = 0;
  while (c < HAL_NET_CONNECTIONS && clientInUse[c]) c++;
  if (c == HAL_NET_CONNECTIONS) return -1;
  EthernetClient client = server.accept();
  if (!client) return -1;
  clients[c] = client;
  clientInUse[c] = true;
  return c;
}

static bool valid(int c) { return c >= 0 && c < HAL_NET_CONNECTIONS && clientInUse[c]; }

int32_t hal_net_read(int c, uint8_t *buffer, uint32_t length) {
  if (!valid(c)) return -1;
  const int ready = clients[c].available();
  if (ready <= 0) return clients[c].connected() ? 0 : -1;
  const int n = clients[c].read(buffer, (size_t)ready < length ? (size_t)ready : length);
  return n < 0 ? -1 : n;
}

int32_t hal_net_write(int c, const uint8_t *buffer, uint32_t length) {
  if (!valid(c)) return -1;
  if (!clients[c].connected()) return -1;
  const int room = clients[c].availableForWrite();
  if (room <= 0) return 0;
  const size_t n = clients[c].write(buffer, (size_t)room < length ? (size_t)room : length);
  clients[c].flush();
  return (int32_t)n;
}

void hal_net_shutdown(int c) {
  if (valid(c)) clients[c].closeOutput();
}

void hal_net_close(int c) {
  if (!valid(c)) return;
  clients[c].close();                                   // never stop(), which waits
  clients[c] = EthernetClient();
  clientInUse[c] = false;
}

#else

bool hal_net_begin(void) { return false; }
void hal_net_poll(void) {}
uint32_t hal_net_address(void) { return 0; }
uint16_t hal_net_listen(uint16_t) { return 0; }
void hal_net_unlisten(void) {}
int hal_net_accept(void) { return -1; }
int32_t hal_net_read(int, uint8_t *, uint32_t) { return -1; }
int32_t hal_net_write(int, const uint8_t *, uint32_t) { return -1; }
void hal_net_shutdown(int) {}
void hal_net_close(int) {}

#endif
