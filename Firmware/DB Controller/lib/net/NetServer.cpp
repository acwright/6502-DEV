#include "NetServer.h"

#include <string.h>

#include "../hal/hal.h"
#include "page.h"

static const uint32_t LISTEN_RETRY_MS = 1000;

void NetServer::begin(uint16_t listenOn) {
  port = listenOn;
  phase = OFF;
  state = NetState();
  cmd.net = &state;
}

void NetServer::pass() {
  if (begun) hal_net_poll();
  state.address = begun ? hal_net_address() : 0;
  state.renewed = begun ? hal_net_renewed() : state.renewed;
  const uint32_t now = hal_millis();
  discard(now);

  // A DHCP renewal asked for (`network renew`), sent if there's still a lease.
  if (cmd.renewWanted) {
    cmd.renewWanted = false;
    if (begun && state.address != 0 && hal_net_renew()) state.renewals++;
  }

  // Off: stop listening, once any answer still going has gone (it may be the
  // answer to `network off` itself). A request half read is dropped.
  if (!cmd.network() && phase != RUNNING && phase != WRITING) {
    if (phase == OFF) return;
    if (conn >= 0) drop();
    hal_net_unlisten();
    state.listening = false;
    phase = OFF;
    return;
  }

  if (phase == OFF) {
    if (noHardware) return;
    if (!begun && !hal_net_begin()) {
      noHardware = true;
      return;
    }
    begun = true;
    phase = STARTING;
    lastListen = now - LISTEN_RETRY_MS;
  }
  if (phase == STARTING) {
    if (state.address == 0 || now - lastListen < LISTEN_RETRY_MS) return;
    lastListen = now;
    const uint16_t got = hal_net_listen(port);
    if (got == 0) return;
    port = got;   // the same one again after the network is turned off and on
    state.port = got;
    state.listening = true;
    phase = IDLE;
  }

  // Each phase goes on to the next in the same pass when it can, so a short
  // command is read, run and answered in one.
  if (phase == IDLE) {
    conn = hal_net_accept();
    if (conn < 0) return;
    http_begin(&request);
    continued = false;
    since = now;
    phase = READING;
  }
  if (phase == READING) read(now);
  if (phase == QUEUED) {
    if (!agent.ready()) return;   // another port's command is still settling
    out.clear();
    agent.execute(line);
    phase = RUNNING;
  }
  if (phase == RUNNING) {
    agent.service();
    if (agent.answering()) return;
    refusing = false;
    answer(200, now);
  }
  if (phase == WRITING) write(now);
}

// A request, as much of it as has come and the pass allows.
void NetServer::read(uint32_t now) {
  uint8_t bytes[NET_READ_PER_PASS];
  const int32_t got = hal_net_read(conn, bytes, sizeof(bytes));
  if (got < 0) return drop();   // gone before it had asked
  int result = HTTP_MORE;
  for (int32_t i = 0; i < got && result == HTTP_MORE; i++) result = http_feed(&request, bytes[i]);
  // Anything after the request's end is the client's mistake: it is thrown
  // away with the rest when the connection closes.

  if (result == HTTP_MORE) {
    if (request.expect_continue && request.body_started && !continued) {
      static const char CONTINUE[] = "HTTP/1.1 100 Continue\r\n\r\n";
      continued = true;
      if (hal_net_write(conn, (const uint8_t *)CONTINUE, sizeof(CONTINUE) - 1) != (int32_t)sizeof(CONTINUE) - 1) return drop();
    }
    if (now - since > requestMs) drop();
    return;
  }
  if (result == HTTP_FAIL) return refuse(request.status, request.why);
  if (request.method == HTTP_GET) return servePage(now);
  line = http_command(&request);
  if (line == nullptr) return refuse(request.status, request.why);
  phase = QUEUED;
}

// The page, or word that the browser's copy is still it.
void NetServer::servePage(uint32_t now) {
  out.clear();
  refusing = false;
  const bool same = !strcmp(request.etag, DBC_PAGE_ETAG);
  headLength = http_page_head(head, sizeof(head), same ? 304 : 200, DBC_PAGE_LENGTH, DBC_PAGE_ETAG);
  headSent = chunkLength = chunkSent = 0;
  page = same ? nullptr : DBC_PAGE;
  pageLeft = same ? 0 : DBC_PAGE_LENGTH;
  since = now;
  phase = WRITING;
}

// An HTTP error, as a line of JSON in the agent port's shape.
void NetServer::refuse(uint16_t status, const char *why) {
  out.clear();
  out.printf("{\"ok\":false,\"error\":\"http\",\"status\":%u,\"message\":\"", (unsigned)status);
  for (const char *c = why; *c; c++) {
    if (*c == '"' || *c == '\\') out.print("\\");
    out.write(c, 1);
  }
  out.print("\"}\n");
  refusing = true;
  answer(status, hal_millis());
}

// What `out` holds, with its head, to be written.
void NetServer::answer(uint16_t status, uint32_t now) {
  if (out.lost()) {   // too big for the buffer: never sent cut short
    refuse(500, "The answer was too long to send.");
    return;
  }
  headLength = http_head(head, sizeof(head), status, out.size());
  headSent = chunkLength = chunkSent = 0;
  page = nullptr;
  since = now;
  phase = WRITING;
}

void NetServer::write(uint32_t now) {
  uint32_t budget = NET_WRITE_PER_PASS;
  while (budget) {
    const uint8_t *from;
    uint32_t left;
    if (headSent < headLength) {
      from = (const uint8_t *)head + headSent;
      left = headLength - headSent;
    } else {
      if (page) {   // straight from flash
        if (pageLeft == 0) return finished();
        from = page;
        left = pageLeft;
      } else {
        if (chunkSent == chunkLength) {
          chunkLength = out.take(chunk, sizeof(chunk));
          chunkSent = 0;
          if (chunkLength == 0) return finished();
        }
        from = chunk + chunkSent;
        left = chunkLength - chunkSent;
      }
    }
    const int32_t took = hal_net_write(conn, from, left < budget ? left : budget);
    if (took < 0) return drop();
    if (took == 0) break;
    if (headSent < headLength) headSent += (uint32_t)took;
    else if (page) { page += took; pageLeft -= (uint32_t)took; }
    else chunkSent += (uint32_t)took;
    budget -= (uint32_t)took;
    since = now;
  }
  if (now - since > writeMs) drop();
}

// The answer is all sent: the connection closes, behind the next request.
void NetServer::finished() {
  page = nullptr;
  state.answered++;
  if (refusing) state.refused++;
  hal_net_shutdown(conn);
  if (closing >= 0) hal_net_close(closing);
  closing = conn;
  closingSince = hal_millis();
  conn = -1;
  phase = IDLE;
}

void NetServer::drop() {
  page = nullptr;
  hal_net_close(conn);
  conn = -1;
  state.dropped++;
  out.clear();
  phase = IDLE;
}

// The connection closing: what the client still sends is read and thrown away
// until it closes its end, or for lingerMs at most.
void NetServer::discard(uint32_t now) {
  if (closing < 0) return;
  uint8_t bytes[NET_DISCARD_PER_PASS];
  const int32_t got = hal_net_read(closing, bytes, sizeof(bytes));
  if (got < 0 || now - closingSince > lingerMs) {
    hal_net_close(closing);
    closing = -1;
  }
}
