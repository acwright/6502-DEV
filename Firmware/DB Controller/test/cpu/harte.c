/*
 * Tom Harte's ProcessorTests, wdc65c02 v1: 10,000 cases for each of the 254
 * opcodes that can be single-stepped (WAI and STP are left out by the suite).
 *
 * Each case gives the registers and memory before and after, and every bus
 * cycle: its address, its data and its direction. All of it is checked: every
 * cycle in order, then the registers and memory. The emulators check only the
 * result and the count of cycles; this core is meant to drive a real bus, so the
 * order and the dummy accesses matter as much as the answer.
 *
 * Usage: harte SUITE_DIR [opcode ...]     opcodes in hex; all of them if none
 *
 * THE ONE EXCEPTION
 *
 * $5C. The data sheet gives it three bytes and eight cycles (table 7-1), and
 * this core follows the data sheet. The suite gives four cycles. The first four
 * are checked against the suite, and the four more are checked as repeats of
 * the fourth, a read of the instruction's last byte. If either side moves, the
 * case fails. (README.md lists the other place where the data sheet and the
 * suite part, INC and DEC a,x, where the core follows the suite.)
 *
 * Bits 4 and 5 of P are not compared: the chip has no flip-flop for either, and
 * the suite writes them as it pleases. Every byte pushed to the stack is in the
 * memory and cycles, so what BRK and PHP push is still checked exactly.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "w65c02.h"

#define REPORTED 4
#define MAX_RAM 64
#define MAX_CYCLES 16

typedef struct {
    unsigned pc, s, a, x, y, p;
    unsigned ram[MAX_RAM][2];
    int nram;
} state_t;

typedef struct {
    char name[32];
    state_t initial, final;
    unsigned cycles[MAX_CYCLES][3]; /* address, value, 1 = read */
    int ncycles;
} case_t;

/* ---- A small reader for the suite's JSON ---- */

static const char *src;
static size_t at, end;

static void fail_parse(const char *what)
{
    fprintf(stderr, "harte: cannot read the suite's JSON at byte %zu: %s\n", at, what);
    exit(2);
}

static void ws(void)
{
    while (at < end && (src[at] == ' ' || src[at] == '\n' || src[at] == '\r' || src[at] == '\t')) at++;
}

static int peek(void)
{
    ws();
    return at < end ? src[at] : -1;
}

static void expect(char ch)
{
    ws();
    if (at >= end || src[at] != ch) {
        char msg[32];
        snprintf(msg, sizeof msg, "expected '%c'", ch);
        fail_parse(msg);
    }
    at++;
}

static unsigned number(void)
{
    ws();
    if (at >= end || src[at] < '0' || src[at] > '9') fail_parse("expected a number");
    unsigned v = 0;
    while (at < end && src[at] >= '0' && src[at] <= '9') v = v * 10 + (unsigned)(src[at++] - '0');
    return v;
}

static void string(char *out, size_t size)
{
    expect('"');
    size_t n = 0;
    while (at < end && src[at] != '"') {
        if (n + 1 < size) out[n++] = src[at];
        at++;
    }
    out[n] = 0;
    expect('"');
}

static void state(state_t *st)
{
    char key[16];
    st->nram = 0;
    expect('{');
    for (;;) {
        string(key, sizeof key);
        expect(':');
        if (strcmp(key, "ram") == 0) {
            expect('[');
            while (peek() == '[') {
                if (st->nram == MAX_RAM) fail_parse("too many RAM entries");
                expect('[');
                st->ram[st->nram][0] = number();
                expect(',');
                st->ram[st->nram][1] = number();
                expect(']');
                st->nram++;
                if (peek() == ',') at++;
            }
            expect(']');
        } else {
            unsigned v = number();
            if (strcmp(key, "pc") == 0) st->pc = v;
            else if (strcmp(key, "s") == 0) st->s = v;
            else if (strcmp(key, "a") == 0) st->a = v;
            else if (strcmp(key, "x") == 0) st->x = v;
            else if (strcmp(key, "y") == 0) st->y = v;
            else if (strcmp(key, "p") == 0) st->p = v;
            else fail_parse("unknown key in a state");
        }
        if (peek() == ',') { at++; continue; }
        break;
    }
    expect('}');
}

