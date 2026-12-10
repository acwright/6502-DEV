#include "TMS9918A.h"

#include <string.h>

// AC6502-EMULATOR's palette, RGB (transparent drawn as black).
static const uint8_t PALETTE[16][3] = {
  {0x00, 0x00, 0x00}, {0x00, 0x00, 0x00}, {0x21, 0xC9, 0x42}, {0x5E, 0xDC, 0x78},
  {0x54, 0x55, 0xED}, {0x7D, 0x75, 0xFC}, {0xD3, 0x52, 0x4D}, {0x43, 0xEB, 0xF6},
  {0xFD, 0x55, 0x54}, {0xFF, 0x79, 0x78}, {0xD3, 0xC1, 0x53}, {0xE5, 0xCE, 0x80},
  {0x21, 0xB0, 0x3C}, {0xC9, 0x5B, 0xBA}, {0xCC, 0xCC, 0xCC}, {0xFF, 0xFF, 0xFF},
};

static const int PIXELS_X = 256, PIXELS_Y = 192;
static const int GRAPHICS_COLS = 32, TEXT_COLS = 40, TEXT_CHAR_WIDTH = 6, TEXT_PADDING = 8;
static const int TOTAL_SCANLINES = 262, FRAMES_PER_SECOND = 60;
static const int BORDER_X = (TMS_FRAME_WIDTH - PIXELS_X) / 2, BORDER_Y = (TMS_FRAME_HEIGHT - PIXELS_Y) / 2;
static const uint8_t STATUS_INT = 0x80, STATUS_5S = 0x40, STATUS_COL = 0x20;
static const uint8_t LAST_SPRITE_YPOS = 0xD0;

TMS9918A::TMS9918A() {
  reset(true);
}

uint8_t TMS9918A::read(uint16_t address) {
  if (address & 1) {
    uint8_t value = status;
    status = 0;
    regWriteStage = 0;
    return value;
  }
  regWriteStage = 0;
  uint8_t value = readAheadBuffer;
  readAheadBuffer = v(currentAddress);
  currentAddress++;
  return value;
}

void TMS9918A::write(uint16_t address, uint8_t value) {
  if (address & 1) {
    if (regWriteStage == 0) {
      regWriteStage0Value = value;
      regWriteStage = 1;
    } else {
      if (value & 0x80) {
        registers[value & 0x07] = regWriteStage0Value;
        updateMode();
      } else {
        currentAddress = (uint16_t)(regWriteStage0Value | ((value & 0x3F) << 8));
        if ((value & 0x40) == 0) {
          readAheadBuffer = v(currentAddress);
          currentAddress++;
        }
      }
      regWriteStage = 0;
    }
  } else {
    regWriteStage = 0;
    readAheadBuffer = value;
    vram[currentAddress & (TMS_VRAM_SIZE - 1)] = value;
    currentAddress++;
  }
}

uint8_t TMS9918A::tick(uint32_t frequency) {
  const double cyclesPerScanline = (double)frequency / FRAMES_PER_SECOND / TOTAL_SCANLINES;
  cycleAccumulator += 1;
  while (cycleAccumulator >= cyclesPerScanline) {
    cycleAccumulator -= cyclesPerScanline;
    processScanline();
  }
  // INT follows the frame flag, gated by the enable in register 1
  return ((status & STATUS_INT) && (registers[1] & 0x20)) ? 0x80 : 0x00;
}

void TMS9918A::reset(bool powerOn) {
  regWriteStage0Value = 0;
  currentAddress = 0;
  regWriteStage = 0;
  status = 0;
  readAheadBuffer = 0;
  memset(registers, 0, sizeof(registers));
  cycleAccumulator = 0;
  currentScanline = 0;
  updateMode();
  // A reset leaves VRAM alone, as the chip does; a power-on clears it.
  if (powerOn) {
    memset(vram, 0, sizeof(vram));
    memset(front, 0, sizeof(front));
  }
  fillBackground();
}

void TMS9918A::setRegister(uint8_t reg, uint8_t value) {
  registers[reg & 7] = value;
  updateMode();
}

void TMS9918A::updateMode() {
  if (registers[0] & 0x02) {
    mode = TMS_GRAPHICS_II;
  } else {
    switch ((registers[1] & (0x08 | 0x10)) >> 3) {
      case 1: mode = TMS_MULTICOLOR; break;
      case 2: mode = TMS_TEXT; break;
      default: mode = TMS_GRAPHICS_I; break;
    }
  }
}

