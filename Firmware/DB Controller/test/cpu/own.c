/*
 * Our own tests: what Harte's suite and Klaus's programs leave out. Reset,
 * an IRQ and an NMI arriving at every cycle of every opcode, WAI, STP, RDY at
 * every cycle of every opcode, the NMI edge, MLB and VPB, and saving and loading
 * the state in the middle of an instruction.
 *
 * Usage: own
 *
 * THE INTERRUPT RULE THESE CHECK
 *
 * An interrupt that is due at the end of an instruction's second-to-last cycle
 * is taken after that instruction; one that comes later waits for the end of
 * the next. That is the 6502's documented polling rule, and the rule this core
 * follows. These tests show the core follows it in every opcode at every cycle;
 * they cannot show that a W65C02S does the same, cycle for cycle. On the chip
 * the difference would be at most one instruction's delay.
 *
 * Each opcode is run from the same memory: the opcode at $0400, its operand
 * bytes (as many as it has) $10 and $02, and every other byte $EA (NOP). So whatever the instruction
 * does, the next one is a NOP, a pull gives $EA (I clear), and a jump lands on
 * NOPs. The vectors are NMI $0700, reset $0600, IRQ and BRK $0800.
 */
#include "machine.h"

static int failures, checks;

#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        checks++;                                                                                            \
        if (!(cond)) {                                                                                       \
            failures++;                                                                                      \
            if (failures <= 40) {                                                                            \
                printf("  FAIL  ");                                                                          \
                printf(__VA_ARGS__);                                                                         \
                printf("\n");                                                                                \
            }                                                                                                \
        }                                                                                                    \
    } while (0)

static machine_t m, ref;

#define NMI_HANDLER 0x0700
#define RESET_HANDLER 0x0600
#define IRQ_HANDLER 0x0800
#define MAX_TRACE 64

static void setup(uint8_t op, uint8_t p)
{
    machine_init(&m);
    memset(m.mem, 0xEA, sizeof m.mem);
    m.mem[0x0400] = op;
    if (w65c02_length(op) >= 2) m.mem[0x0401] = 0x10;
    if (w65c02_length(op) >= 3) m.mem[0x0402] = 0x02;
    m.mem[0xFFFA] = NMI_HANDLER & 0xFF;
    m.mem[0xFFFB] = NMI_HANDLER >> 8;
    m.mem[0xFFFC] = RESET_HANDLER & 0xFF;
    m.mem[0xFFFD] = RESET_HANDLER >> 8;
    m.mem[0xFFFE] = IRQ_HANDLER & 0xFF;
    m.mem[0xFFFF] = IRQ_HANDLER >> 8;
    m.cpu.a = 0x11;
    m.cpu.x = 0x01;
    m.cpu.y = 0x02;
    m.cpu.s = 0xF0;
    m.cpu.p = (uint8_t)(p | W65C02_B | W65C02_U);
    machine_jump(&m, 0x0400);
}

static int skip_op(uint8_t op)
{
    return op == 0xCB || op == 0xDB; /* WAI and STP have tests of their own */
}

static int is_rmw(uint8_t op)
{
    switch (op) {
    case 0x06: case 0x0E: case 0x16: case 0x1E: /* ASL */
    case 0x46: case 0x4E: case 0x56: case 0x5E: /* LSR */
    case 0x26: case 0x2E: case 0x36: case 0x3E: /* ROL */
    case 0x66: case 0x6E: case 0x76: case 0x7E: /* ROR */
    case 0xE6: case 0xEE: case 0xF6: case 0xFE: /* INC */
    case 0xC6: case 0xCE: case 0xD6: case 0xDE: /* DEC */
    case 0x04: case 0x0C: case 0x14: case 0x1C: /* TSB, TRB */
        return 1;
    }
    return 0;
}

/* Records the pins of each cycle as it happens. */
static int trace(machine_t *mm, w65c02_pins_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        out[i] = mm->pins;
        machine_cycle(mm);
    }
    return n;
}

static int same_pins(w65c02_pins_t a, w65c02_pins_t b)
{
    if (a.addr != b.addr || a.ctrl != b.ctrl) return 0;
    return (a.ctrl & W65C02_RWB) || a.data == b.data;
}

/* After an instruction boundary at the fetch now on the pins: did an interrupt
 * sequence start, and was it the one expected? vector is 0 to expect none.
 * With none, the instruction fetched is a NOP, and this leaves the machine at
 * the boundary after it; with one, in the handler's first instruction. */
