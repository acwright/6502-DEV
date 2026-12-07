#include "machine.h"

#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "../hal/hal.h"

#define STORAGE_PATH "/" ST_STORAGE_FILE_NAME
#define RAMCARD_BYTES_PSRAM (2u * RC_BANKS_PSRAM * RC_BLOCK_SIZE)  // 512 KB, both windows
#define RAMCARD_BYTES_SMALL (2u * RC_BANKS_SMALL * RC_BLOCK_SIZE)  // 32 KB

Machine::Machine() {
  bus = &emptyBus;

  serial.attach(&serialIn, &serialOut);

  // The GPIO Card's attachments, as the DB Emulator has them: the keyboard
  // matrix first, then the keyboard encoder, then the joysticks.
  gpio.attachToPortA(&keyboardMatrix);
  gpio.attachToPortB(&keyboardMatrix);
  gpio.attachToPortA(&keyboardEncoder);
  gpio.attachToPortB(&keyboardEncoder);
  gpio.attachToPortA(&joystickA);
  gpio.attachToPortB(&joystickB);

  slotCard[SLOT_RAMCARD1] = &ramCard1;
  slotCard[SLOT_RAMCARD2] = &ramCard2;
  slotCard[SLOT_RTC] = &rtc;
  slotCard[SLOT_STORAGE] = &storage;
  slotCard[SLOT_SERIAL] = &serial;
  slotCard[SLOT_GPIO] = &gpio;
  slotCard[SLOT_SOUND] = nullptr;
  slotCard[SLOT_VIDEO] = nullptr;

  memset(ram, 0, sizeof(ram));
  memset(rom, 0xFF, sizeof(rom));
  memset(trace, 0, sizeof(trace));
  buildRoutes();
  pins = w65c02_init(&cpu);
}

Machine::~Machine() {
  if (ramCardMemory == nullptr) return;
  if (ramCardBanks == RC_BANKS_PSRAM) hal_psram_free(ramCardMemory);
  else free(ramCardMemory);
}

bool Machine::begin() {
  if (ramCardMemory == nullptr) {
    uint32_t bytes = RAMCARD_BYTES_PSRAM;
    ramCardMemory = (uint8_t *)hal_psram_alloc(bytes);
    ramCardBanks = RC_BANKS_PSRAM;
    if (ramCardMemory == nullptr) {
      bytes = RAMCARD_BYTES_SMALL;
      ramCardMemory = (uint8_t *)malloc(bytes);
      ramCardBanks = RC_BANKS_SMALL;
    }
    if (ramCardMemory == nullptr) {
      ramCardBanks = 0;
      return false;
    }
    memset(ramCardMemory, 0, bytes);
    ramCard1.attach(ramCardMemory, ramCardBanks);
    ramCard2.attach(ramCardMemory + (uint32_t)ramCardBanks * RC_BLOCK_SIZE, ramCardBanks);
  }

  // The Storage Card's image, made once. On the Teensy this takes a while.
  if (hal_sd_present() && !hal_exists(STORAGE_PATH)) {
    hal_make_zeroed(STORAGE_PATH, ST_STORAGE_SIZE);
  }
  return true;
}

void Machine::powerOn(uint32_t unixSeconds) {
  memset(ram, 0, sizeof(ram));
  if (ramCardMemory != nullptr) {
    memset(ramCardMemory, 0, 2u * ramCardBanks * RC_BLOCK_SIZE);
    ramCard1.attach(ramCardMemory, ramCardBanks);
    ramCard2.attach(ramCardMemory + (uint32_t)ramCardBanks * RC_BLOCK_SIZE, ramCardBanks);
  }
  rtc.powerOn(unixSeconds);
  resetCards();
  pins = w65c02_init(&cpu);
  cycles = 0;
  resetHold = 2;
}

void Machine::reset(uint32_t holdCycles) {
  resetCards();
  resetHold = holdCycles < 2 ? 2 : holdCycles;
}