/* Reads the next case; returns 0 at the end of the file. */
static int next_case(case_t *tc)
{
    char key[16], dir[8];
    int c = peek();
    if (c == ',') { at++; c = peek(); }
    if (c != '{') return 0;
    expect('{');
    tc->ncycles = 0;
    for (;;) {
        string(key, sizeof key);
        expect(':');
        if (strcmp(key, "name") == 0) {
            string(tc->name, sizeof tc->name);
        } else if (strcmp(key, "initial") == 0) {
            state(&tc->initial);
        } else if (strcmp(key, "final") == 0) {
            state(&tc->final);
        } else if (strcmp(key, "cycles") == 0) {
            expect('[');
            while (peek() == '[') {
                if (tc->ncycles == MAX_CYCLES) fail_parse("too many cycles");
                expect('[');
                tc->cycles[tc->ncycles][0] = number();
                expect(',');
                tc->cycles[tc->ncycles][1] = number();
                expect(',');
                string(dir, sizeof dir);
                tc->cycles[tc->ncycles][2] = strcmp(dir, "read") == 0;
                expect(']');
                tc->ncycles++;
                if (peek() == ',') at++;
            }
            expect(']');
        } else {
            fail_parse("unknown key in a case");
        }
        if (peek() == ',') { at++; continue; }
        break;
    }
    expect('}');
    return 1;
}

static char *slurp(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    buf[n] = 0;
    *size = (size_t)n;
    return buf;
}

/* ---- Running a case ---- */

static uint8_t mem[0x10000];

/* Opcodes that move PC other than past their own bytes. */
static int moves_pc(unsigned op)
{
    switch (op) {
    case 0x00: case 0x20: case 0x40: case 0x60: case 0x4C: case 0x6C: case 0x7C:
        return 1;
    }
    if ((op & 0x1F) == 0x10 || op == 0x80) return 1; /* branches */
    if ((op & 0x0F) == 0x0F) return 1;                /* BBR, BBS */
    return 0;
}

#define FLAGS_COMPARED ((unsigned)~(W65C02_B | W65C02_U) & 0xFFu)

static int run_case(const case_t *tc, unsigned op, char *report, size_t size)
{
    w65c02_t cpu;
    w65c02_pins_t pins;
    size_t used = 0;
    int problems = 0;

#define PROBLEM(...)                                                                        \
    do {                                                                                    \
        problems++;                                                                         \
        if (used < size) used += (size_t)snprintf(report + used, size - used, "      " __VA_ARGS__); \
        if (used < size) used += (size_t)snprintf(report + used, size - used, "\n");        \
    } while (0)

    for (int i = 0; i < tc->initial.nram; i++) mem[tc->initial.ram[i][0]] = (uint8_t)tc->initial.ram[i][1];

    w65c02_init(&cpu);
    cpu.a = (uint8_t)tc->initial.a;
    cpu.x = (uint8_t)tc->initial.x;
    cpu.y = (uint8_t)tc->initial.y;
    cpu.s = (uint8_t)tc->initial.s;
    cpu.p = (uint8_t)(tc->initial.p | W65C02_B | W65C02_U);
    pins = w65c02_jump(&cpu, (uint16_t)tc->initial.pc);

    /* The expected cycles, with $5C's four more. */
    unsigned expected[MAX_CYCLES][3];
    int n = tc->ncycles;
    memcpy(expected, tc->cycles, sizeof expected);
    if (op == 0x5C) {
        if (n != 4) PROBLEM("$5C: the suite now gives %d cycles, not 4; revisit the listed disagreement", n);
        for (int i = 0; i < 4 && n < MAX_CYCLES; i++, n++) memcpy(expected[n], expected[3], sizeof expected[n]);
    }

    for (int i = 0; i < n; i++) {
        const unsigned addr = expected[i][0], value = expected[i][1], is_read = expected[i][2];
        const int our_read = (pins.ctrl & W65C02_RWB) != 0;
        const int sync = (pins.ctrl & W65C02_SYNC) != 0;

        if (pins.addr != addr || our_read != (int)is_read || (!our_read && pins.data != value)) {
            char got[24];
            if (our_read) snprintf(got, sizeof got, "read $%04X", pins.addr);
            else snprintf(got, sizeof got, "write $%04X = $%02X", pins.addr, pins.data);
            PROBLEM("cycle %d: expected %s $%04X = $%02X, got %s", i + 1, is_read ? "read" : "write", addr, value, got);
            break;
        }
        if (sync != (i == 0)) {
            PROBLEM("cycle %d: SYNC is %s", i + 1, sync ? "high" : "low");
            break;
        }
        if (our_read) pins.data = mem[pins.addr];
        else mem[pins.addr] = pins.data;
        pins.ctrl = (uint8_t)((pins.ctrl & W65C02_OUTPUTS) | W65C02_INPUTS);
        pins = w65c02_tick(&cpu, pins);
    }

    if (problems == 0 && !(pins.ctrl & W65C02_SYNC)) {
        PROBLEM("the instruction did not end after %d cycles: cycle %d is a %s of $%04X, not a fetch", n, n + 1,
                (pins.ctrl & W65C02_RWB) ? "read" : "write", pins.addr);
    }

    const state_t *f = &tc->final;
    if (cpu.pc != f->pc) PROBLEM("pc $%04X expected, got $%04X", f->pc, cpu.pc);
    if (cpu.a != f->a) PROBLEM("a $%02X expected, got $%02X", f->a, cpu.a);
    if (cpu.x != f->x) PROBLEM("x $%02X expected, got $%02X", f->x, cpu.x);
    if (cpu.y != f->y) PROBLEM("y $%02X expected, got $%02X", f->y, cpu.y);
    if (cpu.s != f->s) PROBLEM("s $%02X expected, got $%02X", f->s, cpu.s);
    if ((cpu.p & FLAGS_COMPARED) != (f->p & FLAGS_COMPARED))
        PROBLEM("p $%02X expected, got $%02X (bits 4 and 5 not compared)", f->p, cpu.p);
    for (int i = 0; i < f->nram; i++) {
        if (mem[f->ram[i][0]] != f->ram[i][1])
            PROBLEM("$%04X = $%02X expected, got $%02X", f->ram[i][0], f->ram[i][1], mem[f->ram[i][0]]);
    }
    if (!moves_pc(op) && ((f->pc - tc->initial.pc) & 0xFFFF) != w65c02_length((uint8_t)op))
        PROBLEM("w65c02_length gives %u bytes; the suite moves PC %u", w65c02_length((uint8_t)op),
                (f->pc - tc->initial.pc) & 0xFFFF);

    /* Restore memory for the next case. */
    for (int i = 0; i < tc->initial.nram; i++) mem[tc->initial.ram[i][0]] = 0;
    for (int i = 0; i < f->nram; i++) mem[f->ram[i][0]] = 0;
    for (int i = 0; i < n; i++) mem[expected[i][0]] = 0;

    return problems;
#undef PROBLEM
}