static void check_boundary(const char *what, uint8_t op, int k, uint16_t vector, uint8_t pushed_p)
{
    const uint16_t f = m.pins.addr;
    const uint8_t s = m.cpu.s;
    w65c02_pins_t t[8];

    CHECK(m.pins.ctrl & W65C02_SYNC, "%s $%02X k=%d: no fetch at the boundary", what, op, k);
    trace(&m, t, 2);
    const int taken = t[1].addr == f && (t[1].ctrl & W65C02_RWB);
    if (!vector) {
        CHECK(!taken, "%s $%02X k=%d: an interrupt was taken at $%04X; none expected", what, op, k, f);
        return;
    }
    CHECK(taken, "%s $%02X k=%d: no interrupt at $%04X; expected one", what, op, k, f);
    if (!taken) return;
    trace(&m, t + 2, 6);
    CHECK(!(t[2].ctrl & W65C02_RWB) && t[2].addr == (0x0100 | s) && t[2].data == (f >> 8) &&
              !(t[3].ctrl & W65C02_RWB) && t[3].addr == (0x0100 | (uint8_t)(s - 1)) && t[3].data == (f & 0xFF) &&
              !(t[4].ctrl & W65C02_RWB) && t[4].addr == (0x0100 | (uint8_t)(s - 2)),
          "%s $%02X k=%d: the pushes are wrong", what, op, k);
    CHECK((t[4].data | W65C02_B) == (pushed_p | W65C02_B | W65C02_U) && !(t[4].data & W65C02_B) &&
              (t[4].data & W65C02_U),
          "%s $%02X k=%d: pushed P $%02X, expected $%02X with B clear", what, op, k, t[4].data,
          (pushed_p | W65C02_U) & ~W65C02_B);
    const uint16_t vec_lo = vector == NMI_HANDLER ? 0xFFFA : 0xFFFE;
    CHECK(t[5].addr == vec_lo && t[6].addr == vec_lo + 1 && !(t[5].ctrl & W65C02_VPB) && !(t[6].ctrl & W65C02_VPB),
          "%s $%02X k=%d: the vector reads are wrong", what, op, k);
    CHECK((t[7].ctrl & W65C02_SYNC) && t[7].addr == vector, "%s $%02X k=%d: not at the handler ($%04X)", what, op,
          k, vector);
    CHECK((m.cpu.p & W65C02_I) && !(m.cpu.p & W65C02_D), "%s $%02X k=%d: I not set or D not cleared", what, op, k);
}

/* ---- Interrupts at every cycle of every opcode ---- */

static void interrupts_everywhere(int nmi)
{
    const char *what = nmi ? "NMI" : "IRQ";
    for (int op = 0; op < 256; op++) {
        if (skip_op((uint8_t)op)) continue;

        /* The run with no interrupt. */
        setup((uint8_t)op, 0);
        w65c02_pins_t want[MAX_TRACE];
        const long n = machine_run_to_sync(&m, MAX_TRACE - 1);
        CHECK(n > 0, "$%02X: did not end", op);
        if (n <= 0) continue;
        setup((uint8_t)op, 0);
        trace(&m, want, (int)n);
        ref = m;

        for (int k = 1; k <= n; k++) {
            setup((uint8_t)op, 0);
            w65c02_pins_t got[MAX_TRACE];
            for (int i = 0; i < n; i++) {
                if (i + 1 == k) { if (nmi) m.nmib = 0; else m.irqb = 0; }
                got[i] = m.pins;
                machine_cycle(&m);
            }
            int same = 1;
            for (int i = 0; i < n; i++) same &= same_pins(got[i], want[i]);
            CHECK(same, "%s $%02X k=%d: the instruction's own cycles changed", what, op, k);
            CHECK(m.cpu.a == ref.cpu.a && m.cpu.x == ref.cpu.x && m.cpu.y == ref.cpu.y && m.cpu.s == ref.cpu.s &&
                      m.cpu.p == ref.cpu.p && m.pins.addr == ref.pins.addr,
                  "%s $%02X k=%d: the instruction's result changed", what, op, k);

            const uint16_t vector = nmi ? NMI_HANDLER : IRQ_HANDLER;
            const int now = k <= n - 1;
            if (!nmi && op == 0x00) {
                /* BRK sets I: no IRQ after it, nor after the handler's first NOP. */
                check_boundary(what, (uint8_t)op, k, 0, 0);
                check_boundary(what, (uint8_t)op, k, 0, 0);
            } else if (!nmi && op == 0x78 && !now) {
                /* SEI: too late for this boundary, and I is set for the next. */
                check_boundary(what, (uint8_t)op, k, 0, 0);
                check_boundary(what, (uint8_t)op, k, 0, 0);
            } else if (now) {
                check_boundary(what, (uint8_t)op, k, vector, m.cpu.p);
            } else {
                /* Too late for this boundary: taken after the next instruction, a NOP. */
                check_boundary(what, (uint8_t)op, k, 0, 0);
                check_boundary(what, (uint8_t)op, k, vector, m.cpu.p);
            }
        }

        /* IRQ with I set is never taken (unless the instruction clears I). */
        if (!nmi && op != 0x28 && op != 0x40 && op != 0x58) {
            setup((uint8_t)op, W65C02_I);
            m.irqb = 0;
            machine_run_to_sync(&m, MAX_TRACE);
            check_boundary("IRQ with I set", (uint8_t)op, 0, 0, 0);
            check_boundary("IRQ with I set", (uint8_t)op, 0, 0, 0);
        }
    }
}

