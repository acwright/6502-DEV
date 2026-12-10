// devsim's TMS9918A's sprites, against AC6502-EMULATOR's TMS9918A model.
//
// The emulator's goldens have no sprite on screen, so these random scenes stand
// in: random VRAM, registers in every mode but text, and sprite tables with
// every size and magnification, early-clocked sprites, more than four on a
// line, collisions and wrap. make-sprite-references.mjs builds the same scenes
// from the same seeds, draws them with the emulator's model, and keeps a CRC-32
// of each frame and the sprite status in sprite-references.h.
#include <stdio.h>
#include <string.h>

#include "../../devsim/cards/TMS9918A.h"
#include "sprite-references.h"

static uint32_t state;
static uint32_t next() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; }

static uint32_t crc32(const uint8_t *bytes, size_t n) {
  uint32_t crc = 0xFFFFFFFFu;
  while (n--) {
    crc ^= *bytes++;
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1)));
  }
  return ~crc;
}

int main() {
  int failures = 0, scenes = 0;
  static TMS9918A card;
  for (const SpriteReference &ref : SPRITE_REFERENCES) {
    // The scene, as make-sprite-references.mjs builds it
    state = ref.seed;
    uint8_t regs[8];
    card.reset(true);
    for (int i = 0; i < TMS_VRAM_SIZE; i++) card.vram[i] = (uint8_t)next();
    uint32_t modeKind = next() % 3;
    regs[0] = modeKind == 1 ? 0x02 : 0x00;
    regs[1] = (uint8_t)(0x40 | (modeKind == 2 ? 0x08 : 0) | (next() & 0x03));
    for (int r = 2; r < 8; r++) regs[r] = (uint8_t)next();
    uint32_t sat = (uint32_t)(regs[5] & 0x7F) << 7;
    uint32_t end = next() % 40;
    for (uint32_t i = 0; i < 32; i++) {
      uint32_t a = (sat + i * 4) & 0x3FFF;
      uint32_t kind = next() % 8;
      uint32_t y = kind == 0 ? 0xE1 + (next() % 31) : (kind < 4 ? 40 + (next() % 8) : next() % 192);
      if (y == 0xD0) y = 0xD1;
      card.vram[a] = i == end ? 0xD0 : (uint8_t)y;
      card.vram[(a + 1) & 0x3FFF] = (uint8_t)next();
      card.vram[(a + 2) & 0x3FFF] = (uint8_t)next();
      card.vram[(a + 3) & 0x3FFF] = (uint8_t)(next() & 0x8F);
    }
    for (int r = 0; r < 8; r++) card.setRegister((uint8_t)r, regs[r]);
    card.renderFrame();

    uint32_t crc = crc32(card.frame(), TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT);
    uint8_t status = card.status & 0x7F;
    scenes++;
    if (crc != ref.crc || status != ref.status) {
      failures++;
      printf("  FAIL  scene %08x: frame %08x, status %02x; the model's %08x, %02x\n", ref.seed, crc, status, ref.crc, ref.status);
    }
  }
  printf("sprites: %d scenes, %d failures\n", scenes, failures);
  return failures ? 1 : 0;
}
