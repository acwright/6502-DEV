#ifndef _SERIAL_CARD_H
#define _SERIAL_CARD_H

#include "IO.h"
#include "../ring.h"

// The rings between the card and the Serial Card's USB port. loop() moves the
// bytes; the card only pushes and pops.
#define SC_RING_SIZE 1024
typedef ByteRing<SC_RING_SIZE> SerialRing;

/*                                REGISTERS                           */
/* ------------------------------------------------------------------ */
/* | # |            WRITE             |             READ            | */
/* ------------------------------------------------------------------ */
/* | 0 |    TRANSMIT DATA REGISTER    |    RECEIVE DATA REGISTER    | */
/* ------------------------------------------------------------------ */
/* | 1 |       PROGRAM RESET          |       STATUS REGISTER       | */
/* ------------------------------------------------------------------ */
/* | 2 |                       COMMAND REGISTER                     | */
/* ------------------------------------------------------------------ */
/* | 3 |                       CONTROL REGISTER                     | */
/* ------------------------------------------------------------------ */

#define SC_CMD_DTR                0b00000001
#define SC_CMD_IRD                0b00000010
#define SC_CMD_TIC0               0b00000100
#define SC_CMD_TIC1               0b00001000
#define SC_CMD_REM                0b00010000
#define SC_CMD_PME                0b00100000
#define SC_CMD_PMC0               0b01000000
#define SC_CMD_PMC1               0b10000000

#define SC_CTRL_SBR0              0b00000001
#define SC_CTRL_SBR1              0b00000010
#define SC_CTRL_SBR2              0b00000100
#define SC_CTRL_SBR3              0b00001000
#define SC_CTRL_RCS               0b00010000
#define SC_CTRL_WL0               0b00100000
#define SC_CTRL_WL1               0b01000000
#define SC_CTRL_SBN               0b10000000

#define SC_STATUS_PARITY_ERROR    0b00000001
#define SC_STATUS_FRAMING_ERROR   0b00000010
#define SC_STATUS_OVERRUN         0b00000100
#define SC_STATUS_RX_REG_FULL     0b00001000
#define SC_STATUS_TX_REG_EMPTY    0b00010000
#define SC_STATUS_DCD             0b00100000 // Active low: 0 = carrier detected
#define SC_STATUS_DSR             0b01000000 // Active low: 0 = data set ready
#define SC_STATUS_IRQ             0b10000000

// The standard Serial Card, with `CTS EN` at ground: CTSB, DCDB and DSRB all
// permanently low. See the top of SerialCard.cpp.
class SerialCard: public IO {
  private:
    // Registers
    uint8_t tx;
    uint8_t rx;
    uint8_t cmd;
    uint8_t ctrl;
    uint8_t status;

    // Pending transmit flag
    bool txPending;
    uint8_t rxPollCounter;

    // The R6551's DTR gate on the receiver and the transmitter; see the
    // comments on their definitions for what is and is not modelled
    bool receiverEnabled();
    bool transmitterEnabled();

    SerialRing *rxRing = nullptr;  // from the port, to the 6502
    SerialRing *txRing = nullptr;  // from the 6502, to the port

  public:
    SerialCard();
    ~SerialCard() {};

    void attach(SerialRing *rx, SerialRing *tx) { this->rxRing = rx; this->txRing = tx; }
    
    uint8_t read(uint16_t address) override;
    void    write(uint16_t address, uint8_t value) override;
    uint8_t tick(uint32_t cpuFrequency) override;
    void    reset() override;
};

#endif