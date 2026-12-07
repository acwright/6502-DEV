#include "RAMCard.h"

uint8_t RAMCard::read(uint16_t address) {
  return this->data[((uint32_t)(this->bank & this->mask) << 10) | (address & 0x3FF)];
}

void RAMCard::write(uint16_t address, uint8_t value) {
  address &= 0x3FF;
  if (address == 0x03FF) {
    this->bank = value;
  }
  this->data[((uint32_t)(this->bank & this->mask) << 10) | address] = value;
}
