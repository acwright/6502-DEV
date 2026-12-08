// hal_teensy.cpp: hal.h on the Teensy 4.1, but for the SD card (hal_sd_teensy.cpp),
// USB host (hal_usbhost_teensy.cpp) and the network (hal_net_teensy.cpp). With
// those, startup.cpp and src/main.cpp, the only files of the firmware's that
// include Arduino's headers or a library's. Called from loop() and setup(), never
// from a batch.
#include <Arduino.h>
#include <malloc.h>
#include <string.h>

#include "../hal.h"
#include "hal_teensy.h"
#include "psram.h"

extern "C" {
  extern uint8_t external_psram_size;   // MB, set by the core or psram.cpp
  void *extmem_malloc(size_t size);
  void extmem_free(void *ptr);
}

//
// The three USB serial ports. Reads take what has come; writes take what the
// port has room for, and nothing waits. What the computer hasn't read waits on
// the Teensy, as on any USB serial port: a port that takes nothing holds the
// Serial Card up, as CTS would, and the menu's and the agent's words wait in
// their 16 KB (Output.h). Only with USB not set up at all is anything dropped.
//

int32_t hal_port_read(int port, uint8_t *buffer, uint32_t length) {
  switch (port) {
    case HAL_PORT_MENU: return usb_serial_read(buffer, length);
    case HAL_PORT_CONSOLE: return usb_serial2_read(buffer, length);
    case HAL_PORT_AGENT: return usb_serial3_read(buffer, length);
    default: return 0;
  }
}

static uint32_t agentWrittenAt = 0;
static bool agentUnflushed = false;

int32_t hal_port_write(int port, const uint8_t *buffer, uint32_t length) {
  if (!usb_configuration) return (int32_t)length;
  int room;
  switch (port) {
    case HAL_PORT_MENU: room = usb_serial_write_buffer_free(); break;
    case HAL_PORT_CONSOLE: room = usb_serial2_write_buffer_free(); break;
    case HAL_PORT_AGENT: room = usb_serial3_write_buffer_free(); break;
    default: return (int32_t)length;
  }
  if (room <= 0) return 0;
  if ((uint32_t)room < length) length = (uint32_t)room;
  // The second and third ports' writes, unlike the first's, don't hold off
  // their own flush timer (usb_serial_write sets tx_noautoflush; the others
  // never do). If it fires between a write's copy and its count, which it can
  // from USB's interrupt (port 2) or QuadTimer 1's (port 3), the count wraps
  // and the next write lands about 62 KB below the port's buffer, in RAM2.
  // So each write holds that interrupt off; the room was checked, so the write
  // never waits inside.
  int32_t took;
  switch (port) {
    case HAL_PORT_MENU: return usb_serial_write(buffer, length);
    case HAL_PORT_CONSOLE: {
      const bool on = NVIC_IS_ENABLED(IRQ_USB1);
      NVIC_DISABLE_IRQ(IRQ_USB1);
      took = usb_serial2_write(buffer, length);
      if (on) NVIC_ENABLE_IRQ(IRQ_USB1);
      return took;
    }
    default: {
      agentWrittenAt = micros();
      agentUnflushed = true;
      const bool on = NVIC_IS_ENABLED(IRQ_QTIMER1);
      NVIC_DISABLE_IRQ(IRQ_QTIMER1);
      took = usb_serial3_write(buffer, length);
      if (on) NVIC_ENABLE_IRQ(IRQ_QTIMER1);
      return took;
    }
  }
}

// The core sends a part-filled packet from a timer: for the third port it
// borrows QuadTimer 1, whose interrupt never came here, so an answer waited
// for the next to push it out. loop() sends it instead, 250 us after the
// last write to the port.
static void flushAgentPort() {
  if (agentUnflushed && micros() - agentWrittenAt >= 250) {
    agentUnflushed = false;
    usb_serial3_flush_output();
  }
}

//
// The clock chip, PSRAM, the time and the clocks.
//

uint32_t hal_clock_get(void) { return (uint32_t)rtc_get(); }
void hal_clock_set(uint32_t unix_seconds) { rtc_set(unix_seconds); }

uint32_t hal_psram_size(void) { return (uint32_t)external_psram_size << 20; }
void hal_psram_pads(uint8_t mb[2]) { mb[0] = psramMb[0]; mb[1] = psramMb[1]; }
#ifdef DBC_PSRAM_DIAG
uint32_t dbcPsramFirstAlloc = 0;   // where the first PSRAM allocation landed
void *hal_psram_alloc(uint32_t size) {
  void *p = external_psram_size ? extmem_malloc(size) : nullptr;
  if (!dbcPsramFirstAlloc) dbcPsramFirstAlloc = (uint32_t)p;
  return p;
}
#else
void *hal_psram_alloc(uint32_t size) { return external_psram_size ? extmem_malloc(size) : nullptr; }
#endif
void hal_psram_free(void *memory) { if (memory) extmem_free(memory); }