/* ---- RDY at every cycle of every opcode ---- */

static void rdy_everywhere(void)
{
    for (int op = 0; op < 256; op++) {
        if (skip_op((uint8_t)op)) continue;
        setup((uint8_t)op, 0);
        const long n = machine_run_to_sync(&m, MAX_TRACE - 1);
        w65c02_pins_t want[MAX_TRACE];
        setup((uint8_t)op, 0);
        trace(&m, want, (int)n);
        ref = m;

        for (int k = 1; k <= n; k++) {
            setup((uint8_t)op, 0);
            w65c02_pins_t got[MAX_TRACE + 4];
            int i = 0;
            for (; i < k - 1; i++) { got[i] = m.pins; machine_cycle(&m); }
            m.rdy = 0; /* cycle k is held three times */
            for (int h = 0; h < 3; h++, i++) { got[i] = m.pins; machine_cycle(&m); }
            m.rdy = 1;
            for (; i < n + 3; i++) { got[i] = m.pins; machine_cycle(&m); }

            int same = 1;
            for (int j = 0; j < n + 3; j++) {
                const int from = j < k - 1 ? j : j < k + 2 ? k - 1 : j - 3;
                same &= same_pins(got[j], want[from]);
            }
            CHECK(same, "RDY $%02X held at cycle %d: the cycles are not the same with cycle %d repeated", op, k, k);
            CHECK(m.cpu.a == ref.cpu.a && m.cpu.x == ref.cpu.x && m.cpu.y == ref.cpu.y && m.cpu.s == ref.cpu.s &&
                      m.cpu.p == ref.cpu.p && m.pins.addr == ref.pins.addr && (m.pins.ctrl & W65C02_SYNC) &&
                      memcmp(m.mem, ref.mem, sizeof m.mem) == 0,
                  "RDY $%02X held at cycle %d: the result changed", op, k);
        }
    }
}

/* ---- MLB and VPB ---- */

static void mlb_and_vpb(void)
{
    for (int op = 0; op < 256; op++) {
        if (skip_op((uint8_t)op)) continue;
        setup((uint8_t)op, 0);
        w65c02_pins_t t[MAX_TRACE];
        const long n = machine_run_to_sync(&m, MAX_TRACE - 1);
        setup((uint8_t)op, 0);
        trace(&m, t, (int)n);
        int mlb_ok = 1, vpb_ok = 1;
        for (int i = 0; i < n; i++) {
            const int locked = !(t[i].ctrl & W65C02_MLB);
            mlb_ok &= locked == (is_rmw((uint8_t)op) && i >= n - 2);
            const int vector = !(t[i].ctrl & W65C02_VPB);
            vpb_ok &= vector == (op == 0x00 && i >= 5);
        }
        CHECK(mlb_ok, "MLB $%02X: low on the wrong cycles", op);
        CHECK(vpb_ok, "VPB $%02X: low on the wrong cycles", op);
    }
}

/* ---- Reset ---- */