void TMS9918A::textGrid(char lines[24][41]) const {
  int cols = mode == TMS_TEXT ? TEXT_COLS : GRAPHICS_COLS;
  uint16_t base = nameTableAddr();
  for (int row = 0; row < 24; row++) {
    for (int col = 0; col < cols; col++) {
      uint8_t c = v((uint32_t)(base + row * cols + col));
      lines[row][col] = (c >= 0x20 && c < 0x7F) ? (char)c : (c == 0 ? ' ' : '.');
    }
    lines[row][cols] = 0;
  }
}

void TMS9918A::frameRGB(uint8_t *rgb) const {
  for (int i = 0; i < TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT; i++) {
    const uint8_t *c = PALETTE[front[i] & 0x0F];
    rgb[i * 3] = c[0];
    rgb[i * 3 + 1] = c[1];
    rgb[i * 3 + 2] = c[2];
  }
}

void TMS9918A::renderFrame() {
  currentScanline = 0;
  for (int i = 0; i < TOTAL_SCANLINES; i++) processScanline();
}

void TMS9918A::processScanline() {
  if (currentScanline == 0) fillBackground();
  if (currentScanline < PIXELS_Y) renderScanline(currentScanline);
  currentScanline++;
  if (currentScanline >= TOTAL_SCANLINES) {
    memcpy(front, back, sizeof(front));
    currentScanline = 0;
  }
}

void TMS9918A::renderScanline(int y) {
  if (!(registers[1] & 0x40) || y >= PIXELS_Y) {
    memset(pixels, mainBgColor(), sizeof(pixels));
  } else {
    switch (mode) {
      case TMS_GRAPHICS_I: graphicsIScanLine(y); break;
      case TMS_GRAPHICS_II: graphicsIIScanLine(y); break;
      case TMS_TEXT: textScanLine(y); break;
      case TMS_MULTICOLOR: multicolorScanLine(y); break;
    }
  }
  // The frame flag, at the end of the active display, whatever the enable
  if (y == PIXELS_Y - 1) status |= STATUS_INT;
  writeScanline(y);
}

void TMS9918A::graphicsIScanLine(int y) {
  int tileY = y >> 3, pattRow = y & 7;
  uint32_t rowNames = nameTableAddr() + tileY * GRAPHICS_COLS;
  uint32_t patternBase = patternTableAddr(), colorBase = colorTableAddr();
  for (int tileX = 0; tileX < GRAPHICS_COLS; tileX++) {
    uint8_t pattIdx = v(rowNames + tileX);
    uint8_t pattByte = v(patternBase + pattIdx * 8 + pattRow);
    uint8_t colorByte = v(colorBase + (pattIdx >> 3));
    uint8_t fg = fgColor(colorByte), bg = bgColor(colorByte);
    for (int bit = 0; bit < 8; bit++) {
      pixels[tileX * 8 + bit] = (pattByte & 0x80) ? fg : bg;
      pattByte = (uint8_t)(pattByte << 1);
    }
  }
  outputSprites(y);
}

void TMS9918A::graphicsIIScanLine(int y) {
  int tileY = y >> 3, pattRow = y & 7;
  uint32_t rowNames = nameTableAddr() + tileY * GRAPHICS_COLS;
  uint32_t nameMask = (uint32_t)(((registers[3] & 0x7F) << 3) | 0x07);
  uint32_t pageThird = (uint32_t)(((tileY & 0x18) >> 3) & (registers[4] & 0x03));
  uint32_t pageOffset = pageThird << 11;
  uint32_t patternBase = patternTableAddr() + pageOffset;
  uint32_t colorBase = colorTableAddr() + (pageOffset & (uint32_t)((registers[3] & 0x60) << 6));
  for (int tileX = 0; tileX < GRAPHICS_COLS; tileX++) {
    uint32_t pattIdx = v(rowNames + tileX) & nameMask;
    uint32_t pattRowOffset = pattIdx * 8 + pattRow;
    uint8_t pattByte = v(patternBase + pattRowOffset);
    uint8_t colorByte = v(colorBase + pattRowOffset);
    uint8_t fg = fgColor(colorByte), bg = bgColor(colorByte);
    for (int bit = 0; bit < 8; bit++) {
      pixels[tileX * 8 + bit] = ((pattByte << bit) & 0x80) ? fg : bg;
    }
  }
  outputSprites(y);
}

