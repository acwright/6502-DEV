#include "Firmware.h"

#include "../hal/hal.h"

void Firmware::begin(uint32_t unixSeconds, uint16_t netPort) {
#ifdef DBC_NET
  net.begin(netPort);
#else
  (void)netPort;
#endif
  commands.begin(unixSeconds);
  menu.begin();
  menuOut.flush();
}

void Firmware::pass() {
  const uint32_t began = hal_micros();
  hal_poll();
  Machine &m = commands.machine;
  DBC_STAGE(4);
  m.service();
  DBC_STAGE(5);
  commands.service();
  DBC_STAGE(6);

  // The console: typed bytes to the Serial Card, as many as its ring has room
  // for; what it sent, to the port, as much as the port takes. A port that
  // takes nothing holds the Serial Card up, as a terminal's CTS would.
  uint8_t bytes[64];
  uint32_t room = SC_RING_SIZE - m.serialIn.count();
  if (room > sizeof(bytes)) room = sizeof(bytes);
  if (room) {
    const int32_t got = hal_port_read(HAL_PORT_CONSOLE, bytes, room);
    for (int32_t i = 0; i < got; i++) m.serialIn.push(bytes[i]);
  }
  if (consoleCount == 0) {
    consoleHead = 0;
    uint8_t b;
    while (consoleCount < sizeof(console) && m.serialOut.pop(b)) console[consoleCount++] = b;
  }
  if (consoleCount) {
    const int32_t took = hal_port_write(HAL_PORT_CONSOLE, console + consoleHead, consoleCount);
    if (took > 0) {
      consoleHead = (uint16_t)(consoleHead + took);
      consoleCount = (uint16_t)(consoleCount - took);
    }
  }

  // The board's buttons, as the menu's keys: Run/Stop, Step, the clock
  // slower (round from 1 Hz to 1 MHz), Reset.
  DBC_STAGE(7);
  const uint8_t pressed = hal_buttons();
  if (pressed & HAL_BUTTON_RUN) menu.button('r');
  if (pressed & HAL_BUTTON_STEP) menu.button('s');
  if (pressed & HAL_BUTTON_CLOCK) menu.button('-');
  if (pressed & HAL_BUTTON_RESET) menu.button('t');

  // The USB keyboard and joysticks, to the GPIO Card.
  DBC_STAGE(8);
  uint8_t kind, value;
  while (!m.events.full() && hal_input_next(&kind, &value)) m.events.push({kind, value});

  // The menu and the agent: a byte at a time while each is ready for one.
  int32_t got;
  DBC_STAGE(9);
  while (menu.ready() && (got = hal_port_read(HAL_PORT_MENU, bytes, 1)) > 0) menu.feed(bytes[0]);
  menu.service();
  DBC_STAGE(10);
  while (agent.ready() && (got = hal_port_read(HAL_PORT_AGENT, bytes, 1)) > 0) agent.feed(bytes[0]);
  agent.service();

  DBC_STAGE(11);
  menuOut.flush();
  agentOut.flush();
  DBC_STAGE(12);
#ifdef DBC_NET
  net.pass();   // last of all
#endif
  commands.notePass(hal_micros() - began);
  DBC_STAGE(13);   // between passes: yield() and the Teensy core's own work
}
