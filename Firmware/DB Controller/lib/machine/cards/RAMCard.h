#ifndef _RAM_CARD_H
#define _RAM_CARD_H

#include "IO.h"

#define RC_BLOCK_SIZE   0x400
#define RC_BANKS_PSRAM  0x100   // 256 KB a card, with the PSRAM chip
#define RC_BANKS_SMALL  0x10    // 16 KB a card, in the Teensy's own RAM

// One RAM Card window: 1 KB of a larger memory, picked by the bank register,
// which a write to the window's last byte sets (the byte is stored too). The
// memory is the machine's, given at power-on; the card only looks into it.
class RAMCard: public IO {
  private:
    uint8_t *data = nullptr;
    uint8_t bank = 0;
    uint8_t mask = 0;

  public:
    // banks is RC_BANKS_PSRAM or RC_BANKS_SMALL, and data holds that many KB.
    void attach(uint8_t *data, uint16_t banks) { this->data = data; this->mask = (uint8_t)(banks - 1); this->bank = 0; }

    uint8_t read(uint16_t address) override;
    void    write(uint16_t address, uint8_t value) override;
    uint8_t tick(uint32_t cpuFrequency) override { (void)cpuFrequency; return 0x00; }
    // A reset does not touch the memory, or the bank register, as before.
    void    reset() override {}

    uint8_t currentBank() const { return bank; }
};

#endif
