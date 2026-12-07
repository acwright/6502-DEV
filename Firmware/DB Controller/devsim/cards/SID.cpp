#include "SID.h"

#include <string.h>

SID::SID() {
  reset(true);
}

uint8_t SID::read(uint16_t address) {
  uint8_t reg = address & 0x1F;

  if (reg == 0x1B) {
    // OSC3: live voice 3 waveform output (required for BIOS ProbeSID)
    uint8_t ctrl = registers[0x12];
    if (ctrl & 0x80) return (uint8_t)((v3NoiseShift >> 8) & 0xFF);       // noise
    if (ctrl & 0x20) return (uint8_t)((v3Accumulator >> 16) & 0xFF);     // sawtooth
    if (ctrl & 0x10) {                                                    // triangle
      uint8_t msb = (v3Accumulator >> 23) & 1;
      uint8_t upper = (v3Accumulator >> 16) & 0xFF;
      return msb ? (uint8_t)~upper : upper;
    }
    if (ctrl & 0x40) {                                                    // pulse
      uint16_t pw = (uint16_t)(((registers[0x11] & 0x0F) << 8) | registers[0x10]);
      uint16_t phase = (v3Accumulator >> 12) & 0xFFF;
      return phase < pw ? 0xFF : 0x00;
    }
    return 0x00;
  }
  if (reg == 0x1C) return 0x00;                         // ENV3: no envelope here
  if (reg >= 0x19 && reg <= 0x1A) return registers[reg];  // paddles
  return 0x00;
}

void SID::write(uint16_t address, uint8_t value) {
  registers[address & 0x1F] = value;
  writes++;
}

uint8_t SID::tick(uint32_t /*frequency*/) {
  // Voice 3's phase, for OSC3
  uint16_t freq = (uint16_t)((registers[0x0F] << 8) | registers[0x0E]);
  uint32_t prev = v3Accumulator;
  v3Accumulator = (v3Accumulator + freq) & 0xFFFFFF;
  // The noise register steps on bit 19 going high
  if (!(prev & 0x080000) && (v3Accumulator & 0x080000)) {
    uint32_t bit0 = v3NoiseShift & 1;
    uint32_t bit1 = (v3NoiseShift >> 2) & 1;
    v3NoiseShift = (v3NoiseShift >> 1) | ((bit0 ^ bit1) << 22);
  }
  return 0x00;
}

void SID::reset(bool /*powerOn*/) {
  memset(registers, 0, sizeof(registers));
  v3Accumulator = 0;
  v3NoiseShift = 0x7FFFF8;
}
