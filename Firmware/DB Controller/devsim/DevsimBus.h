#ifndef _DEVSIM_BUS_H
#define _DEVSIM_BUS_H

#include "../lib/machine/machine.h"
#include "cards/TestCard.h"

// The bus on the Mac: a test card in any I/O window, and nothing elsewhere.
// Every card is clocked every cycle, as PHI2 reaches every slot of a
// Backplane, and its IRQB is joined onto the bus's. RESB low resets them.
class DevsimBus : public ExternalBus {
  public:
    TestCard *slots[MACHINE_SLOTS] = {};
    uint32_t frequency = 1000000;

    uint8_t access(uint16_t address, uint8_t data, uint8_t ctrl) override;
    void idle(uint8_t ctrl) override;
    uint8_t lines() override { return irq ? (uint8_t)(W65C02_NMIB | W65C02_RDY) : (uint8_t)(W65C02_IRQB | W65C02_NMIB | W65C02_RDY); }
    void powerOn();

  private:
    bool irq = false;
    bool inReset = false;
    void clock(uint8_t ctrl);
};

#endif
