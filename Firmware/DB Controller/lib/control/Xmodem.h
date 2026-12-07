/*
 * Xmodem.h: a file received by XMODEM, for the menu's upload, since a terminal
 * can send that and nothing else. CRC-16 blocks of 128 bytes, or 1,024 (STX),
 * or the checksum kind if the sender won't do CRC. Fed a byte at a time and
 * polled with the time; never waits.
 *
 * XMODEM pads the last block to its full length with $1A, and the file keeps
 * the padding: harmless for a ROM, a cart or a program, which are whole blocks
 * or loaded at a fixed place.
 */
#ifndef _XMODEM_H
#define _XMODEM_H

#include <stdint.h>

#include "Output.h"

class XmodemReceiver {
  public:
    enum Event : uint8_t { XM_WAITING, XM_BLOCK, XM_DONE, XM_CANCELLED, XM_FAILED };

    // Starts asking the sender to begin: 'C', every three seconds, for a minute.
    void begin(Output &out, uint32_t nowMs);
    // A byte from the sender. XM_BLOCK when a block is whole: block() and
    // blockLength() have it, and it has been acknowledged.
    Event feed(uint8_t byte, uint32_t nowMs);
    // The time passing: asks again, or gives up.
    Event poll(uint32_t nowMs);
    // Stops it, telling the sender.
    void cancel();

    // Nothing has come yet, not even part of a block: an Escape typed now is
    // the person, not the file.
    bool idle() const { return !started && have == 0; }

    const uint8_t *block() const { return data + 3; }
    uint32_t blockLength() const { return length; }
    const char *problem() const { return why; }

  private:
    Output *out = nullptr;
    bool crc = true, started = false;
    uint8_t expected = 1;
    uint8_t data[3 + 1024 + 2];
    uint32_t have = 0, length = 0, last = 0, asked = 0;
    uint8_t tries = 0, retries = 0;
    const char *why = "";

    Event fail(const char *reason);
    void send(uint8_t byte) { char c = (char)byte; out->write(&c, 1); out->flush(); }
};

#endif
