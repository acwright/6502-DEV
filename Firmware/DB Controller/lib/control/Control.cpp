#include "Control.h"

#include <stdio.h>
#include <string.h>

const char *cmdWord(CmdStatus status) {
  static const char *const words[] = { "ok", "running", "no-sd", "not-found", "bad", "no-cart", "nothing-to-save",
                                       "failed", "cart", "upload", "busy", "no-network", "no-address" };
  return status <= CMD_NO_ADDRESS ? words[status] : "bad";
}

const char *cmdSentence(CmdStatus status) {
  static const char *const sentences[] = {
    "Done.",
    "Stop the clock first.",
    "SD card not found.",
    "No such file.",
    "Not understood.",
    "No cart loaded.",
    "The cart has written nothing to save.",
    "The SD card couldn't read or write it.",
    "The cart wouldn't load.",
    "The upload went wrong.",
    "Still busy with the last one.",
    "This build has no network.",
    "The network is off, or has no address yet.",
  };
  return status <= CMD_NO_ADDRESS ? sentences[status] : "Not understood.";
}

const uint32_t FREQUENCY[FREQUENCIES] = {
  1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000, 500000, 1000000,
};

int frequencyIndex(uint32_t hertz) {
  for (int i = 0; i < FREQUENCIES; i++) if (FREQUENCY[i] == hertz) return i;
  return -1;
}

const char *frequencyLabel(uint32_t hertz, char *buffer, unsigned size) {
  if (hertz >= 1000000 && hertz % 1000000 == 0) snprintf(buffer, size, "%u MHz", (unsigned)(hertz / 1000000));
  else if (hertz >= 1000 && hertz % 1000 == 0) snprintf(buffer, size, "%u kHz", (unsigned)(hertz / 1000));
  else snprintf(buffer, size, "%u Hz", (unsigned)hertz);
  return buffer;
}

const char *const SWITCH_WORD[SWITCHES] = { "ram", "rom", "ramcard", "rtc", "storage", "serial", "gpio" };
const char *const SWITCH_NAME[SWITCHES] = { "RAM", "ROM", "RAM Card", "RTC Card", "Storage Card", "Serial Card", "GPIO Card" };

int switchFromWord(const char *word) {
  for (int i = 0; i < SWITCHES; i++) if (!strcmp(word, SWITCH_WORD[i])) return i;
  return -1;
}

const char *const FOLDER_PATH[FOLDERS] = { "/ROMs", "/Carts", "/Programs" };

const char *addressText(uint32_t address, char *buffer, unsigned size) {
  snprintf(buffer, size, "%u.%u.%u.%u", (unsigned)(address >> 24), (unsigned)(address >> 16 & 0xFF),
           (unsigned)(address >> 8 & 0xFF), (unsigned)(address & 0xFF));
  return buffer;
}
