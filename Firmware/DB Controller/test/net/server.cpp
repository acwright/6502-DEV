// The network's server (lib/net/NetServer), on the Mac: the firmware's loop()
// with the network built in, the machine running on the pins and the model of
// the board, and clients on real sockets on 127.0.0.1. Every way a request can
// go: answered, refused, too slow, cut off, reset, sent twice in one, dripped a
// byte at a time; the network turned off and on from each port; the address
// late; and no connection left open at the end.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "../../devsim/board/DevBoard.h"
#include "../../lib/control/Firmware.h"
#include "../../lib/hal/mac/hal_mac.h"
#include "../../lib/net/page.h"

static long failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static std::string sd;
static std::string portIn[HAL_PORTS], portOut[HAL_PORTS];
static int32_t hookRead(int p, uint8_t *b, uint32_t n) {
  uint32_t k = 0;
  while (k < n && !portIn[p].empty()) { b[k++] = (uint8_t)portIn[p][0]; portIn[p].erase(0, 1); }
  return (int32_t)k;
}
static int32_t hookWrite(int p, uint8_t *b, uint32_t n) { portOut[p].append((const char *)b, n); return (int32_t)n; }

static void writeFile(const char *path, const void *data, size_t n) {
  FILE *f = fopen((sd + path).c_str(), "wb");
  fwrite(data, 1, n, f);
  fclose(f);
}
static std::string readFile(const char *path) {
  std::string out;
  FILE *f = fopen((sd + path).c_str(), "rb");
  if (!f) return "<none>";
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
  fclose(f);
  return out;
}

// A fresh SD card: a ROM that loops at $A000, and the settings given.
static void freshCard(const char *settings = nullptr) {
  char tmpl[] = "/tmp/dbc-net-XXXXXX";
  sd = mkdtemp(tmpl);
  system(("mkdir -p '" + sd + "/ROMs' '" + sd + "/Carts' '" + sd + "/Programs'").c_str());
  static uint8_t rom[0x8000];
  memset(rom, 0xEA, sizeof(rom));
  rom[0x2000] = 0x4C; rom[0x2001] = 0x00; rom[0x2002] = 0xA0;   // $A000: JMP $A000
  rom[0x7FFC] = 0x00; rom[0x7FFD] = 0xA0;
  writeFile("/ROMs/BIOS.bin", rom, sizeof(rom));
  if (settings) writeFile("/Settings.ini", settings, strlen(settings));
  hal_mac_set_sd(sd.c_str());
}

static uint32_t now() { return hal_millis(); }

struct Rig {
  DevBoard board;
  Machine *m;
  BusRunner *runner;
  Firmware *fw;
  uint32_t wake;

  explicit Rig(uint32_t netDelay = 0) {
    hal_mac_net_delay(netDelay);
    busUseHardware(&board);
    hal_mac_hook_ports(hookRead, hookWrite);
    for (auto &s : portIn) s.clear();
    for (auto &s : portOut) s.clear();
    m = new Machine();
    m->begin();
    runner = new BusRunner(*m);
    runner->begin();
    fw = new Firmware(*m, *runner);
    fw->begin(1767225600, 0);   // any free port
    fw->net.requestMs = 300;
    fw->net.writeMs = 300;
    fw->net.lingerMs = 200;
    board.powerOn();
    wake = busNow();
  }
  ~Rig() {
    // Nothing may be left open: the last connection closes within lingerMs.
    const uint32_t t = now();
    while (hal_mac_net_open() && now() - t < 1000) step();
    CHECK(hal_mac_net_open() == 0, "%d connections left open", hal_mac_net_open());
    hal_net_unlisten();
    delete fw; delete runner; delete m;
  }

