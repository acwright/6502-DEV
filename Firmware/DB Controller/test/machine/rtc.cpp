// The RTC Card stand-in keeps the clock chip's time: it counts the chip's
// seconds, not CPU cycles, and a time the 6502 sets is written to the chip.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "../../lib/machine/machine.h"
#include "../../lib/hal/hal.h"
#include "../../lib/hal/mac/hal_mac.h"

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("  FAIL  " __VA_ARGS__); printf("\n"); } } while (0)

// 2025-12-06 05:46:40 UTC, a Saturday
static const uint32_t T = 1764999999u + 1u;

static RTCCard *rtc;
static Machine *m;

static uint8_t bcd(uint8_t v) { return (uint8_t)((v / 10) << 4 | (v % 10)); }

// loop() once, then enough cycles for the card's transfer to the user registers.
static void pass(uint32_t frequency = 1000000) {
  m->service();
  for (int i = 0; i < 400; i++) rtc->tick(frequency);
}

int main() {
  char sd[] = "/tmp/devcontroller-rtc-XXXXXX";
  if (!mkdtemp(sd)) return 1;
  hal_mac_set_sd(sd);
  hal_mac_fix_clock(T);

  m = new Machine();
  m->begin();
  m->powerOn(hal_clock_get());
  rtc = &m->rtc;
  rtc->write(0x0F, 0x80);  // TE: the user registers follow the time
  pass();

  CHECK(rtc->read(0x00) == bcd(40) && rtc->read(0x01) == bcd(46) && rtc->read(0x02) == bcd(5),
        "power-on time is the chip's: %02X:%02X:%02X", rtc->read(2), rtc->read(1), rtc->read(0));
  CHECK(rtc->read(0x04) == bcd(6) && (rtc->read(0x05) & 0x1F) == bcd(12) && rtc->read(0x06) == bcd(25) && rtc->read(0x07) == bcd(20),
        "power-on date is the chip's");
  CHECK((rtc->read(0x03) & 7) == 7, "Saturday is day 7 (1 is Sunday)");

  // Seconds come from the chip, not from cycles: a million cycles with the chip
  // still is no time at all, and the chip moving five seconds is five seconds.
  for (int i = 0; i < 1000000; i++) rtc->tick(1000000);
  pass();
  CHECK(rtc->read(0x00) == bcd(40), "a million cycles with the chip still moved the time");
  hal_mac_advance_clock(5);
  pass();
  CHECK(rtc->read(0x00) == bcd(45), "the chip moved 5 s, the card %02X", rtc->read(0));

  // At 1 Hz the card is still right, as a DS1511 on its own crystal would be.
  hal_mac_advance_clock(10);
  pass(1);
  CHECK(rtc->read(0x00) == bcd(55), "at 1 Hz the card follows the chip: %02X", rtc->read(0));

  // The oscillator stopped (EOSC, bit 7 of the month register, set: it is
  // active low): the chip's seconds are lost, and starting again carries on
  // from where it stopped.
  rtc->write(0x05, (uint8_t)(0x80 | bcd(12)));
  pass();
  hal_mac_advance_clock(20);
  pass();
  CHECK(rtc->read(0x00) == bcd(55), "stopped, the card kept counting: %02X", rtc->read(0));
  rtc->write(0x05, bcd(12));
  pass();
  hal_mac_advance_clock(1);
  pass();
  CHECK(rtc->read(0x00) == bcd(56), "started again, one second on: %02X", rtc->read(0));
  rtc->write(0x05, (uint8_t)(0x80 | bcd(12)));
  pass();
  hal_mac_advance_clock(7200);
  pass();
  rtc->write(0x05, bcd(12));
  pass();
  CHECK(rtc->read(0x00) == bcd(56) && rtc->read(0x02) == bcd(5), "stopped through a two-hour jump, it kept its own time: %02X:%02X", rtc->read(2), rtc->read(0));

  // The 6502 sets 2026-12-06 12:34:56. The chip gets it, and a power-off keeps it.
  rtc->write(0x0F, 0x00);  // TE off while the registers are written
  rtc->write(0x07, bcd(20));
  rtc->write(0x06, bcd(26));
  rtc->write(0x05, bcd(12));
  rtc->write(0x04, bcd(6));
  rtc->write(0x02, bcd(12));
  rtc->write(0x01, bcd(34));
  rtc->write(0x00, bcd(56));
  rtc->write(0x0F, 0x80);  // TE on: the time goes in
  pass();
  pass();
  uint32_t set = 1796560496u;  // 2026-12-06 12:34:56 UTC
  CHECK(hal_clock_get() == set, "the chip was set to %u, not %u", hal_clock_get(), set);
  CHECK(rtc->read(0x02) == bcd(12) && rtc->read(0x01) == bcd(34), "the card shows the time it was set to");
  hal_mac_advance_clock(3);
  pass();
  CHECK(rtc->read(0x00) == bcd(59), "and counts on from it: %02X", rtc->read(0));

  rtc->write(0x10, 0x42);
  rtc->write(0x13, 0x99);  // a byte of the battery-backed RAM
  m->powerOn(hal_clock_get());
  rtc->write(0x0F, 0x80);
  pass();
  CHECK(rtc->read(0x02) == bcd(12) && rtc->read(0x01) == bcd(34) && rtc->read(0x00) == bcd(59),
        "after a power-off the chip still has the 6502's time: %02X:%02X:%02X", rtc->read(2), rtc->read(1), rtc->read(0));

  // A jump of more than an hour (an upload sets the chip) loads the chip's
  // time, and the RAM and the control registers stay.
  rtc->write(0x10, 0x42);
  rtc->write(0x13, 0x77);
  hal_mac_advance_clock(86400);
  pass();
  CHECK(rtc->read(0x04) == bcd(7), "a day's jump: the date is the chip's: %02X", rtc->read(4));
  rtc->write(0x10, 0x42);
  CHECK(rtc->read(0x13) == 0x77, "a jump keeps the RAM");
  CHECK(rtc->read(0x0F) == 0x80, "a jump keeps the control registers");

  // A BIOS start, three times, as BIOS 1.8's ProbeRTC does at every reset:
  // TE off, the month register written with E32K set and EOSC clear (the
  // oscillator running), TE on, which commits the user registers. They hold
  // the time now, so the chip keeps counting (found on the bench, 2026-12-08: with EOSC
  // read the other way round, each start set the chip back to one moment).
  for (int start = 0; start < 3; start++) {
    hal_mac_advance_clock(30);
    pass();
    const uint32_t before = hal_clock_get();
    m->reset();
    rtc->write(0x0F, (uint8_t)(rtc->read(0x0F) & ~0x80));
    rtc->write(0x05, (uint8_t)((rtc->read(0x05) & 0x1F) | 0x40));
    rtc->write(0x0F, (uint8_t)(rtc->read(0x0F) | 0x80));
    pass();
    pass();
    CHECK(hal_clock_get() == before, "BIOS start %d: the chip went from %u to %u", start + 1, before, hal_clock_get());
    hal_mac_advance_clock(5);
    pass();
    CHECK(rtc->read(0x00) == bcd((uint8_t)((before + 5) % 60)), "BIOS start %d: the card counts on: %02X, not %02X", start + 1,
          rtc->read(0x00), bcd((uint8_t)((before + 5) % 60)));
  }

  delete m;
  char rm[300];
  snprintf(rm, sizeof(rm), "rm -rf '%s'", sd);
  if (system(rm) != 0) printf("couldn't remove %s\n", sd);
  printf("rtc: %d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
