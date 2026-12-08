/*
 * Agent.h: the agent port, for programs. One line in, one line of JSON out,
 * every time, errors included:
 *
 *   {"ok":true, ...}
 *   {"ok":false,"error":"running","message":"Stop the clock first."}
 *
 * The commands are the menu's, listed by `help` and in the firmware's README.
 * A command that ends later (run, stop, a step, a change of clock) answers when
 * it has, and the next line waits in the port meanwhile.
 */
#ifndef _AGENT_H
#define _AGENT_H

#include <stdint.h>

#include "Commands.h"
#include "Output.h"

#define AGENT_LINE_MAX 1100    // `data OFFSET` and 512 hex digits, with room

class Agent {
  public:
    Agent(Commands &commands, Output &out) : cmd(commands), out(out) {}

    bool ready() const;           // ready for the next byte
    void feed(uint8_t byte);
    void service();               // loop(): a command ending
    bool answering() const { return waiting != W_NONE; }   // a command's answer still to come

    // One line, as if it had arrived: for the network and the tests.
    void execute(char *line);

  private:
    enum Waiting : uint8_t { W_NONE, W_RUN, W_STEP, W_CLOCK, W_SELFTEST };

    Commands &cmd;
    Output &out;
    char line[AGENT_LINE_MAX + 1];
    uint32_t length = 0;
    bool overflow = false;
    Waiting waiting = W_NONE;
    uint32_t traceBefore = 0;

    void finished();
    void fail(CmdStatus status);
    void failWith(const char *word, const char *message);
    void string(const char *s);           // a JSON string, quoted
    void registersObject();
    void cycles(uint32_t count);
    void info();
    void clock(bool choices);
    void switches();
    void network();
#ifdef DBC_PSRAM_DIAG
    void psramDiag();
#endif
    void selftest();
};

#endif