  // One pass of loop(), with batches before it.
  void step() {
    for (int k = 0; k < 4; k++) { board.wakeAt(wake); wake = runner->batch(); }
    fw->pass();
  }
  // Passes until `done` or `ms` have gone.
  template <typename F> bool until(F done, uint32_t ms = 2000) {
    const uint32_t t = now();
    while (!done()) {
      if (now() - t > ms) return false;
      step();
    }
    return true;
  }
  uint16_t port() { until([&] { return fw->net.state.listening; }); return fw->net.state.port; }
  std::string agent(const std::string &line) {
    portOut[HAL_PORT_AGENT].clear();
    portIn[HAL_PORT_AGENT] = line + "\n";
    until([&] { return !portOut[HAL_PORT_AGENT].empty() && portOut[HAL_PORT_AGENT].back() == '\n'; });
    return portOut[HAL_PORT_AGENT];
  }
  std::string menu(const std::string &keys) {
    portOut[HAL_PORT_MENU].clear();
    portIn[HAL_PORT_MENU] = keys;
    for (int i = 0; i < 50; i++) step();
    return portOut[HAL_PORT_MENU];
  }
};

// A client on a socket of its own, never blocking the test.
struct Client {
  int fd = -1;
  std::string got;
  bool ended = false, refused = false;

  explicit Client(uint16_t port) {
    fd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) refused = true;
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
  }
  ~Client() { if (fd >= 0) close(fd); }
  void send(const std::string &s) {
    size_t at = 0;
    while (at < s.size()) {
      ssize_t n = ::send(fd, s.data() + at, s.size() - at, 0);
      if (n > 0) at += (size_t)n;
      else if (errno != EAGAIN) return;
    }
  }
  void poll() {
    char buf[4096];
    ssize_t n;
    while ((n = recv(fd, buf, sizeof(buf), 0)) > 0) got.append(buf, (size_t)n);
    if (n == 0 || (n < 0 && errno != EAGAIN)) ended = true;
  }
  // Closed at once with a reset, as a client that crashes.
  void reset() {
    struct linger l = { 1, 0 };
    setsockopt(fd, SOL_SOCKET, SO_LINGER, &l, sizeof(l));
    close(fd);
    fd = -1;
  }
};

struct Answer {
  int status = 0;
  std::string head, body;
  bool whole = false;   // the body is as long as Content-Length said
};

static Answer parse(const std::string &text) {
  Answer a;
  const size_t end = text.find("\r\n\r\n");
  if (end == std::string::npos || sscanf(text.c_str(), "HTTP/1.1 %d", &a.status) != 1) return a;
  a.head = text.substr(0, end + 2);
  a.body = text.substr(end + 4);
  const size_t cl = a.head.find("Content-Length: ");
  a.whole = cl != std::string::npos && (size_t)atoi(a.head.c_str() + cl + 16) == a.body.size();
  return a;
}

// Sends `raw` and waits for the answer and the connection's end.
static Answer roundTrip(Rig &rig, const std::string &raw, uint32_t ms = 3000) {
  Client c(rig.port());
  c.send(raw);
  rig.until([&] { c.poll(); return c.ended; }, ms);
  return parse(c.got);
}

static std::string post(const std::string &line) {
  return "POST / HTTP/1.1\r\nHost: dev\r\nContent-Length: " + std::to_string(line.size()) + "\r\n\r\n" + line;
}

static Answer command(Rig &rig, const std::string &line) { return roundTrip(rig, post(line)); }

static bool has(const std::string &text, const char *what) { return text.find(what) != std::string::npos; }

static int openDescriptors() {
  int n = 0;
  for (int fd = 0; fd < 1024; fd++) n += fcntl(fd, F_GETFD) != -1;
  return n;
}

//
// The tests
//

static void testStartsBehind() {
  freshCard();
  Rig rig(400);
  // The machine first: running, and the network waiting for its address.
  std::string s = rig.menu("f");
  CHECK(has(s, "Network: On, waiting for an address"), "the menu's Info before the address: %s", s.c_str());
  s = rig.agent("info");
  CHECK(has(s, "\"running\":true") && has(s, "\"network\":{\"on\":true,\"listening\":false,\"address\":null"),
        "info before the address: %s", s.c_str());
  CHECK(rig.until([&] { return rig.fw->net.state.listening; }, 2000), "the network never listened");
  s = rig.menu("f");
  char line[64];
  snprintf(line, sizeof(line), "Network: http://127.0.0.1:%u/", (unsigned)rig.fw->net.state.port);
  CHECK(has(s, line) && has(s, "(N)etwork On / Off"), "the menu's Info with the address: %s", s.c_str());
}

