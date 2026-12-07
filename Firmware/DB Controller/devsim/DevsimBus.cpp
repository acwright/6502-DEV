#include "DevsimBus.h"

uint8_t DevsimBus::access(uint16_t address, uint8_t data, uint8_t ctrl) {
  uint8_t value = 0xFF;  // nothing answers: the data lines float high
  if (address >= MACHINE_IO_BASE && address <= MACHINE_IO_END) {
    TestCard *card = slots[(address - MACHINE_IO_BASE) >> 10];
    if (card != nullptr) {
      if (ctrl & W65C02_RWB) value = card->read(address & 0x3FF);
      else card->write(address & 0x3FF, data);
    }
  }
  clock(ctrl);
  return value;
}

void DevsimBus::idle(uint8_t ctrl) {
  clock(ctrl);
}

void DevsimBus::clock(uint8_t ctrl) {
  bool reset = (ctrl & W65C02_RESB) == 0;
  if (reset && !inReset) {
    for (TestCard *card : slots) if (card) card->reset(false);
  }
  inReset = reset;

  uint8_t pulled = 0;
  for (TestCard *card : slots) if (card) pulled |= card->tick(frequency);
  irq = (pulled & 0x80) != 0;
}

void DevsimBus::powerOn() {
  for (TestCard *card : slots) if (card) card->reset(true);
  irq = false;
  inReset = false;
}