void Machine::resetCards() {
  // RESB reaches every card. The RAM Card's memory, the cart's flash and the
  // RTC's time and RAM are kept, as a reset keeps them on the bench.
  cart.reset();
  rtc.reset();
  storage.reset();
  serial.reset();
  gpio.reset();
}

void Machine::configure(const MachineConfig &config) {
  cfg = config;
  buildRoutes();
}

void Machine::buildRoutes() {
  bool slotInternal[MACHINE_SLOTS] = {
    cfg.ramCard, cfg.ramCard, cfg.rtc, cfg.storage, cfg.serial, cfg.gpio, false, false
  };

  for (uint32_t page = 0; page < 256; page++) {
    uint32_t address = page << 8;
    uint8_t route;
    if (address < MACHINE_IO_BASE) {
      route = cfg.ram ? ROUTE_RAM : ROUTE_BUS;
    } else if (address <= MACHINE_IO_END) {
      uint8_t slot = (uint8_t)((address - MACHINE_IO_BASE) >> 10);
      route = slotInternal[slot] ? (uint8_t)(ROUTE_SLOT + slot) : (uint8_t)ROUTE_BUS;
    } else if (address >= MACHINE_CART_BASE && hasCart) {
      route = ROUTE_CART;
    } else {
      route = cfg.rom ? ROUTE_ROM : ROUTE_BUS;
    }
    routes[page] = route;
  }
}

FASTRUN void Machine::cycle() {
  const uint8_t ctrl = cycleCtrl();
  if (cycleExternal()) {
    const uint8_t value = bus->access(pins.addr, pins.data, ctrl);
    endCycle(value, bus->lines());
  } else {
    // The bus's idle cycle comes before the internal access, which may be slow
    // (the RAM Card in PSRAM): the pins put the bus idle here.
    bus->idle(ctrl);
    endCycle(0xFF, bus->lines());
  }
}

FASTRUN void Machine::endCycle(uint8_t busData, uint8_t busLines) {
  w65c02_pins_t p = pins;

  uint8_t resb = W65C02_RESB;
  if (resetHold) {
    resb = 0;
    resetHold--;
  }

  const uint16_t address = p.addr;
  const bool reading = (p.ctrl & W65C02_RWB) != 0;
  const uint8_t route = routes[address >> 8];

  // The access, while PHI2 is high
  bool external = false;
  switch (route) {
    case ROUTE_RAM:
      if (reading) p.data = ram[address];
      else ram[address] = p.data;
      break;
    case ROUTE_ROM:
      if (reading) p.data = rom[address - MACHINE_ROM_BASE];
      break;
    case ROUTE_CART:
      if (reading) p.data = cart.read(address);
      else cart.write(address, p.data);
      break;
    case ROUTE_BUS:
      external = true;
      if (reading) p.data = busData;
      break;
    default: {
      IO *card = slotCard[route - ROUTE_SLOT];
      if (reading) p.data = card->read(address & 0x3FF);
      else card->write(address & 0x3FF, p.data);
      break;
    }
  }

  trace[traceNext++ & (MACHINE_TRACE - 1)] = { address, p.data, (uint8_t)(p.ctrl & (W65C02_RWB | W65C02_SYNC)) };

  // PHI2 falls: the stand-ins that are in count it, and the lines are joined.
  uint8_t irq = 0;
  if (cfg.rtc) irq |= rtc.tick(frequency);
  if (cfg.storage) irq |= storage.tick(frequency);
  if (cfg.serial) irq |= serial.tick(frequency);
  if (cfg.gpio) irq |= gpio.tick(frequency);

  uint8_t in = (uint8_t)((busLines & (W65C02_IRQB | W65C02_NMIB)) | W65C02_RDY | resb);
  if (irq & 0x80) in &= (uint8_t)~W65C02_IRQB;
  if (external && !(busLines & W65C02_RDY)) in &= (uint8_t)~W65C02_RDY;  // ruling 15: RDY on external cycles

  p.ctrl = (uint8_t)((p.ctrl & W65C02_OUTPUTS) | in);
  pins = w65c02_tick(&cpu, p);
  cycles++;
}