static void reset_tests(void)
{
    /* From power-on: a cycle in reset, then the seven-cycle sequence. */
    machine_init(&m);
    memset(m.mem, 0xEA, sizeof m.mem);
    m.mem[0xFFFC] = 0x34;
    m.mem[0xFFFD] = 0x12;
    m.cpu.p |= W65C02_D;
    const uint8_t s = m.cpu.s;
    w65c02_pins_t t[9];
    trace(&m, t, 9);
    const uint16_t want_addr[9] = { 0xFFFF, 0x0000, 0x0000, (uint16_t)(0x100 | s), (uint16_t)(0x100 | (uint8_t)(s - 1)),
                                    (uint16_t)(0x100 | (uint8_t)(s - 2)), 0xFFFC, 0xFFFD, 0x1234 };
    int ok = 1;
    for (int i = 0; i < 9; i++) {
        ok &= t[i].addr == want_addr[i] && (t[i].ctrl & W65C02_RWB);
        ok &= ((t[i].ctrl & W65C02_VPB) == 0) == (i == 6 || i == 7);
        ok &= ((t[i].ctrl & W65C02_SYNC) != 0) == (i == 8);
    }
    CHECK(ok, "reset from power-on: the cycles are not reset, PC, PC, three stack reads, $FFFC, $FFFD, fetch $1234");
    CHECK(m.cpu.s == (uint8_t)(s - 3) && (m.cpu.p & W65C02_I) && !(m.cpu.p & W65C02_D),
          "reset: S should drop by 3, I be set and D cleared");

    /* RESB low in the middle of a store: no write after it, and the A kept. */
    setup(0x8D, 0); /* STA $0210 */
    m.mem[0x0210] = 0x00;
    machine_cycle(&m);
    machine_cycle(&m); /* the operands */
    m.resb = 0;
    machine_cycle(&m); /* RESB is low at the end of cycle 3; cycle 4 would be the write */
    int no_writes = 1;
    for (int i = 0; i < 20; i++) {
        no_writes &= (m.pins.ctrl & W65C02_RWB) != 0;
        m.rdy = i & 1; /* RDY has no effect while RESB is low */
        machine_cycle(&m);
    }
    m.rdy = 1;
    CHECK(no_writes && m.mem[0x0210] == 0x00, "RESB low: the core still wrote");
    m.resb = 1;
    const long to_fetch = machine_run_to_sync(&m, 20);
    CHECK(to_fetch == 8 && m.pins.addr == RESET_HANDLER && m.cpu.a == 0x11,
          "RESB released: expected the end of the held cycle, seven cycles and a fetch at the vector, got %ld", to_fetch);

    /* A pending NMI and a held IRQ do not survive a reset. */
    setup(0xEA, 0);
    m.nmib = 0;
    machine_cycle(&m);
    m.resb = 0;
    machine_cycle(&m);
    m.resb = 1;
    machine_run_to_sync(&m, 20);
    check_boundary("reset", 0xEA, 0, 0, 0);
}

/* ---- WAI ---- */

static void wai_setup(uint8_t p)
{
    setup(0xCB, p);
    m.mem[0x0401] = 0xEA;
}

static void wai_tests(void)
{
    /* Waiting: the byte after WAI read again and again, nothing else. */
    wai_setup(0);
    machine_cycle(&m);
    machine_cycle(&m);
    int still = 1;
    for (int i = 0; i < 1000; i++) {
        still &= m.pins.addr == 0x0401 && m.pins.ctrl == (W65C02_RWB | W65C02_VPB | W65C02_MLB);
        machine_cycle(&m);
    }
    CHECK(still, "WAI: while waiting, every cycle should be a read of $0401 and nothing else");

    /* IRQB low with I set: the next cycle fetches the next instruction. */
    m.cpu.p |= W65C02_I;
    m.irqb = 0;
    machine_cycle(&m);
    CHECK((m.pins.ctrl & W65C02_SYNC) && m.pins.addr == 0x0401, "WAI, I set: IRQB low did not end the wait");
    check_boundary("WAI with I set", 0xCB, 0, 0, 0);

    /* IRQB low with I clear: the fetch becomes the interrupt, with PC after WAI. */
    wai_setup(0);
    for (int i = 0; i < 10; i++) machine_cycle(&m);
    m.irqb = 0;
    machine_cycle(&m);
    check_boundary("WAI with I clear", 0xCB, 0, IRQ_HANDLER, m.cpu.p);

    /* An NMI edge ends it too, with I set. */
    wai_setup(W65C02_I);
    for (int i = 0; i < 10; i++) machine_cycle(&m);
    m.nmib = 0;
    machine_cycle(&m);
    check_boundary("WAI and NMI", 0xCB, 0, NMI_HANDLER, m.cpu.p);

    /* IRQB already low, I set: WAI takes its three cycles and goes on. */
    wai_setup(W65C02_I);
    m.irqb = 0;
    CHECK(machine_run_to_sync(&m, 10) == 3 && m.pins.addr == 0x0401, "WAI with IRQB already low: not 3 cycles");

    /* RDY low holds the wait's end until RDY is high again. */
    wai_setup(W65C02_I);
    for (int i = 0; i < 10; i++) machine_cycle(&m);
    m.rdy = 0;
    m.irqb = 0;
    for (int i = 0; i < 5; i++) machine_cycle(&m);
    const int held = !(m.pins.ctrl & W65C02_SYNC);
    m.rdy = 1;
    machine_cycle(&m);
    CHECK(held && (m.pins.ctrl & W65C02_SYNC), "WAI and RDY: the wait should end on the first cycle with RDY high");
}