static int run_opcode(const char *dir, unsigned op)
{
    char path[1024];
    size_t size;
    snprintf(path, sizeof path, "%s/harte/%02x.json", dir, op);
    char *buf = slurp(path, &size);
    if (!buf) {
        fprintf(stderr, "harte: %s is missing. Fetch the suites first (see the README).\n", path);
        return -1;
    }
    src = buf;
    at = 0;
    end = size;
    expect('[');

    static case_t tc;
    static char report[4096];
    int cases = 0, failed = 0;
    while (next_case(&tc)) {
        cases++;
        if (run_case(&tc, op, report, sizeof report)) {
            if (failed < REPORTED) {
                const state_t *s = &tc.initial;
                printf("  $%02X %s  pc=$%04X a=$%02X x=$%02X y=$%02X s=$%02X p=$%02X\n%s", op, tc.name, s->pc, s->a,
                       s->x, s->y, s->s, s->p, report);
            }
            failed++;
        }
    }
    free(buf);
    if (cases != 10000) {
        fprintf(stderr, "harte: %s holds %d cases, not 10,000\n", path, cases);
        return -1;
    }
    if (failed) printf("  $%02X: %d of %d cases failed\n", op, failed, cases);
    return failed;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: harte SUITE_DIR [opcode ...]\n");
        return 2;
    }
    int ops[256], nops = 0;
    if (argc > 2) {
        for (int i = 2; i < argc; i++) ops[nops++] = (int)strtol(argv[i], NULL, 16);
    } else {
        for (int op = 0; op < 256; op++)
            if (op != 0xCB && op != 0xDB) ops[nops++] = op; /* WAI, STP: not in the suite */
    }

    int bad_ops = 0, missing = 0;
    for (int i = 0; i < nops; i++) {
        int r = run_opcode(argv[1], (unsigned)ops[i]);
        if (r < 0) missing++;
        else if (r > 0) bad_ops++;
    }
    if (missing) {
        printf("Harte: %d opcode files missing or unreadable. NOT PASSED.\n", missing);
        return 1;
    }
    if (bad_ops) {
        printf("Harte: %d of %d opcodes failed.\n", bad_ops, nops);
        return 1;
    }
    printf("Harte wdc65c02: %d opcodes x 10,000 cases, every cycle, passed ($5C at the data sheet's 8 cycles, as listed).\n",
           nops);
    return 0;
}
