#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static bool chunk(FILE *f, const char *type, const uint8_t *data, uint32_t length) {
  uint8_t head[8];
  put32(head, length);
  memcpy(head + 4, type, 4);
  uint32_t crc = (uint32_t)crc32(0, head + 4, 4);
  if (length) crc = (uint32_t)crc32(crc, data, length);
  uint8_t tail[4];
  put32(tail, crc);
  return fwrite(head, 1, 8, f) == 8 && (length == 0 || fwrite(data, 1, length, f) == length) && fwrite(tail, 1, 4, f) == 4;
}

bool writePNG(const char *path, const uint8_t *rgb, int width, int height) {
  size_t rowBytes = (size_t)width * 3 + 1;
  size_t rawSize = rowBytes * (size_t)height;
  uint8_t *raw = (uint8_t *)malloc(rawSize);
  if (!raw) return false;
  for (int y = 0; y < height; y++) {
    raw[y * rowBytes] = 0;  // no filter
    memcpy(raw + y * rowBytes + 1, rgb + (size_t)y * width * 3, (size_t)width * 3);
  }
  uLongf packedSize = compressBound(rawSize);
  uint8_t *packed = (uint8_t *)malloc(packedSize);
  bool ok = packed && compress2(packed, &packedSize, raw, rawSize, 9) == Z_OK;
  free(raw);

  FILE *f = ok ? fopen(path, "wb") : nullptr;
  if (f) {
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    uint8_t ihdr[13];
    put32(ihdr, (uint32_t)width);
    put32(ihdr + 4, (uint32_t)height);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;  // 8-bit RGB
    ok = fwrite(signature, 1, 8, f) == 8 && chunk(f, "IHDR", ihdr, 13) &&
         chunk(f, "IDAT", packed, (uint32_t)packedSize) && chunk(f, "IEND", nullptr, 0);
    ok = (fclose(f) == 0) && ok;
  } else {
    ok = false;
  }
  free(packed);
  return ok;
}
