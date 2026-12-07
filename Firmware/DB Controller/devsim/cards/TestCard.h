#ifndef _TEST_CARD_H
#define _TEST_CARD_H

#include <stdint.h>

// A card on devsim's bus: a real card's behaviour, on the Mac. tick() is
// called every cycle, as PHI2 falls, whether the cycle reached the bus or not,
// and returns the card's IRQB: 0x80 while it pulls it low.
class TestCard {
  public:
    virtual ~TestCard() = default;
    virtual uint8_t read(uint16_t address) = 0;
    virtual void write(uint16_t address, uint8_t value) = 0;
    virtual uint8_t tick(uint32_t frequency) = 0;
    virtual void reset(bool powerOn) = 0;
};

#endif
