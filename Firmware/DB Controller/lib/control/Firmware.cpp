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
  Machine &m = commands.machine;
  m.service();
  commands.service();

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

  // The menu and the agent: a byte at a time while each is ready for one.
  int32_t got;
  while (menu.ready() && (got = hal_port_read(HAL_PORT_MENU, bytes, 1)) > 0) menu.feed(bytes[0]);
  menu.service();
  while (agent.ready() && (got = hal_port_read(HAL_PORT_AGENT, bytes, 1)) > 0) agent.feed(bytes[0]);
  agent.service();

  menuOut.flush();
  agentOut.flush();
#ifdef DBC_NET
  net.pass();   // last of all
#endif
}