uint32_t hal_heap_used(void) { return (uint32_t)mallinfo().uordblks; }

#ifdef DBC_PSRAM_DIAG
// Diagnostic (Q12): what Agent::psramDiag() prints.
#ifdef PSRAM_UNSEALED
const char *dbcPsramMode = "unsealed";
#else
const char *dbcPsramMode = "sealed";
#endif
uint32_t dbcPsramDiag(uint32_t w[16]) {
  __disable_irq();
  SCB_MPU_RNR = 9;
  w[14] = SCB_MPU_RBAR;
  w[15] = SCB_MPU_RASR;
  __enable_irq();
  w[0] = external_psram_size;
  w[1] = psramMb[0] | (uint32_t)psramMb[1] << 8;   // MB on the smaller pads, the larger
  w[2] = dbcPsramFirstAlloc;
  w[3] = FLEXSPI2_FLSHA1CR0;
  w[4] = FLEXSPI2_FLSHA2CR0;
  w[5] = FLEXSPI2_FLSHB1CR0;
  w[6] = FLEXSPI2_FLSHB2CR0;
  w[7] = FLEXSPI2_MCR0;
  w[8] = FLEXSPI2_MCR1;
  w[9] = FLEXSPI2_AHBCR;
  w[10] = FLEXSPI2_STS0;
  w[11] = FLEXSPI2_STS1;
  w[12] = FLEXSPI2_STS2;
  w[13] = FLEXSPI2_INTR;
  return 16;
}
// The core's fault record (startup.c's unused_interrupt_vector) if its CRC
// holds: len, ipsr, cfsr, hfsr, mmfar, bfar, ret, xpsr, temp, time, crc.
uint32_t dbcCrashRecord(uint32_t w[16]) {
  const arm_fault_info_struct *info = (const arm_fault_info_struct *)0x2027FF80u;
  const uint32_t words = sizeof(*info) / 4;
  if (info->len != words) return 0;
  const uint32_t *p = (const uint32_t *)info;
  uint32_t crc = 0xFFFFFFFF;
  for (uint32_t i = 0; i + 1 < words; i++) {
    crc ^= p[i];
    for (int k = 0; k < 32; k++) crc = (crc >> 1) ^ (crc & 1) * 0xEDB88320;
  }
  if (crc != info->crc) return 0;
  for (uint32_t i = 0; i < words; i++) w[i] = p[i];
  return words;
}
#endif

uint32_t hal_millis(void) { return millis(); }
uint32_t hal_micros(void) { return micros(); }
uint32_t hal_cpu_hz(void) { return F_CPU_ACTUAL; }
uint32_t hal_bus_hz(void) { return F_BUS_ACTUAL; }


#ifdef DBC_BUSLOG
extern volatile uint8_t dbcStage;
#define HAL_STAGE(n) (dbcStage = (n))
#else
#define HAL_STAGE(n) ((void)0)
#endif

#ifdef DBC_BUSLOG
volatile bool dbcUsbHostOff = false;   // the diagnostic build's switch: no USB host work in loop()
#endif

void hal_poll(void) {
  HAL_STAGE(1);
  flushAgentPort();
#ifdef DBC_BUSLOG
  if (dbcUsbHostOff) return;
#endif
  HAL_STAGE(2);
  hal_teensy_usb_task();
  HAL_STAGE(3);
  hal_teensy_usb_joystick();
}

//
// The DEV Board's buttons (Rev 1.0 and 1.1): pressed is low, with the pads'
// pull-ups. A press counts once it has held 20 ms.
//

static const uint8_t BUTTON_PIN[4] = { 20, 21, 22, 23 };   // Run/Stop, Step, Clock, Reset
static uint8_t buttonStable = 0, buttonSeen = 0;
static uint32_t buttonSince = 0;

void hal_teensy_buttons_begin() {
  for (uint8_t pin : BUTTON_PIN) pinMode(pin, INPUT_PULLUP);
}

uint8_t hal_buttons(void) {
  uint8_t now = 0;
  for (int i = 0; i < 4; i++) {
    if (!digitalReadFast(BUTTON_PIN[i])) now |= (uint8_t)(1u << i);
  }
  if (now != buttonSeen) {
    buttonSeen = now;
    buttonSince = millis();
    return 0;
  }
  if (now == buttonStable || millis() - buttonSince < 20) return 0;
  const uint8_t pressed = (uint8_t)(now & ~buttonStable);
  buttonStable = now;
  return pressed;
}
