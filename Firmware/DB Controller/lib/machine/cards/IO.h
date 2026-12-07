#ifndef _IO_H
#define _IO_H

#include <stdint.h>
#include <string.h>

// A stand-in card in one of the I/O windows. read() and write() take the
// address inside the card's 1 KB window. tick() is called once a cycle, every
// cycle, as PHI2 falls, and returns the card's interrupt line: 0x80 while it
// pulls IRQB low. cpuFrequency is the PHI2 frequency the machine is set to.
class IO {
  public:
    virtual ~IO() = default;

    virtual uint8_t read(uint16_t address) = 0;
    virtual void    write(uint16_t address, uint8_t value) = 0;
    virtual uint8_t tick(uint32_t cpuFrequency) = 0;
    virtual void    reset() = 0;
};

#endif
