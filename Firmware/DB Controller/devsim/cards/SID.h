#ifndef _SID_H
#define _SID_H

#include "TestCard.h"

// The SID on the Sound Card, for devsim: the DB Emulator's Sound Card, which
// keeps the registers and runs voice 3's oscillator and noise for OSC3, which
// the BIOS's SID probe reads. No sound. Every register write is counted, so a
// test can see what a program sent.
class SID : public TestCard {
  public:
    SID();

    uint8_t read(uint16_t address) override;
    void write(uint16_t address, uint8_t value) override;
    uint8_t tick(uint32_t frequency) override;
    void reset(bool powerOn) override;

    uint8_t registers[32];
    uint32_t writes = 0;

  private:
    uint32_t v3Accumulator = 0;
    uint32_t v3NoiseShift = 0x7FFFF8;
};

#endif
