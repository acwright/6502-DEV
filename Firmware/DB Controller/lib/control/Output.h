/*
 * Output.h: what a port has to say, kept until the port can take it. The menu
 * and the agent write here, never to the port: loop() flushes it, as much as
 * the USB port has room for on each pass. Past 16 KB it drops what doesn't fit
 * (nobody is reading), and says so the next time it can.
 *
 * OUTPUT_KEPT is no port: what is written stays until take() takes it. The
 * network's agent answers into one, and lib/net sends it.
 */
#ifndef _OUTPUT_H
#define _OUTPUT_H

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../hal/hal.h"

#define OUTPUT_KEPT (-1)

class Output {
  public:
    explicit Output(int port) : port(port) {}

    void write(const char *s, uint32_t n) {
      for (uint32_t i = 0; i < n; i++) {
        if (count == sizeof(buffer)) { dropped++; continue; }
        buffer[(head + count) % sizeof(buffer)] = (uint8_t)s[i];
        count++;
      }
    }
    void print(const char *s) { write(s, (uint32_t)strlen(s)); }
    void line(const char *s = "") { print(s); print("\r\n"); }
    void printf(const char *format, ...) __attribute__((format(printf, 2, 3))) {
      char text[512];
      va_list args;
      va_start(args, format);
      int n = vsnprintf(text, sizeof(text), format, args);
      va_end(args);
      if (n > 0) write(text, (uint32_t)(n < (int)sizeof(text) ? n : (int)sizeof(text) - 1));
    }

    // To the port, as much as it takes.
    void flush() {
      while (count && port != OUTPUT_KEPT) {
        const uint32_t run = count < sizeof(buffer) - head ? count : (uint32_t)sizeof(buffer) - head;
        const int32_t took = hal_port_write(port, buffer + head, run);
        if (took <= 0) return;
        head = (head + (uint32_t)took) % sizeof(buffer);
        count -= (uint32_t)took;
      }
    }
    bool empty() const { return count == 0; }
    int portNumber() const { return port; }   // OUTPUT_KEPT for the network's
    uint32_t size() const { return count; }
    uint32_t lost() const { return dropped; }

    // Up to `most` bytes, oldest first, taken out.
    uint32_t take(uint8_t *into, uint32_t most) {
      uint32_t n = 0;
      while (n < most && count) {
        into[n++] = buffer[head];
        head = (head + 1) % sizeof(buffer);
        count--;
      }
      return n;
    }
    void clear() { head = count = dropped = 0; }

  private:
    int port;
    uint8_t buffer[16384];
    uint32_t head = 0, count = 0, dropped = 0;
};

#endif
