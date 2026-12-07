// The DB Controller on the DEV Board's Teensy 4.1.
//
// setup(): the bus's pins first (RESB low before anything else; startup.cpp
// had it low already), then the SD card, USB host, the board's buttons, the
// machine and the firmware's command layer. The batches of cycles then run
// from the PIT's own interrupt vector, at the highest priority, each asking to
// be woken when it next needs to be; loop() is the firmware's pass: the menu,
// the console, the agent port, the stand-ins' mailboxes and the network, in
// whatever time the batches leave.
//
// Nothing here may use IntervalTimer: the batches own the PIT's shared vector.
#include <Arduino.h>

#include "../lib/bus/BusRunner.h"
#include "../lib/control/Firmware.h"
#include "../lib/hal/hal.h"
#include "../lib/hal/teensy/hal_teensy.h"
#include "../lib/machine/machine.h"

// The machine and the runner in RAM1, the tightly coupled memory the batches
// want; the firmware's command layer (its ports' buffers, the file list, the
// network's) in RAM2, as only loop() touches it.
static Machine machine;
static BusRunner runner(machine);
DMAMEM static Firmware firmware(machine, runner);

// One batch, and the PIT set to wake the next at the time it asks for. The
// PIT counts 24 MHz: 25 CPU clocks a tick.
#ifdef DBC_BUSLOG
volatile bool dbcPitFlagLate = false;   // the diagnostic build's switch: the PIT's flag cleared at the end
#endif

FASTRUN static void batchInterrupt() {
#ifdef DBC_BUSLOG
  if (!dbcPitFlagLate) PIT_TFLG0 = 1;
#else
  PIT_TFLG0 = 1;
#endif
  const uint32_t wake = runner.batch();
#ifdef DBC_BUSLOG
  if (dbcPitFlagLate) PIT_TFLG0 = 1;
#endif
  const int32_t clocks = (int32_t)(wake - ARM_DWT_CYCCNT);
  const uint32_t ticks = clocks > 50 ? (uint32_t)clocks / 25u : 2u;
  PIT_TCTRL0 = 0;
  PIT_LDVAL0 = ticks - 1;
  PIT_TCTRL0 = PIT_TCTRL_TIE | PIT_TCTRL_TEN;
  __asm__ volatile("dsb");
}

static void say(const char *text) { hal_port_write(HAL_PORT_MENU, (const uint8_t *)text, strlen(text)); }

void setup() {
  ARM_DEMCR |= ARM_DEMCR_TRCENA;
  ARM_DWT_CTRL |= ARM_DWT_CTRL_CYCCNTENA;
  runner.begin();
  hal_teensy_buttons_begin();
  hal_teensy_sd_begin();
  hal_teensy_usb_begin();

  // The PIT's vector, with the interrupt off: firmware.begin() turns it on
  // (BusRunner::unlock), and nothing fires until the timer is started below.
  CCM_CCGR1 |= CCM_CCGR1_PIT(CCM_CCGR_ON);
  PIT_MCR = 0;
  PIT_TCTRL0 = 0;
  PIT_TFLG0 = 1;
  attachInterruptVector(IRQ_PIT, batchInterrupt);
  NVIC_SET_PRIORITY(IRQ_PIT, 0);

  if (hal_sd_present() && !hal_exists("/" ST_STORAGE_FILE_NAME)) {
    say("Making Storage.bin on the SD card, 256 MB: about half a minute, once...\r\n");
  }
  if (!machine.begin()) say("No memory for the RAM Card!\r\n");
  firmware.begin(hal_clock_get(), 80);

  PIT_LDVAL0 = 24 * 100 - 1;   // the first batch in 100 us
  PIT_TCTRL0 = PIT_TCTRL_TIE | PIT_TCTRL_TEN;
  NVIC_ENABLE_IRQ(IRQ_PIT);
}

void loop() { firmware.pass(); }
