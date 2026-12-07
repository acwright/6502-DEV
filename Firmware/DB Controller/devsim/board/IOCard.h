#ifndef _IO_CARD_H
#define _IO_CARD_H

#include "../../lib/machine/cards/IO.h"
#include "../cards/TestCard.h"

// A stand-in card put on the far side of the bus as a real one: the GPIO
// Card's 65C22, say, with its stand-in switched off.
class IOCard : public TestCard {
  public:
    explicit IOCard(IO &io) : io(io) {}
    uint8_t read(uint16_t address) override { return io.read(address); }
    void write(uint16_t address, uint8_t value) override { io.write(address, value); }
    uint8_t tick(uint32_t frequency) override { return io.tick(frequency); }
    void reset(bool) override { io.reset(); }

  private:
    IO &io;
};

#endif
