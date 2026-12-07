/*
 * Settings.h: the settings kept on the SD card, /Settings.ini, read at
 * power-on and written whenever one changes. Plain text, a setting a line:
 *
 *   # The DB Controller's settings. It rewrites this file when one changes.
 *   ROM image = BIOS.bin
 *   Clock = 1000000
 *   Run at power-on = yes
 *   Network = on
 *   RAM = internal
 *   ROM = internal
 *   RAM Card = internal
 *   ...
 *
 * A line it doesn't know is left out when it next writes the file; a setting
 * that is missing or wrong keeps its default.
 */
#ifndef _SETTINGS_H
#define _SETTINGS_H

#include <stdint.h>

#include "Control.h"

#define SETTINGS_PATH "/Settings.ini"

struct Settings {
  char romImage[64] = "BIOS.bin";       // in /ROMs
  uint32_t frequency = 1000000;
  bool runAtPowerOn = true;
  bool network = true;
  bool internal[SWITCHES] = { true, true, true, true, true, true, true };

  // False if there is no file, or no SD card: the defaults stand.
  bool read();
  bool write() const;
  // The text itself, for the tests.
  void parse(const char *text);
  uint32_t format(char *out, uint32_t size) const;
};

#endif