void Machine::takeEvents() {
  InputEvent event;
  while (events.pop(event)) {
    switch (event.kind) {
      case INPUT_KEY_DOWN:
      case INPUT_KEY_UP: {
        bool down = event.kind == INPUT_KEY_DOWN;
        keyboardMatrix.updateKey(event.value, down);
        keyboardEncoder.updateKeyPortB(event.value, down);
        break;
      }
      case INPUT_JOYSTICK:
        joystickB.updateJoystick(event.value);
        break;
    }
    gpio.attachmentsChanged();
  }
}

void Machine::run(uint32_t count) {
  takeEvents();
  while (count--) cycle();
}

//
// loop()'s side
//

void Machine::service() {
  storage.setMediaPresent(hal_sd_present());
  serviceStorage();

  uint32_t sequence, seconds;
  if (rtc.clockSetPending(sequence, seconds)) {
    hal_clock_set(seconds);
    rtc.clockSetDone(sequence);
  }
  rtc.setClockSeconds(hal_clock_get());
}

void Machine::serviceStorage() {
  StorageRequest &request = storage.pending();
  if (request.state.load(std::memory_order_acquire) != ST_REQ_POSTED) return;

  bool ok = false;
  hal_file_t *file = hal_sd_present() ? hal_open(STORAGE_PATH, HAL_UPDATE) : nullptr;
  if (file != nullptr) {
    switch (request.op) {
      case ST_OP_READ:
        ok = hal_seek(file, request.sector * ST_SECTOR_SIZE) &&
             hal_read(file, request.buffer, ST_SECTOR_SIZE) == (int32_t)ST_SECTOR_SIZE;
        break;
      case ST_OP_WRITE:
        ok = hal_seek(file, request.sector * ST_SECTOR_SIZE) &&
             hal_write(file, request.buffer, ST_SECTOR_SIZE) == (int32_t)ST_SECTOR_SIZE;
        break;
      case ST_OP_ERASE: {
        static uint8_t zeros[ST_SECTOR_SIZE];
        ok = hal_seek(file, request.sector * ST_SECTOR_SIZE);
        for (uint32_t i = 0; ok && i < request.count; i++) {
          ok = hal_write(file, zeros, ST_SECTOR_SIZE) == (int32_t)ST_SECTOR_SIZE;
        }
        break;
      }
    }
    hal_close(file);
  }

  request.ok = ok;
  request.state.store(ST_REQ_DONE, std::memory_order_release);
}

//
// Loading
//

bool Machine::loadROM(const char *path) {
  hal_file_t *file = hal_open(path, HAL_READ);
  if (file == nullptr) return false;
  int32_t got = hal_read(file, rom, MACHINE_ROM_SIZE);
  hal_close(file);
  return got > 0;
}

bool Machine::loadProgram(const char *path) {
  hal_file_t *file = hal_open(path, HAL_READ);
  if (file == nullptr) return false;
  int32_t got = hal_read(file, ram + MACHINE_PROGRAM, MACHINE_RAM_SIZE - MACHINE_PROGRAM);
  hal_close(file);
  return got > 0;
}

CartStatus Machine::loadCart(const char *path) {
  // Whatever is in the slot keeps what it wrote to itself, and the bus stops
  // asking before the old bytes go away.
  if (hasCart) cart.saveDirty();
  hasCart = false;
  buildRoutes();

  CartStatus status = cart.load(path);
  if (status != CART_OK) {
    cart.unload();
    return status;
  }
  hasCart = true;
  buildRoutes();
  return CART_OK;
}

void Machine::unloadCart() {
  if (hasCart) cart.saveDirty();
  hasCart = false;
  buildRoutes();
  cart.unload();
}
