#include "Commands.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../hal/hal.h"

uint32_t crc32Update(uint32_t crc, const uint8_t *bytes, uint32_t length) {
  crc = ~crc;
  for (uint32_t i = 0; i < length; i++) {
    crc ^= bytes[i];
    for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

bool Commands::sdMissing() const { return !hal_sd_present(); }

// A change to the machine from loop(): between batches (BusRunner::lock).
struct Locked {
  BusRunner &runner;
  explicit Locked(BusRunner &r) : runner(r) { runner.lock(); }
  ~Locked() { runner.unlock(); }
};

void Commands::save() {
  if (hal_sd_present()) settings.write();
}

void Commands::applySwitches() {
  Locked locked(runner);
  MachineConfig c;
  c.ram = settings.internal[SW_RAM];
  c.rom = settings.internal[SW_ROM];
  c.ramCard = settings.internal[SW_RAMCARD];
  c.rtc = settings.internal[SW_RTC];
  c.storage = settings.internal[SW_STORAGE];
  c.serial = settings.internal[SW_SERIAL];
  c.gpio = settings.internal[SW_GPIO];
  machine.configure(c);
}

void Commands::begin(uint32_t unixSeconds) {
  if (!settings.read() && hal_sd_present()) settings.write();
  applySwitches();
  runner.setFrequency(settings.frequency);
  char path[96];
  snprintf(path, sizeof(path), "%s/%s", FOLDER_PATH[FOLDER_ROMS], settings.romImage);
  {
    Locked locked(runner);
    machine.loadROM(path);
    machine.powerOn(unixSeconds);
  }
  wantRunning = false;
  if (settings.runAtPowerOn) run();
}

void Commands::service() {
  if (testing && hal_millis() - testFrom >= SELFTEST_MS) selftestEnd();
  if (frequencyWaiting && runner.stopped()) {
    runner.setFrequency(newFrequency);
    frequencyWaiting = false;
    if (wantRunning) runner.run();
  }
}

bool Commands::settled() const {
  return !testing && !frequencyWaiting && runner.stopped() == !wantRunning;
}

//
// Running
//

CmdStatus Commands::run() {
  if (!settled() && !wantRunning) return CMD_BUSY;   // a step still going
  wantRunning = true;
  runner.run();
  return CMD_OK;
}

CmdStatus Commands::stop() {
  if (frequencyWaiting) return CMD_BUSY;
  wantRunning = false;
  runner.stop();
  return CMD_OK;
}

CmdStatus Commands::stepInstruction() {
  if (wantRunning) return CMD_RUNNING;
  if (!settled()) return CMD_BUSY;
  runner.run(BUS_FOREVER, true);
  return CMD_OK;
}

CmdStatus Commands::stepCycle() {
  if (wantRunning) return CMD_RUNNING;
  if (!settled()) return CMD_BUSY;
  runner.run(1);
  return CMD_OK;
}

CmdStatus Commands::reset() {
  uint32_t hold = wantRunning ? settings.frequency / 10 : 2;   // 100 ms, as the reset button always held it
  Locked locked(runner);
  machine.reset(hold < 2 ? 2 : hold);
  return CMD_OK;
}

//
// The clock
//

CmdStatus Commands::setFrequency(uint32_t hertz) {
  if (frequencyIndex(hertz) < 0) return CMD_BAD;
  if (!settled()) return CMD_BUSY;
  if (hertz == settings.frequency) return CMD_OK;
  settings.frequency = hertz;
  save();
  if (runner.stopped()) {
    runner.setFrequency(hertz);
  } else {
    newFrequency = hertz;
    frequencyWaiting = true;
    runner.stop();
  }
  return CMD_OK;
}

CmdStatus Commands::faster() {
  const int i = frequencyIndex(settings.frequency);
  return setFrequency(FREQUENCY[(i + 1) % FREQUENCIES]);
}

CmdStatus Commands::slower() {
  const int i = frequencyIndex(settings.frequency);
  return setFrequency(FREQUENCY[(i + FREQUENCIES - 1) % FREQUENCIES]);
}

//
// The switches
//

CmdStatus Commands::setSwitch(Switch s, bool internal) {
  if (s >= SWITCHES) return CMD_BAD;
  settings.internal[s] = internal;
  applySwitches();
  save();
  return CMD_OK;
}

//
// Files
//

static int byName(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }

CmdStatus Commands::list(Folder folder) {
  if (folder >= FOLDERS) return CMD_BAD;
  files = 0;
  listedFolder = folder;
  if (sdMissing()) return CMD_NO_SD;
  hal_mkdir(FOLDER_PATH[folder]);
  hal_dir_t *dir = hal_dir_open(FOLDER_PATH[folder]);
  if (dir == NULL) return CMD_FAILED;
  while (files < FILES_MAX && hal_dir_next(dir, names[files], FILE_NAME_MAX)) {
    if (strcasecmp(names[files] + strlen(names[files]) - (strlen(names[files]) < 5 ? 0 : 5), ".part")) files++;
  }
  hal_dir_close(dir);
  qsort(names, files, FILE_NAME_MAX, byName);
  return CMD_OK;
}

static bool filePath(Folder folder, const char *name, char *path, unsigned size) {
  if (name == NULL || !*name || strchr(name, '/') || strlen(name) >= FILE_NAME_MAX) return false;
  return snprintf(path, size, "%s/%s", FOLDER_PATH[folder], name) < (int)size;
}

CmdStatus Commands::loadROM(const char *name) {
  char path[96];
  if (sdMissing()) return CMD_NO_SD;
  if (!filePath(FOLDER_ROMS, name, path, sizeof(path)) || !hal_exists(path)) return CMD_NOT_FOUND;
  bool loaded;
  {
    Locked locked(runner);
    loaded = machine.loadROM(path);
  }
  if (!loaded) return CMD_FAILED;
  snprintf(settings.romImage, sizeof(settings.romImage), "%s", name);
  save();
  return CMD_OK;
}

CmdStatus Commands::loadCart(const char *name) {
  char path[96];
  if (sdMissing()) return CMD_NO_SD;
  if (!filePath(FOLDER_CARTS, name, path, sizeof(path)) || !hal_exists(path)) return CMD_NOT_FOUND;
  {
    Locked locked(runner);
    lastCart = machine.loadCart(path);
  }
  return lastCart == CART_OK ? CMD_OK : CMD_CART;
}

CmdStatus Commands::loadProgram(const char *name) {
  char path[96];
  if (sdMissing()) return CMD_NO_SD;
  if (!filePath(FOLDER_PROGRAMS, name, path, sizeof(path)) || !hal_exists(path)) return CMD_NOT_FOUND;
  bool loaded;
  {
    Locked locked(runner);
    loaded = machine.loadProgram(path);
  }
  if (!loaded) return CMD_FAILED;
  snprintf(program, sizeof(program), "%s", name);
  return CMD_OK;
}

CmdStatus Commands::unloadCart() {
  if (!machine.cartLoaded()) return CMD_NO_CART;
  Locked locked(runner);
  machine.unloadCart();
  return CMD_OK;
}

CmdStatus Commands::saveCart() {
  if (!machine.cartLoaded()) return CMD_NO_CART;
  if (!machine.cart.dirty()) return CMD_NOTHING_TO_SAVE;
  Locked locked(runner);
  return machine.cart.saveDirty() ? CMD_OK : CMD_FAILED;
}

const char *Commands::cartLine(char *buffer, unsigned size) const {
  if (!machine.cartLoaded()) {
    snprintf(buffer, size, "None");
    return buffer;
  }
  const char *path = machine.cart.path();
  const char *slash = strrchr(path, '/');
  const char *target = cartTarget(machine.cart.size());
  int n = snprintf(buffer, size, "%s (%s", slash ? slash + 1 : path, target ? target : "?");
  if (machine.cart.banked() && n > 0 && (unsigned)n < size) n += snprintf(buffer + n, size - n, ", bank $%02X", machine.cart.bank());
  if (machine.cart.dirty() && n > 0 && (unsigned)n < size) n += snprintf(buffer + n, size - n, ", unsaved");
  if (n > 0 && (unsigned)n < size) snprintf(buffer + n, size - n, ")");
  return buffer;
}

//
// Memory
//

bool Commands::readable(uint16_t address) const {
  const Route r = machine.routeOf(address);
  return r == ROUTE_RAM || r == ROUTE_ROM || r == ROUTE_CART;
}

uint8_t Commands::peek(uint16_t address) const {
  switch (machine.routeOf(address)) {
    case ROUTE_RAM: return machine.ram[address];
    case ROUTE_ROM: return machine.rom[address - MACHINE_ROM_BASE];
    case ROUTE_CART: return machine.cart.read(address);
    default: return 0xFF;
  }
}

CmdStatus Commands::snapshot(char *path, unsigned size) {
  if (sdMissing()) return CMD_NO_SD;
  hal_mkdir("/Snapshots");
  const uint32_t now = hal_clock_get();
  snprintf(path, size, "/Snapshots/%u.bin", (unsigned)now);
  for (int n = 2; hal_exists(path) && n < 100; n++) snprintf(path, size, "/Snapshots/%u-%d.bin", (unsigned)now, n);
  hal_file_t *file = hal_open(path, HAL_CREATE);
  if (file == NULL) return CMD_FAILED;
  Locked locked(runner);   // the RAM as it stands at one moment
  const bool ok = hal_write(file, machine.ram, sizeof(machine.ram)) == (int32_t)sizeof(machine.ram);
  hal_close(file);
  return ok ? CMD_OK : CMD_FAILED;
}

//
// Uploads
//

//
// selftest
//

static void runnerCounts(const BusRunner &r, SelfTestResult &s) {
  s.cycles = r.cyclesRun;
  s.externals = r.externals;
  s.moves = r.moves;
  s.yields = r.yields;
  s.batches = r.batches;
  s.lateIdles = r.lateIdles;
  s.lateLatches = r.lateLatches;
}

void Commands::counts(RunCounts &c, bool phase) {
  c = RunCounts();
  c.millis = hal_millis();
  c.cycles = runner.cyclesRun;
  c.externals = runner.externals;
  c.moves = runner.moves;
  c.yields = runner.yields;
  c.batches = runner.batches;
  c.lateIdles = runner.lateIdles;
  c.lateLatches = runner.lateLatches;
  c.busyClocks = runner.busyClocks;
  c.running = wantRunning;
  c.frequency = settings.frequency;
  c.cpuHz = hal_cpu_hz();
  if (phase && wantRunning) {
    c.phi2Phase = runner.phi2Phase();
    c.phi2Measured = c.phi2Phase != INT32_MIN;
    if (!c.phi2Measured) c.phi2Phase = 0;
  }
}

CmdStatus Commands::selftest() {
  if (!settled()) return CMD_BUSY;
  runnerCounts(runner, testStart);
  testBusyFrom = runner.busyClocks;
  runner.clearWorst();
  longestPass = 0;
  testFrom = hal_millis();
  testStart.running = wantRunning;
  testing = true;
  return CMD_OK;
}

void Commands::selftestEnd() {
  SelfTestResult &r = testResult;
  r = SelfTestResult();
  r.millis = hal_millis() - testFrom;
  runnerCounts(runner, r);
  r.cycles -= testStart.cycles;
  r.externals -= testStart.externals;
  r.moves -= testStart.moves;
  r.yields -= testStart.yields;
  r.batches -= testStart.batches;
  r.lateIdles -= testStart.lateIdles;
  r.lateLatches -= testStart.lateLatches;
  r.running = testStart.running && wantRunning;
  r.frequency = settings.frequency;
  r.cpuHz = hal_cpu_hz();
  r.busHz = hal_bus_hz();
  const double clocks = (double)r.millis * (r.cpuHz / 1000.0);
  r.cpuShare = clocks > 0 ? (float)((double)(runner.busyClocks - testBusyFrom) / clocks) : 0;
  r.worstWakeLate = runner.worstWakeLate;
  r.lowestLead = runner.lowestLead == INT32_MAX ? 0 : runner.lowestLead;
  r.worstEnd = runner.worstEnd;
  r.longestPass = longestPass;
  if (r.running) {
    r.phi2Phase = runner.phi2Phase();
    r.phi2Measured = r.phi2Phase != INT32_MIN;
    if (!r.phi2Measured) r.phi2Phase = 0;
  }
  r.psram = hal_psram_size();
  r.sd = hal_sd_present();
  hal_file_t *f = r.sd ? hal_open("/" ST_STORAGE_FILE_NAME, HAL_READ) : NULL;
  if (f) {
    static uint8_t block[4096];
    r.storageBytes = hal_size(f);
    const uint32_t t = hal_micros();
    const bool ok = hal_seek(f, 0x100000) && hal_read(f, block, sizeof(block)) == (int32_t)sizeof(block);
    r.sdReadMicros = ok ? (int32_t)(hal_micros() - t) : -2;
    hal_close(f);
  }
  testing = false;
}

int Commands::selftestProblems(const char *problems[SELFTEST_PROBLEMS]) const {
  const SelfTestResult &r = testResult;
  int n = 0;
  if (r.lateIdles) problems[n++] = "An access stayed on the bus after PHI2 rose: a card saw it twice";
  if (r.lateLatches) problems[n++] = "A byte was taken after PHI2 fell";
  if (r.worstEnd > BUS_END_MAX) problems[n++] = "Ending a cycle took longer than BUS_END_MAX allows";
  if (r.cpuShare > 0.75f) problems[n++] = "The core and the bus took more than three quarters of the CPU";
  if (r.cpuHz != 600000000u || r.busHz != 150000000u) problems[n++] = "The CPU isn't at 600 MHz with the bus at 150 MHz";
  if (r.phi2Measured && (r.phi2Phase > 30 || r.phi2Phase < -30)) problems[n++] = "PHI2 is off its schedule";
  if (!r.sd) problems[n++] = "No SD card";
  else if (r.sdReadMicros == -1) problems[n++] = "Storage.bin couldn't be opened";
  else if (r.storageBytes < ST_STORAGE_SIZE) problems[n++] = "Storage.bin is smaller than the Storage Card's 256 MB: delete it, and the DEV makes a new one";
  else if (r.sdReadMicros < 0) problems[n++] = "Storage.bin couldn't be read";
  return n;
}

CmdStatus Commands::setNetwork(bool on) {
  if (net == nullptr) return CMD_NO_NETWORK;
  if (settings.network != on) {
    settings.network = on;
    save();
  }
  return CMD_OK;
}

CmdStatus Commands::renewNetwork() {
  if (net == nullptr) return CMD_NO_NETWORK;
  if (!network() || net->address == 0) return CMD_NO_ADDRESS;
  renewWanted = true;
  return CMD_OK;
}

CmdStatus Commands::uploadFail(const char *why) {
  uploadWhy = why;
  return CMD_UPLOAD;
}

CmdStatus Commands::uploadBegin(const char *path, uint32_t size, bool sizeKnown, uint32_t crc, bool crcKnown) {
  if (sdMissing()) return CMD_NO_SD;
  uploadCancel();
  if (path[0] != '/' || strstr(path, "..") || strlen(path) >= sizeof(uploadPath) - 1 || path[strlen(path) - 1] == '/') {
    return uploadFail("the path must start at the card's root, as /ROMs/BIOS.bin");
  }
  if (!strcasecmp(path, "/" ST_STORAGE_FILE_NAME) || !strcasecmp(path, SETTINGS_PATH)) {
    return uploadFail("that file is the DEV's own");
  }
  snprintf(uploadPath, sizeof(uploadPath), "%s", path);
  snprintf(uploadTemp, sizeof(uploadTemp), "%s.part", path);
  upload = hal_open(uploadTemp, HAL_CREATE);
  if (upload == nullptr) return uploadFail("it couldn't be written there: is the folder there?");
  uploadReceived = 0;
  uploadRunning = 0;
  uploadSize = size;
  uploadSizeKnown = sizeKnown;
  uploadCrc = crc;
  uploadCrcKnown = crcKnown;
  uploadWhy = "";
  return CMD_OK;
}

CmdStatus Commands::uploadData(uint32_t offset, const uint8_t *bytes, uint32_t length) {
  if (upload == nullptr) return uploadFail("no upload begun");
  if (offset != uploadReceived) return uploadFail("not the next piece: send from the offset received so far");
  if (uploadSizeKnown && uploadReceived + length > uploadSize) {
    uploadCancel();
    return uploadFail("more than the size given");
  }
  if (hal_write(upload, bytes, length) != (int32_t)length) {
    uploadCancel();
    return uploadFail("the SD card wouldn't take it");
  }
  uploadRunning = crc32Update(uploadRunning, bytes, length);
  uploadReceived += length;
  return CMD_OK;
}

CmdStatus Commands::uploadEnd() {
  if (upload == nullptr) return uploadFail("no upload begun");
  if (uploadSizeKnown && uploadReceived != uploadSize) {
    uploadCancel();
    return uploadFail("it ended short of the size given");
  }
  if (uploadCrcKnown && uploadRunning != uploadCrc) {
    uploadCancel();
    return uploadFail("its CRC-32 isn't the one given");
  }
  hal_close(upload);
  upload = nullptr;
  if (hal_exists(uploadPath)) hal_remove(uploadPath);
  if (!hal_rename(uploadTemp, uploadPath)) {
    hal_remove(uploadTemp);
    return uploadFail("it couldn't be put in its place");
  }
  return CMD_OK;
}

void Commands::uploadCancel() {
  if (upload == nullptr) return;
  hal_close(upload);
  upload = nullptr;
  hal_remove(uploadTemp);
}
