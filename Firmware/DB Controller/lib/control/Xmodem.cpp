#include "Xmodem.h"

enum : uint8_t { SOH = 0x01, STX = 0x02, EOT = 0x04, ACK = 0x06, NAK = 0x15, CAN = 0x18 };

static uint16_t crc16(const uint8_t *bytes, uint32_t length) {
  uint16_t crc = 0;
  for (uint32_t i = 0; i < length; i++) {
    crc ^= (uint16_t)(bytes[i] << 8);
    for (int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

void XmodemReceiver::begin(Output &output, uint32_t nowMs) {
  out = &output;
  crc = true;
  started = false;
  expected = 1;
  have = 0;
  tries = retries = 0;
  why = "";
  asked = nowMs;
  last = nowMs;
  send('C');
  tries = 1;
}

XmodemReceiver::Event XmodemReceiver::fail(const char *reason) {
  why = reason;
  cancel();
  return XM_FAILED;
}

void XmodemReceiver::cancel() {
  if (out == nullptr) return;
  send(CAN);
  send(CAN);
  out = nullptr;
}

XmodemReceiver::Event XmodemReceiver::poll(uint32_t nowMs) {
  if (out == nullptr) return XM_FAILED;
  if (!started) {
    if (nowMs - asked < 3000) return XM_WAITING;
    if (tries >= 20) return fail("nothing was sent for a minute");
    crc = tries < 10;   // after half a minute of 'C', ask for the checksum kind
    asked = nowMs;
    tries++;
    send(crc ? (uint8_t)'C' : (uint8_t)NAK);
    return XM_WAITING;
  }
  if (have && nowMs - last > 1000) {   // a block that stopped half way
    have = 0;
    if (++retries > 10) return fail("the sender stopped");
    send(NAK);
  } else if (!have && nowMs - last > 10000) {
    return fail("the sender stopped");
  }
  return XM_WAITING;
}

XmodemReceiver::Event XmodemReceiver::feed(uint8_t byte, uint32_t nowMs) {
  if (out == nullptr) return XM_FAILED;
  last = nowMs;
  if (have == 0) {
    if (byte == EOT) {
      send(ACK);
      out = nullptr;
      return started ? XM_DONE : XM_CANCELLED;
    }
    if (byte == CAN) {
      out = nullptr;
      why = "the sender cancelled";
      return XM_CANCELLED;
    }
    if (byte != SOH && byte != STX) return XM_WAITING;   // noise between blocks
    started = true;
    length = byte == STX ? 1024 : 128;
  }
  data[have++] = byte;
  const uint32_t whole = 3 + length + (crc ? 2 : 1);
  if (have < whole) return XM_WAITING;
  have = 0;

  const uint8_t number = data[1];
  bool good = (uint8_t)(number ^ data[2]) == 0xFF;
  if (good && crc) good = crc16(data + 3, length) == (uint16_t)((data[3 + length] << 8) | data[4 + length]);
  if (good && !crc) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i < length; i++) sum = (uint8_t)(sum + data[3 + i]);
    good = sum == data[3 + length];
  }
  if (!good) {
    if (++retries > 10) return fail("too many damaged blocks");
    send(NAK);
    return XM_WAITING;
  }
  retries = 0;
  if (number == (uint8_t)(expected - 1)) {   // our ACK was lost: the same block again
    send(ACK);
    return XM_WAITING;
  }
  if (number != expected) return fail("a block came out of order");
  expected++;
  send(ACK);
  return XM_BLOCK;
}
