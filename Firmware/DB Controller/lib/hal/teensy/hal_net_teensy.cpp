// hal_net_teensy.cpp: the network half of hal.h on the Teensy 4.1, apart from
// the rest of hal_teensy.cpp so the core build's network rung (core/core.h)
// uses exactly the release's code and nothing else of it. Called from loop()
// and setup(), never from a batch.
#include <Arduino.h>

#include "../hal.h"

//
// The network: QNEthernet, its calls none that wait. In a build without the
// network, there's no hardware.
//

#ifdef DBC_NET
#include <QNEthernet.h>
using namespace qindesign::network;

static EthernetServer server;
static bool listening = false;
static EthernetClient clients[HAL_NET_CONNECTIONS];
static bool clientInUse[HAL_NET_CONNECTIONS];

bool hal_net_begin(void) {
  Ethernet.setHostname("6502");
  if (!Ethernet.begin()) return false;                  // DHCP started, not waited for
  if (Ethernet.hardwareStatus() == EthernetNoHardware) return false;
  MDNS.begin("6502");                                   // 6502.local
  MDNS.addService("_http", "_tcp", 80);
  return true;
}

void hal_net_poll(void) { Ethernet.loop(); }

uint32_t hal_net_address(void) {
  if (!Ethernet.linkState()) return 0;
  const IPAddress ip = Ethernet.localIP();
  return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3];
}

uint16_t hal_net_listen(uint16_t port) {
  if (!listening) listening = server.begin(port);
  return listening ? port : 0;
}

void hal_net_unlisten(void) {
  if (listening) server.end();
  listening = false;
}

int hal_net_accept(void) {
  if (!listening) return -1;
  int c = 0;
  while (c < HAL_NET_CONNECTIONS && clientInUse[c]) c++;
  if (c == HAL_NET_CONNECTIONS) return -1;
  EthernetClient client = server.accept();
  if (!client) return -1;
  clients[c] = client;
  clientInUse[c] = true;
  return c;
}

static bool valid(int c) { return c >= 0 && c < HAL_NET_CONNECTIONS && clientInUse[c]; }

int32_t hal_net_read(int c, uint8_t *buffer, uint32_t length) {
  if (!valid(c)) return -1;
  const int ready = clients[c].available();
  if (ready <= 0) return clients[c].connected() ? 0 : -1;
  const int n = clients[c].read(buffer, (size_t)ready < length ? (size_t)ready : length);
  return n < 0 ? -1 : n;
}

int32_t hal_net_write(int c, const uint8_t *buffer, uint32_t length) {
  if (!valid(c)) return -1;
  if (!clients[c].connected()) return -1;
  const int room = clients[c].availableForWrite();
  if (room <= 0) return 0;
  const size_t n = clients[c].write(buffer, (size_t)room < length ? (size_t)room : length);
  clients[c].flush();
  return (int32_t)n;
}

void hal_net_shutdown(int c) {
  if (valid(c)) clients[c].closeOutput();
}

void hal_net_close(int c) {
  if (!valid(c)) return;
  clients[c].close();                                   // never stop(), which waits
  clients[c] = EthernetClient();
  clientInUse[c] = false;
}

#else

bool hal_net_begin(void) { return false; }
void hal_net_poll(void) {}
uint32_t hal_net_address(void) { return 0; }
uint16_t hal_net_listen(uint16_t) { return 0; }
void hal_net_unlisten(void) {}
int hal_net_accept(void) { return -1; }
int32_t hal_net_read(int, uint8_t *, uint32_t) { return -1; }
int32_t hal_net_write(int, const uint8_t *, uint32_t) { return -1; }
void hal_net_shutdown(int) {}
void hal_net_close(int) {}

#endif