static void testAnswers() {
  freshCard();
  Rig rig;
  Answer a = command(rig, "info");
  CHECK(a.status == 200 && a.whole && has(a.body, "{\"ok\":true,\"firmware\":\"DB Controller\"") && a.body.back() == '\n',
        "info: %d %s", a.status, a.body.c_str());
  CHECK(has(a.head, "Content-Type: application/json\r\n") && has(a.head, "Connection: close\r\n"), "the head: %s", a.head.c_str());

  // The commands that answer later, as the agent port's do.
  struct { const char *line, *answer; } cases[] = {
    { "stop", "{\"ok\":true,\"running\":false}" },
    { "tick", "{\"ok\":true,\"cycles\":[{" },
    { "step", "\"registers\":{\"pc\":" },
    { "clock 1000", "{\"ok\":true,\"frequency\":1000," },
    { "step", "\"registers\":{\"pc\":" },
    { "clock 1000000", "\"frequency\":1000000" },
    { "run", "{\"ok\":true,\"running\":true}" },
    { "step", "\"error\":\"running\"" },
    { "read $A000 3", "\"bytes\":\"4C00A0\"" },
    { "frobnicate", "{\"ok\":false,\"error\":\"bad\"" },
    { "  info  ", "\"firmware\":\"DB Controller\"" },
  };
  for (const auto &c : cases) {
    a = command(rig, c.line);
    CHECK(a.status == 200 && a.whole && has(a.body, c.answer), "\"%s\" answered %d %s", c.line, a.status, a.body.c_str());
  }
  // A command behind another port's that is still going: it waits its turn.
  // A step at 5 Hz takes a second or more.
  CHECK(has(command(rig, "stop").body, "\"running\":false") && has(command(rig, "clock 5").body, "\"frequency\":5"), "stop, 5 Hz");
  {
    // Both in the same pass of loop(): the agent port's first, so the
    // network's comes while the other is going.
    Client c(rig.port());
    c.send(post("step"));
    portOut[HAL_PORT_AGENT].clear();
    portIn[HAL_PORT_AGENT] = "step\n";
    const uint32_t t = now();
    while (now() - t < 20) { char peek; if (recv(c.fd, &peek, 1, MSG_PEEK) != 0) break; }   // the request there to be read
    rig.fw->pass();
    CHECK(!rig.fw->commands.settled(), "the agent port's step ended at once");
    rig.until([&] { c.poll(); return c.ended; });
    a = parse(c.got);
    CHECK(a.status == 200 && has(a.body, "{\"ok\":true,\"cycles\":[") && has(portOut[HAL_PORT_AGENT], "{\"ok\":true,\"cycles\":["),
          "a network step behind the agent port's: %s", a.body.c_str());
  }
  CHECK(has(command(rig, "clock 1000000").body, "1000000") && has(command(rig, "run").body, "\"running\":true"), "back to running");

  // One line end on the body is taken off; and a line the agent port counts
  // too long is still answered as it would there.
  a = roundTrip(rig, "POST / HTTP/1.1\r\nContent-Length: 6\r\n\r\ninfo\r\n");
  CHECK(a.status == 200 && has(a.body, "\"firmware\""), "a body ending in CRLF");

  // An answer longer than a pass writes: many files listed.
  for (int i = 0; i < 100; i++) {
    char name[96];
    snprintf(name, sizeof(name), "/ROMs/a-rather-long-name-for-a-rom-image-number-%03d.bin", i);
    writeFile(name, "x", 1);
  }
  a = command(rig, "list roms");
  CHECK(a.status == 200 && a.whole && a.body.size() > 5000 && has(a.body, "number-099.bin\",\"BIOS.bin\"]}\n"), "a long answer: %zu bytes",
        a.body.size());
  CHECK(rig.fw->net.state.refused == 0 && rig.fw->net.state.dropped == 0, "nothing refused or dropped yet");
}