void TMS9918A::textScanLine(int y) {
  int tileY = y >> 3, pattRow = y & 7;
  uint32_t rowNames = nameTableAddr() + tileY * TEXT_COLS;
  uint32_t patternBase = patternTableAddr();
  uint8_t bg = mainBgColor(), fg = mainFgColor();
  for (int i = 0; i < TEXT_PADDING; i++) {
    pixels[i] = bg;
    pixels[PIXELS_X - TEXT_PADDING + i] = bg;
  }
  for (int tileX = 0; tileX < TEXT_COLS; tileX++) {
    uint8_t pattIdx = v(rowNames + tileX);
    uint8_t pattByte = v(patternBase + pattIdx * 8 + pattRow);
    for (int bit = 0; bit < TEXT_CHAR_WIDTH; bit++) {
      pixels[TEXT_PADDING + tileX * TEXT_CHAR_WIDTH + bit] = ((pattByte << bit) & 0x80) ? fg : bg;
    }
  }
  // No sprites in text mode
}

void TMS9918A::multicolorScanLine(int y) {
  int tileY = y >> 3;
  int pattRow = ((y / 4) & 1) + (tileY & 3) * 2;
  uint32_t names = nameTableAddr() + tileY * GRAPHICS_COLS;
  uint32_t patternBase = patternTableAddr();
  for (int tileX = 0; tileX < GRAPHICS_COLS; tileX++) {
    uint8_t pattIdx = v(names + tileX);
    uint8_t colorByte = v(patternBase + pattIdx * 8 + pattRow);
    uint8_t fg = fgColor(colorByte), bg = bgColor(colorByte);
    for (int i = 0; i < 4; i++) pixels[tileX * 8 + i] = fg;
    for (int i = 4; i < 8; i++) pixels[tileX * 8 + i] = bg;
  }
  outputSprites(y);
}

void TMS9918A::outputSprites(int y) {
  bool mag = (registers[1] & 0x01) != 0;
  bool sprite16 = (registers[1] & 0x02) != 0;
  int sprSize = sprite16 ? 16 : 8;
  int spriteSizePx = sprSize * (mag ? 2 : 1);
  uint32_t attrTable = spriteAttrTableAddr(), pattTable = spritePatternTableAddr();
  int spritesShown = 0;

  // Sprite flags clear at the start of a frame; the frame flag only on a read
  if (y == 0) status &= STATUS_INT;

  for (int spriteIdx = 0; spriteIdx < 32; spriteIdx++) {
    uint32_t attr = attrTable + spriteIdx * 4;
    int yPos = v(attr);

    if (yPos == LAST_SPRITE_YPOS) {
      if ((status & STATUS_5S) == 0) status |= (uint8_t)spriteIdx;
      break;
    }
    if (yPos > 0xE0) yPos -= 256;
    yPos += 1;

    int pattRow = y - yPos;
    if (mag) pattRow >>= 1;
    if (pattRow < 0 || pattRow >= sprSize) continue;

    if (spritesShown == 0) memset(rowSpriteBits, 0, sizeof(rowSpriteBits));

    uint8_t spriteColor = v(attr + 3) & 0x0F;

    spritesShown++;
    if (spritesShown > 4) {
      if ((status & STATUS_5S) == 0) status |= (uint8_t)(STATUS_5S | spriteIdx);
      break;
    }

    uint8_t pattIdx = v(attr + 2);
    uint32_t pattOffset = pattTable + pattIdx * 8 + pattRow;
    int earlyClock = (v(attr + 3) & 0x80) ? -32 : 0;
    int xPos = v(attr + 1) + earlyClock;

    uint8_t pattByte = v(pattOffset);
    int screenBit = 0, pattBit = 0;
    int endX = xPos + spriteSizePx < PIXELS_X ? xPos + spriteSizePx : PIXELS_X;

    for (int screenX = xPos; screenX < endX; screenX++, screenBit++) {
      if (screenX >= 0) {
        if (pattByte & 0x80) {
          if (spriteColor != 0 && rowSpriteBits[screenX] < 2) pixels[screenX] = spriteColor;
          if (rowSpriteBits[screenX]) status |= STATUS_COL;
          else rowSpriteBits[screenX] = (uint8_t)(spriteColor + 1);
        }
      }
      if (!mag || (screenBit & 1)) {
        pattByte = (uint8_t)(pattByte << 1);
        pattBit++;
        if (pattBit == 8 && sprite16) {
          pattBit = 0;
          pattByte = v(pattOffset + 16);
        }
      }
    }
  }
}

void TMS9918A::fillBackground() {
  memset(back, mainBgColor(), sizeof(back));
}

void TMS9918A::writeScanline(int y) {
  int row = y + BORDER_Y;
  if (row < 0 || row >= TMS_FRAME_HEIGHT) return;
  for (int x = 0; x < PIXELS_X; x++) back[row * TMS_FRAME_WIDTH + BORDER_X + x] = pixels[x] & 0x0F;
}
