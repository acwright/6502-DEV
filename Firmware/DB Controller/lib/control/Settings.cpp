#include "Settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../hal/hal.h"

static void trim(char *s) {
  char *start = s;
  while (*start && isspace((unsigned char)*start)) start++;
  memmove(s, start, strlen(start) + 1);
  size_t n = strlen(s);
  while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
}

void Settings::parse(const char *text) {
  char line[160];
  while (*text) {
    size_t n = strcspn(text, "\r\n");
    if (n >= sizeof(line)) n = sizeof(line) - 1;
    memcpy(line, text, n);
    line[n] = 0;
    text += strcspn(text, "\r\n");
    while (*text == '\r' || *text == '\n') text++;

    char *eq = strchr(line, '=');
    if (line[0] == '#' || eq == NULL) continue;
    *eq = 0;
    char *key = line, *value = eq + 1;
    trim(key);
    trim(value);

    if (!strcasecmp(key, "ROM image")) {
      if (*value && strlen(value) < sizeof(romImage) && !strchr(value, '/')) strcpy(romImage, value);
    } else if (!strcasecmp(key, "Clock")) {
      const uint32_t hz = (uint32_t)strtoul(value, NULL, 10);
      if (frequencyIndex(hz) >= 0) frequency = hz;
    } else if (!strcasecmp(key, "Run at power-on")) {
      if (!strcasecmp(value, "yes")) runAtPowerOn = true;
      if (!strcasecmp(value, "no")) runAtPowerOn = false;
    } else if (!strcasecmp(key, "Network")) {
      if (!strcasecmp(value, "on")) network = true;
      if (!strcasecmp(value, "off")) network = false;
    } else {
      for (int s = 0; s < SWITCHES; s++) {
        if (strcasecmp(key, SWITCH_NAME[s])) continue;
        if (!strcasecmp(value, "internal")) internal[s] = true;
        if (!strcasecmp(value, "bus")) internal[s] = false;
      }
    }
  }
}

uint32_t Settings::format(char *out, uint32_t size) const {
  int n = snprintf(out, size, "# The DB Controller's settings. It rewrites this file when one changes.\n"
                              "ROM image = %s\nClock = %u\nRun at power-on = %s\nNetwork = %s\n",
                   romImage, (unsigned)frequency, runAtPowerOn ? "yes" : "no", network ? "on" : "off");
  for (int s = 0; s < SWITCHES && n > 0 && (uint32_t)n < size; s++) {
    n += snprintf(out + n, size - n, "%s = %s\n", SWITCH_NAME[s], internal[s] ? "internal" : "bus");
  }
  return n > 0 && (uint32_t)n < size ? (uint32_t)n : 0;
}

bool Settings::read() {
  hal_file_t *file = hal_open(SETTINGS_PATH, HAL_READ);
  if (file == NULL) return false;
  char text[1024];
  const int32_t got = hal_read(file, text, sizeof(text) - 1);
  hal_close(file);
  if (got < 0) return false;
  text[got] = 0;
  parse(text);
  return true;
}

bool Settings::write() const {
  char text[1024];
  const uint32_t n = format(text, sizeof(text));
  hal_file_t *file = hal_open(SETTINGS_PATH, HAL_CREATE);
  if (file == NULL) return false;
  const bool ok = n && hal_write(file, text, n) == (int32_t)n;
  hal_close(file);
  return ok;
}
