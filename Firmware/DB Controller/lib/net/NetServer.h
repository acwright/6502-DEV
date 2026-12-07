/*
 * NetServer.h: commands over the network, a POST at a time.
 *
 * The body of a POST to "/" is one agent-port line, and the answer is the agent
 * port's line of JSON, from an Agent of its own on the same command layer, so
 * the network can do no more and no less than the agent port. Anything else is
 * refused with an HTTP status and a line of JSON in the same shape:
 *
 *   curl -d info http://192.168.1.5/
 *   {"ok":true,"firmware":"DB Controller",...}
 *
 * A GET of "/" is the page (html/page.html, built in as lib/net/page.c), sent a
 * piece at a time from flash; a browser that has it already is told so (304).
 * Any other GET is refused.
 *
 * The rules it keeps:
 *   - One request at a time, with fixed buffers: no heap, no String, no
 *     callbacks. Each answer ends with Connection: close.
 *   - A small, fixed amount of work on each pass of loop(), and then it
 *     returns. The command runs from loop(), never inside the network stack.
 *   - It never waits. A client that is slow, silent or too big is dropped on a
 *     timeout, and nothing blocks on a write, a close, a link or an address.
 *   - The machine starts first; the network comes up behind it, or never.
 *   - It can be left out: a build without DBC_NET has none, and the setting
 *     Network = off turns it off.
 */
#ifndef _NET_SERVER_H
#define _NET_SERVER_H

#include <stdint.h>

#include "../control/Agent.h"
#include "../control/Commands.h"
#include "../control/Output.h"
#include "http.h"

#define NET_READ_PER_PASS    256    // bytes of a request read on one pass
#define NET_WRITE_PER_PASS   1024   // bytes of an answer written on one pass
#define NET_DISCARD_PER_PASS 512    // bytes thrown away from a connection closing

class NetServer {
  public:
    explicit NetServer(Commands &commands) : cmd(commands), agent(commands, out) {}

    // After the machine has started. Asks for nothing that waits.
    void begin(uint16_t port);
    // One pass of loop()'s share.
    void pass();

    NetState state;

    // In milliseconds: the whole request must have come within requestMs of
    // the connection; an answer the client takes nothing of for writeMs is
    // dropped; a connection closing waits up to lingerMs for the client to
    // close its end, so that what it sent last can't make the answer lost.
    uint32_t requestMs = 2000, writeMs = 2000, lingerMs = 500;

  private:
    enum Phase : uint8_t { OFF, STARTING, IDLE, READING, QUEUED, RUNNING, WRITING };

    Commands &cmd;
    Output out{OUTPUT_KEPT};
    Agent agent;
    http_request_t request;
    Phase phase = OFF;
    bool begun = false, noHardware = false, continued = false, refusing = false;
    uint16_t port = 80;
    uint32_t lastListen = 0;

    int conn = -1;                // the connection being answered
    uint32_t since = 0;           // when it came, or when it last took a byte of the answer
    char *line = nullptr;         // its command
    int closing = -1;             // the last one, closing
    uint32_t closingSince = 0;

    char head[256];
    uint32_t headLength = 0, headSent = 0;
    uint8_t chunk[NET_WRITE_PER_PASS];
    uint32_t chunkLength = 0, chunkSent = 0;

    const uint8_t *page = nullptr;   // the page's bytes still to send, when answering a GET
    uint32_t pageLeft = 0;

    void read(uint32_t now);
    void servePage(uint32_t now);
    void write(uint32_t now);
    void refuse(uint16_t status, const char *why);
    void answer(uint16_t status, uint32_t now);
    void finished();
    void drop();
    void discard(uint32_t now);
};

#endif