static void testRefusals() {
  freshCard();
  Rig rig;
  struct { std::string raw; int status; const char *extra; } cases[] = {
    { "HEAD / HTTP/1.1\r\nHost: dev\r\n\r\n", 405, "Allow: GET, POST\r\n" },
    { "GET / HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 400, nullptr },
    { "GET /favicon.ico HTTP/1.1\r\n\r\n", 404, nullptr },
    { "POST /info HTTP/1.1\r\nContent-Length: 4\r\n\r\ninfo", 404, nullptr },
    { "POST / HTTP/1.1\r\n\r\n", 411, nullptr },
    { "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n4\r\ninfo\r\n0\r\n\r\n", 501, nullptr },
    { "POST / HTTP/1.1\r\nContent-Length: 5000\r\n\r\n" + std::string(5000, 'x'), 413, nullptr },
    { "POST / HTTP/2\r\n\r\n", 505, nullptr },
    { "BLAH\r\n\r\n", 400, nullptr },
    { "POST / HTTP/1.1\r\nContent-Length: 9\r\n\r\ninfo\nhelp", 400, nullptr },
    { "POST / HTTP/1.1\r\nContent-Length: 0\r\n\r\n", 400, nullptr },
    { "POST / HTTP/1.1\r\n" + std::string(5000, 'x') + "\r\n\r\n", 431, nullptr },
  };
  uint32_t refused = 0;
  for (const auto &c : cases) {
    Answer a = roundTrip(rig, c.raw);
    refused++;
    CHECK(a.status == c.status && a.whole && has(a.body, "{\"ok\":false,\"error\":\"http\",\"status\":") &&
          (c.extra == nullptr || has(a.head, c.extra)), "refused %d, not %d: %s%s", a.status, c.status, a.head.c_str(), a.body.c_str());
  }
  CHECK(rig.fw->net.state.refused == refused && rig.fw->net.state.answered == refused, "the counts of refusals");
  CHECK(command(rig, "info").status == 200, "a request after the refusals");
}

static void testSlowAndBroken() {
  freshCard();
  Rig rig;
  const uint16_t port = rig.port();

  // A byte at a time, every 10 ms: slower than any pass, inside the time.
  {
    Client c(port);
    const std::string raw = post("registers");
    for (char ch : raw) {
      c.send(std::string(1, ch));
      const uint32_t t = now();
      rig.until([&] { return now() - t >= 2; });
    }
    rig.until([&] { c.poll(); return c.ended; });
    Answer a = parse(c.got);
    CHECK(a.status == 200 && has(a.body, "\"registers\""), "a request a byte at a time: %d", a.status);
  }

  // Too slow: half a request, then nothing. Dropped without an answer, and the
  // next client, waiting behind it, answered.
  uint32_t dropped = rig.fw->net.state.dropped;
  {
    Client slow(port);
    slow.send("POST / HTTP/1.1\r\nContent-Le");
    rig.until([&] { return rig.fw->net.state.dropped == 0 && false; }, 20);   // let it be accepted first
    Client next(port);
    next.send(post("info"));
    const uint32_t t = now();
    rig.until([&] { slow.poll(); next.poll(); return slow.ended && next.ended; }, 3000);
    CHECK(slow.ended && slow.got.empty(), "the slow client was answered, or not dropped");
    CHECK(now() - t >= 250, "the slow client was dropped too soon");
    CHECK(parse(next.got).status == 200, "the client behind the slow one");
    CHECK(rig.fw->net.state.dropped == dropped + 1, "the slow client wasn't counted");
  }

  // Silent: connects and sends nothing.
  {
    Client silent(port);
    rig.until([&] { silent.poll(); return silent.ended; }, 2000);
    CHECK(silent.ended && silent.got.empty(), "a silent client wasn't dropped");
  }

  // Gone half way, by a close and by a reset: dropped, nothing kept.
  {
    Client c(port);
    c.send("POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\nin");
    rig.until([&] { return false; }, 30);
    close(c.fd);
    c.fd = -1;
    rig.until([&] { return false; }, 30);
  }
  {
    Client c(port);
    c.send("POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\nin");
    rig.until([&] { return false; }, 30);
    c.reset();
    rig.until([&] { return false; }, 30);
  }
  // Gone before the answer: a whole request, then a reset at once.
  for (int i = 0; i < 20; i++) {
    Client c(port);
    c.send(post("info"));
    c.reset();
    rig.step();
  }
  // Two requests in one connection: the first answered, the second thrown away.
  {
    Answer a = roundTrip(rig, post("registers") + post("info"));
    CHECK(a.status == 200 && has(a.body, "\"registers\"") && !has(a.body, "firmware"), "two requests in one");
  }
  // A client that stops reading the answer: dropped after writeMs.
  {
    dropped = rig.fw->net.state.dropped;
    Client c(port);
    hal_mac_net_stall_writes(true);
    c.send(post("help"));
    rig.until([&] { c.poll(); return c.ended; }, 2000);
    hal_mac_net_stall_writes(false);
    CHECK(c.ended && c.got.empty() && rig.fw->net.state.dropped == dropped + 1, "a stalled answer wasn't dropped");
  }
  // Expect: 100-continue, as curl sends for a large body.
  {
    Client c(port);
    c.send("POST / HTTP/1.1\r\nExpect: 100-continue\r\nContent-Length: 4\r\n\r\n");
    rig.until([&] { c.poll(); return has(c.got, "\r\n\r\n"); }, 2000);
    CHECK(c.got == "HTTP/1.1 100 Continue\r\n\r\n", "no 100 Continue: %s", c.got.c_str());
    c.got.clear();
    c.send("info");
    rig.until([&] { c.poll(); return c.ended; });
    CHECK(parse(c.got).status == 200, "the request after 100 Continue");
  }
  // Several at once: each answered, in turn.
  {
    std::vector<Client *> many;
    for (int i = 0; i < 8; i++) {
      many.push_back(new Client(port));
      many.back()->send(post("read $A000 " + std::to_string(i + 1)));
    }
    rig.until([&] {
      bool all = true;
      for (auto *c : many) { c->poll(); all = all && c->ended; }
      return all;
    }, 5000);
    for (int i = 0; i < 8; i++) {
      Answer a = parse(many[i]->got);
      const std::string want = std::string("4C00A0EAEAEAEAEA").substr(0, 2 * (i + 1));
      CHECK(a.status == 200 && has(a.body, ("\"bytes\":\"" + want + "\"").c_str()), "client %d of 8: %s", i, a.body.c_str());
      delete many[i];
    }
  }
  CHECK(command(rig, "info").status == 200, "a request after all that");
}

// The page: whole, from flash, across many passes; a browser's copy kept.
static void testPage() {
  freshCard();
  Rig rig;
  const std::string page((const char *)DBC_PAGE, DBC_PAGE_LENGTH);
  CHECK(DBC_PAGE_LENGTH > 4 * NET_WRITE_PER_PASS && page.compare(0, 2, "\x1f\x8b") == 0, "the page isn't gzip, or is too small to need several passes");
  Answer a = roundTrip(rig, "GET / HTTP/1.1\r\nHost: 6502.local\r\nAccept-Encoding: gzip\r\n\r\n");
  CHECK(a.status == 200 && a.whole && a.body == page, "the page: %d, %zu bytes", a.status, a.body.size());
  CHECK(has(a.head, "Content-Type: text/html; charset=utf-8\r\n") && has(a.head, "Content-Encoding: gzip\r\n") &&
        has(a.head, (std::string("ETag: ") + DBC_PAGE_ETAG + "\r\n").c_str()) && has(a.head, "Cache-Control: no-cache\r\n"),
        "the page's head: %s", a.head.c_str());
  a = roundTrip(rig, std::string("GET / HTTP/1.1\r\nIf-None-Match: ") + DBC_PAGE_ETAG + "\r\n\r\n");
  CHECK(a.status == 304 && a.body.empty() && has(a.head, DBC_PAGE_ETAG), "the browser's copy: %d %s", a.status, a.head.c_str());
  a = roundTrip(rig, "GET / HTTP/1.1\r\nIf-None-Match: \"0.9.0-00000000\"\r\n\r\n");
  CHECK(a.status == 200 && a.body == page, "an old copy wasn't replaced");
  a = roundTrip(rig, "GET /favicon.ico HTTP/1.1\r\n\r\n");
  CHECK(a.status == 404, "another GET: %d", a.status);
  // A browser that stops reading the page part way: dropped, and the next served.
  {
    const uint32_t dropped = rig.fw->net.state.dropped;
    Client c(rig.port());
    c.send("GET / HTTP/1.1\r\n\r\n");
    for (int i = 0; i < 3; i++) rig.step();   // three passes of the page sent
    hal_mac_net_stall_writes(true);
    rig.until([&] { return rig.fw->net.state.dropped > dropped; }, 2000);
    hal_mac_net_stall_writes(false);
    rig.until([&] { c.poll(); return c.ended; }, 1000);
    CHECK(rig.fw->net.state.dropped == dropped + 1 && c.got.size() > 1000 && c.got.size() < DBC_PAGE_LENGTH,
          "a page stalled part way wasn't dropped: %zu bytes had come", c.got.size());
  }
  CHECK(command(rig, "info").status == 200 && roundTrip(rig, "GET / HTTP/1.1\r\n\r\n").body == page, "after a stalled page");
  // Pages and commands mixed, as two browsers open on it would ask.
  int pages = 0, commands = 0;
  for (int i = 0; i < 30; i++) {
    if (i % 3 == 0) pages += roundTrip(rig, "GET / HTTP/1.1\r\n\r\n").body == page;
    else commands += has(command(rig, i % 2 ? "info" : "log 1").body, "{\"ok\":true");
  }
  CHECK(pages == 10 && commands == 20, "pages and commands mixed: %d pages, %d commands", pages, commands);
}

static void testOnAndOff() {
  freshCard();
  Rig rig;
  uint16_t port = rig.port();

  // Off over the network itself: answered first, then no more listening.
  Answer a = command(rig, "network off");
  CHECK(a.status == 200 && has(a.body, "\"network\":{\"on\":false"), "network off over the network: %s", a.body.c_str());
  rig.until([&] { return !rig.fw->net.state.listening; });
  CHECK(Client(port).refused, "still listening after network off");
  CHECK(has(readFile("/Settings.ini"), "Network = off"), "the setting wasn't saved");
  CHECK(has(rig.menu("f"), "Network: Off"), "Info with the network off");

  // On from the agent port, off and on again from the menu.
  std::string s = rig.agent("network on");
  CHECK(has(s, "{\"ok\":true,\"network\":{\"on\":true"), "network on: %s", s.c_str());
  port = rig.port();
  CHECK(command(rig, "info").status == 200, "a request after network on");
  CHECK(has(rig.menu("n"), "Network: Off"), "N turned it off");
  rig.until([&] { return !rig.fw->net.state.listening; });
  CHECK(Client(port).refused, "still listening after N");
  s = rig.menu("N");
  CHECK(has(s, "Network: On"), "N turned it on: %s", s.c_str());
  CHECK(command(rig, "info").status == 200, "a request after N");
  s = rig.agent("network sideways");
  CHECK(has(s, "\"error\":\"bad\""), "network sideways");

  // Half a request when the network goes off: dropped, closed.
  Client c(rig.port());
  c.send("POST / HTTP/1.1\r\n");
  rig.until([&] { return false; }, 20);
  rig.agent("network off");
  rig.until([&] { c.poll(); return c.ended; });
  CHECK(c.ended && c.got.empty(), "a half request survived network off");
}

// network renew: refused with no address, then sent and answered with the
// address kept, from the agent port and over the network; refused when off.
static void testRenew() {
  freshCard();
  Rig rig(300);
  std::string s = rig.agent("network renew");
  CHECK(has(s, "\"error\":\"no-address\""), "a renewal before the address: %s", s.c_str());
  rig.port();
  const uint32_t address = rig.fw->net.state.address, renewed = rig.fw->net.state.renewed;
  CHECK(address != 0 && rig.fw->net.state.renewals == 0, "before the renewal: address %08x, %u renewals", (unsigned)address,
        (unsigned)rig.fw->net.state.renewals);
  s = rig.agent("network renew");
  CHECK(has(s, "{\"ok\":true,\"network\":{\"on\":true") && has(s, "\"renewals\":"), "network renew: %s", s.c_str());
  CHECK(rig.until([&] { return rig.fw->net.state.renewed > renewed; }, 2000), "the renewal was never answered");
  CHECK(rig.fw->net.state.renewals == 1 && rig.fw->net.state.address == address && rig.fw->net.state.listening,
        "after the renewal: %u sent, address %08x, listening %d", (unsigned)rig.fw->net.state.renewals,
        (unsigned)rig.fw->net.state.address, rig.fw->net.state.listening);
  s = rig.agent("network");
  CHECK(has(s, "\"renewals\":1,\"renewed\":"), "network after a renewal: %s", s.c_str());

  // Over the network: answered, then sent, then answered by the server.
  Answer a = command(rig, "network renew");
  CHECK(a.status == 200 && has(a.body, "{\"ok\":true,\"network\":{\"on\":true"), "network renew over the network: %s", a.body.c_str());
  CHECK(rig.until([&] { return rig.fw->net.state.renewed > renewed + 1; }, 2000), "the renewal over the network was never answered");
  CHECK(rig.fw->net.state.renewals == 2 && command(rig, "info").status == 200, "a request after the second renewal");

  rig.agent("network off");
  s = rig.agent("network renew");
  CHECK(has(s, "\"error\":\"no-address\""), "a renewal with the network off: %s", s.c_str());
  CHECK(has(rig.agent("info"), "\"heap\":"), "info has the heap");
}

static void testOffAtPowerOn() {
  freshCard("Network = off\n");
  Rig rig;
  rig.until([&] { return false; }, 100);
  CHECK(!rig.fw->net.state.listening, "listening with Network = off");
  const std::string s = rig.agent("info");
  CHECK(has(s, "\"network\":{\"on\":false,\"listening\":false"), "info with Network = off: %s", s.c_str());
}

static void testUpload() {
  freshCard();
  Rig rig;
  std::string file;
  for (int i = 0; i < 700; i++) file.push_back((char)((i * 13 + 7) & 0xFF));
  auto hex = [](const std::string &s) {
    std::string h;
    char two[3];
    for (unsigned char ch : s) { snprintf(two, sizeof(two), "%02X", ch); h += two; }
    return h;
  };
  char line[700];
  snprintf(line, sizeof(line), "upload %zu %08x /Programs/NET.BIN", file.size(), (unsigned)crc32Update(0, (const uint8_t *)file.data(), (uint32_t)file.size()));
  CHECK(has(command(rig, line).body, "{\"ok\":true"), "upload begun");
  for (size_t at = 0; at < file.size(); at += 256) {
    const std::string piece = file.substr(at, 256);
    const uint32_t crc = crc32Update(0, (const uint8_t *)piece.data(), (uint32_t)piece.size());
    // Each piece sent first with the wrong CRC: refused, and the upload where it was.
    snprintf(line, sizeof(line), "data %zu %s %08x", at, hex(piece).c_str(), (unsigned)(crc ^ 1));
    Answer a = command(rig, line);
    CHECK(has(a.body, "\"error\":\"piece\""), "a piece with the wrong CRC: %s", a.body.c_str());
    snprintf(line, sizeof(line), "data %zu %s %08x", at, hex(piece).c_str(), (unsigned)crc);
    a = command(rig, line);
    CHECK(has(a.body, ("\"received\":" + std::to_string(at + piece.size())).c_str()), "a piece: %s", a.body.c_str());
  }
  CHECK(has(command(rig, "end").body, "{\"ok\":true,\"size\":700}"), "upload ended");
  CHECK(readFile("/Programs/NET.BIN") == file, "the uploaded file isn't the one sent");
}

int main() {
  const int fds = openDescriptors();
  testStartsBehind();
  testAnswers();
  testRefusals();
  testSlowAndBroken();
  testPage();
  testOnAndOff();
  testRenew();
  testOffAtPowerOn();
  testUpload();
  CHECK(openDescriptors() == fds, "descriptors: %d at the start, %d at the end", fds, openDescriptors());
  printf("server: %ld checks, %ld failures\n", checks, failures);
  return failures ? 1 : 0;
}
