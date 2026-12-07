#ifndef _PNG_H
#define _PNG_H

#include <stdint.h>

// Writes an 8-bit RGB picture as a PNG, with the Mac's zlib. False on failure.
bool writePNG(const char *path, const uint8_t *rgb, int width, int height);

#endif