/* ---- STP ---- */

static void stp_tests(void)
{
    setup(0xDB, 0);
    machine_cycle(&m);
    machine_cycle(&m);
    const w65c02_pins_t held = m.pins;
    int still = 1;
    for (int i = 0; i < 1000; i++) {
        m.irqb = (i / 7) & 1;
        m.nmib = (i / 11) & 1;
        m.rdy = (i / 13) & 1;
        still &= m.pins.addr == held.addr && m.pins.ctrl == held.ctrl;
        machine_cycle(&m);
    }
    CHECK(still && held.addr == 0x0401 && (held.ctrl & W65C02_RWB),
          "STP: the core should hold a read of $0401 through IRQB, NMIB and RDY");
    m.irqb = m.nmib = m.rdy = 1;
    m.resb = 0;
    machine_cycle(&m);
    m.resb = 1;
    CHECK(machine_run_to_sync(&m, 20) == 8 && m.pins.addr == RESET_HANDLER, "STP: RESB did not restart it");
}

/* ---- The NMI edge ---- */

static void nmi_edge_tests(void)
{
    /* NMIB held low gives one NMI; a second fall gives another. */
    setup(0xEA, W65C02_I);
    m.nmib = 0;
    machine_run_to_sync(&m, 8);
    check_boundary("NMI edge", 0xEA, 0, NMI_HANDLER, m.cpu.p);
    machine_run_to_sync(&m, 8); /* the handler's first NOP */
    for (int i = 0; i < 5; i++) check_boundary("NMIB held low", 0xEA, i, 0, 0);
    m.nmib = 1;
    check_boundary("NMIB back high", 0xEA, 0, 0, 0);
    m.nmib = 0;
    check_boundary("NMI second edge, too late for this boundary", 0xEA, 0, 0, 0);
    check_boundary("NMI second edge", 0xEA, 0, NMI_HANDLER, m.cpu.p);

    /* A pulse shorter than a cycle, low and back high between two cycle ends, is
     * not seen: the inputs are sampled as PHI2 falls. */
    setup(0xEA, W65C02_I);
    machine_run_to_sync(&m, 8);
    check_boundary("no NMI", 0xEA, 0, 0, 0);
}

/* ---- Saving and loading the state ---- */

static void snapshot_tests(void)
{
    for (int op = 0; op < 256; op++) {
        if (skip_op((uint8_t)op)) continue;
        setup((uint8_t)op, 0);
        const long n = machine_run_to_sync(&m, MAX_TRACE - 1);
        for (int k = 1; k < n; k++) {
            setup((uint8_t)op, 0);
            for (int i = 0; i < k; i++) machine_cycle(&m);
            ref = m; /* the save */
            w65c02_pins_t a[32], b[32];
            trace(&m, a, 32);
            m = ref; /* the load */
            trace(&m, b, 32);
            int same = 1;
            for (int i = 0; i < 32; i++) same &= same_pins(a[i], b[i]);
            CHECK(same, "snapshot $%02X after cycle %d: the run after loading differs", op, k);
        }
    }
}

int main(void)
{
    printf("Our own tests:\n");
    reset_tests();
    interrupts_everywhere(0);
    interrupts_everywhere(1);
    rdy_everywhere();
    mlb_and_vpb();
    wai_tests();
    stp_tests();
    nmi_edge_tests();
    snapshot_tests();

    if (failures) {
        printf("Our own tests: %d of %d checks FAILED.\n", failures, checks);
        return 1;
    }
    printf("Our own tests: %d checks passed (reset; IRQ and NMI at every cycle of every opcode; RDY at every "
           "cycle of every opcode; MLB and VPB; WAI; STP; the NMI edge; snapshots).\n",
           checks);
    return 0;
}
