#ifndef _TMS9918A_H
#define _TMS9918A_H

#include "TestCard.h"

// The TMS9918A on the Video Card, for devsim.
//
// A port of AC6502-EMULATOR's TMS9918A.ts (itself vrEmuTms9918 by Troy Schrapel),
// drawing the same 320 x 240 frame of palette indices, so it is held to the
// same goldens (test/video/). One difference, for the chip: the frame flag is
// set at the end of every active display, and register 1's interrupt enable
// gates only the INT pin, as on a real TMS9918A and the DB Emulator's card. The
// emulator's model sets the flag only with the enable on.
#define TMS_FRAME_WIDTH  320
#define TMS_FRAME_HEIGHT 240
#define TMS_VRAM_SIZE    0x4000

enum TmsMode : uint8_t { TMS_GRAPHICS_I, TMS_GRAPHICS_II, TMS_TEXT, TMS_MULTICOLOR };

class TMS9918A : public TestCard {
  public:
    TMS9918A();

    uint8_t read(uint16_t address) override;
    void write(uint16_t address, uint8_t value) override;
    uint8_t tick(uint32_t frequency) override;
    void reset(bool powerOn) override;

    // For devsim and the tests: no side effects.
    uint8_t vram[TMS_VRAM_SIZE];
    uint8_t registers[8];
    uint8_t status = 0;
    TmsMode mode = TMS_GRAPHICS_I;
    void setRegister(uint8_t reg, uint8_t value);

    // The last whole frame, as palette indices, 320 x 240, row by row.
    const uint8_t *frame() const { return front; }
    // The frame as RGB, 3 bytes a pixel, in the emulator's palette.
    void frameRGB(uint8_t *rgb) const;
    // Draws a whole frame now, from VRAM and the registers as they stand.
    void renderFrame();
    // The name table as text, one line a row: 24 rows of 40 (text mode) or 32
    // columns. Printable ASCII as itself, anything else as '.', space as ' '.
    void textGrid(char lines[24][41]) const;

  private:
    uint16_t currentAddress = 0;
    uint8_t regWriteStage = 0;
    uint8_t regWriteStage0Value = 0;
    uint8_t readAheadBuffer = 0;
    double cycleAccumulator = 0;
    uint16_t currentScanline = 0;
    uint8_t rowSpriteBits[256];
    uint8_t pixels[256];
    uint8_t front[TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT];
    uint8_t back[TMS_FRAME_WIDTH * TMS_FRAME_HEIGHT];

    void updateMode();
    void processScanline();
    void renderScanline(int y);
    void graphicsIScanLine(int y);
    void graphicsIIScanLine(int y);
    void textScanLine(int y);
    void multicolorScanLine(int y);
    void outputSprites(int y);
    void fillBackground();
    void writeScanline(int y);

    uint16_t nameTableAddr() const { return (uint16_t)((registers[2] & 0x0F) << 10); }
    uint16_t colorTableAddr() const { return (uint16_t)((registers[3] & (mode == TMS_GRAPHICS_II ? 0x80 : 0xFF)) << 6); }
    uint16_t patternTableAddr() const { return (uint16_t)((registers[4] & (mode == TMS_GRAPHICS_II ? 0x04 : 0x07)) << 11); }
    uint16_t spriteAttrTableAddr() const { return (uint16_t)((registers[5] & 0x7F) << 7); }
    uint16_t spritePatternTableAddr() const { return (uint16_t)((registers[6] & 0x07) << 11); }
    uint8_t mainBgColor() const { return registers[7] & 0x0F; }
    uint8_t mainFgColor() const { uint8_t c = registers[7] >> 4; return c == 0 ? mainBgColor() : c; }
    uint8_t fgColor(uint8_t colorByte) const { uint8_t c = colorByte >> 4; return c == 0 ? mainBgColor() : c; }
    uint8_t bgColor(uint8_t colorByte) const { uint8_t c = colorByte & 0x0F; return c == 0 ? mainBgColor() : c; }
    uint8_t v(uint32_t address) const { return vram[address & (TMS_VRAM_SIZE - 1)]; }
};

#endif
