/*
 * machine.h: the core on 64 KB of RAM, for the CPU tests. Header-only.
 *
 * One machine_cycle() is one clock cycle: the access the core asked for, then
 * w65c02_tick(). The inputs are the test's own levels (irqb, nmib, rdy, resb)
 * joined with the feedback port, when it is switched on.
 *
 * The feedback port is the one Klaus Dormann's interrupt test expects at $BFFC:
 * a register that reads back what was written, where a 1 in bit 0 pulls IRQB low
 * and a 1 in bit 1 pulls NMIB low. A write reaches the lines in the same cycle,
 * as a transparent latch's output would.
 */
#ifndef MACHINE_H
#define MACHINE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "w65c02.h"

#define FEEDBACK_PORT 0xBFFC

typedef struct {
    w65c02_t cpu;
    w65c02_pins_t pins; /* the cycle about to happen */
    uint8_t mem[0x10000];
    int port_on;
    uint8_t port;
    int irqb, nmib, rdy, resb; /* the test's levels: 1 = high */
    uint64_t cycles;
    uint16_t last_fetch; /* address of the last opcode fetch */
    int fetched;         /* an opcode fetch has happened */
} machine_t;

static inline void machine_init(machine_t *m)
{
    memset(m, 0, sizeof *m);
    m->irqb = m->nmib = m->rdy = m->resb = 1;
    m->pins = w65c02_init(&m->cpu);
}

static inline void machine_jump(machine_t *m, uint16_t pc)
{
    m->pins = w65c02_jump(&m->cpu, pc);
    m->fetched = 0;
}

static inline uint8_t machine_inputs(const machine_t *m)
{
    uint8_t in = 0;
    const uint8_t port = m->port_on ? m->port : 0;
    if (m->irqb && !(port & 0x01)) in |= W65C02_IRQB;
    if (m->nmib && !(port & 0x02)) in |= W65C02_NMIB;
    if (m->rdy) in |= W65C02_RDY;
    if (m->resb) in |= W65C02_RESB;
    return in;
}

/* One clock cycle. */
static inline void machine_cycle(machine_t *m)
{
    w65c02_pins_t p = m->pins;
    if (p.ctrl & W65C02_RWB) {
        p.data = (m->port_on && p.addr == FEEDBACK_PORT) ? m->port : m->mem[p.addr];
    } else if (m->port_on && p.addr == FEEDBACK_PORT) {
        m->port = p.data;
    } else {
        m->mem[p.addr] = p.data;
    }
    if (p.ctrl & W65C02_SYNC) {
        m->last_fetch = p.addr;
        m->fetched = 1;
    }
    p.ctrl = (uint8_t)((p.ctrl & W65C02_OUTPUTS) | machine_inputs(m));
    m->pins = w65c02_tick(&m->cpu, p);
    m->cycles++;
}

/* Run until an instruction fetches itself again (a jmp * or bne * trap, which
 * is how Klaus's tests and AllSuiteA end) or max_cycles pass. Returns the trap
 * address, or -1 if the cycles ran out. */
static inline long machine_run_to_trap(machine_t *m, uint64_t max_cycles)
{
    const uint64_t stop = m->cycles + max_cycles;
    int have_prev = 0;
    uint16_t prev = 0;
    while (m->cycles < stop) {
        if (m->pins.ctrl & W65C02_SYNC) {
            if (have_prev && m->pins.addr == prev) return m->pins.addr;
            prev = m->pins.addr;
            have_prev = 1;
        }
        machine_cycle(m);
    }
    return -1;
}

/* Run until the next opcode fetch is about to happen, at most max_cycles.
 * Returns the cycles run, or -1. */
static inline long machine_run_to_sync(machine_t *m, long max_cycles)
{
    for (long n = 0; n <= max_cycles; n++) {
        if (n > 0 && (m->pins.ctrl & W65C02_SYNC)) return n;
        machine_cycle(m);
    }
    return -1;
}

static inline int machine_load(machine_t *m, const char *path, uint16_t at, int want_whole)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(m->mem + at, 1, (size_t)(0x10000 - at), f);
    fclose(f);
    if (want_whole && n != 0x10000) return -1;
    return (int)n;
}

#endif
