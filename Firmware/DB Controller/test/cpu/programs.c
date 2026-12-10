/*
 * The whole-program tests: Klaus Dormann's functional, extended-opcode and
 * interrupt tests, Bruce Clark's decimal test and AllSuiteA. Each runs on the
 * core cycle by cycle, from 64 KB of RAM.
 *
 * Usage: programs SUITE_DIR BUILD_DIR
 *   SUITE_DIR  AC6502-EMULATOR's test-suites/ (klaus/ and hmc/)
 *   BUILD_DIR  where run.sh assembled the interrupt test (its .bin and .lbl)
 *
 * Klaus's tests and AllSuiteA end in a trap: an instruction that jumps or
 * branches to itself. Success is a trap at one known address; any other trap
 * is a failure, and its address is the place to look in the test's listing.
 */
#include "machine.h"

static int failures;
static char suites[1024], build[1024];

static machine_t m;

#define PASS(...)  do { printf("  pass  "); printf(__VA_ARGS__); printf("\n"); } while (0)
#define FAIL(...)  do { failures++; printf("  FAIL  "); printf(__VA_ARGS__); printf("\n"); } while (0)

static const char *path(const char *dir, const char *file)
{
    static char buf[2048];
    snprintf(buf, sizeof buf, "%s/%s", dir, file);
    return buf;
}

static int load_image(const char *file)
{
    machine_init(&m);
    if (machine_load(&m, file, 0, 1) < 0) {
        FAIL("%s is missing or not a 64 KB image (see the README to fetch or build it)", file);
        return 0;
    }
    return 1;
}

static void trap_test(const char *name, const char *file, uint16_t success, uint16_t test_case)
{
    if (!load_image(file)) return;
    machine_jump(&m, 0x0400);
    long at = machine_run_to_trap(&m, 400000000ull);
    if (at == (long)success) {
        PASS("%s: success at $%04X, %llu cycles", name, success, (unsigned long long)m.cycles);
    } else if (at < 0) {
        FAIL("%s: no trap after %llu cycles", name, (unsigned long long)m.cycles);
    } else {
        FAIL("%s: trapped at $%04X in test case $%02X (success is $%04X)", name, (unsigned)at, m.mem[test_case],
             success);
    }
}

/* A value from a flat JSON object of name: number, as the decimal test's
 * symbols file is. */
static long json_symbol(const char *json, const char *name)
{
    char key[64];
    snprintf(key, sizeof key, "\"%s\"", name);
    const char *at = strstr(json, key);
    if (!at) return -1;
    at = strchr(at + strlen(key), ':');
    return at ? strtol(at + 1, NULL, 10) : -1;
}

static void decimal_test(void)
{
    const char *file = path(suites, "klaus/65C02_decimal_test.bin");
    if (!load_image(file)) return;

    char json[4096] = { 0 };
    FILE *f = fopen(path(suites, "klaus/65C02_decimal_test.symbols.json"), "rb");
    if (!f || fread(json, 1, sizeof json - 1, f) == 0) {
        if (f) fclose(f);
        FAIL("decimal test: its symbols file is missing");
        return;
    }
    fclose(f);
    const long test = json_symbol(json, "TEST"), done = json_symbol(json, "DONE"), error = json_symbol(json, "ERROR");
    if (test < 0 || done < 0 || error < 0) {
        FAIL("decimal test: TEST, DONE or ERROR missing from the symbols file");
        return;
    }

    machine_jump(&m, (uint16_t)test);
    long at = machine_run_to_trap(&m, 400000000ull);
    if (at != done) {
        FAIL("decimal test: trapped at $%04lX, not DONE ($%04lX)", at, done);
    } else if (m.mem[error] != 0) {
        FAIL("decimal test: ERROR is %u, with N1=$%02X N2=$%02X carry-in=%u", m.mem[error],
             m.mem[json_symbol(json, "N1")], m.mem[json_symbol(json, "N2")], m.cpu.y);
    } else {
        PASS("Bruce Clark's decimal test, 65C02 build: every pair of bytes, both carries, %llu cycles",
             (unsigned long long)m.cycles);
    }
}

static void allsuitea(void)
{
    machine_init(&m);
    if (machine_load(&m, path(suites, "hmc/AllSuiteA.bin"), 0x4000, 0) <= 0) {
        FAIL("AllSuiteA: hmc/AllSuiteA.bin is missing");
        return;
    }
    machine_jump(&m, 0x4000);
    long at = machine_run_to_trap(&m, 10000000ull);
    if (at < 0) FAIL("AllSuiteA: no trap");
    else if (m.mem[0x0210] != 0xFF) FAIL("AllSuiteA: test $%02X failed (see AllSuiteA.asm)", m.mem[0x0210]);
    else PASS("AllSuiteA: all fourteen tests, %llu cycles", (unsigned long long)m.cycles);
}

/* ---- The interrupt test ---- */

static long labels_find(const char *labels, const char *name)
{
    char key[64];
    snprintf(key, sizeof key, " .%s\n", name);
    const char *at = strstr(labels, key);
    if (!at) return -1;
    while (at > labels && at[-1] != '\n') at--;
    unsigned value;
    return sscanf(at, "al %x", &value) == 1 ? (long)value : -1;
}

static int load_interrupt_test(char *labels, size_t size)
{
    if (!load_image(path(build, "6502_interrupt_test.bin"))) return 0;
    FILE *f = fopen(path(build, "6502_interrupt_test.lbl"), "rb");
    size_t n = f ? fread(labels, 1, size - 1, f) : 0;
    if (f) fclose(f);
    labels[n] = 0;
    if (n == 0) {
        FAIL("interrupt test: its label file is missing");
        return 0;
    }
    m.port_on = 1;
    return 1;
}

/* Run until the core sits in WAI: no fetch for 1,000 cycles. Returns 1 if it
 * does, with the address it holds checked. */
static int wait_in_wai(const char *name)
{
    long since_fetch = 0;
    uint16_t wai_at = 0;
    for (long i = 0; i < 100000 && since_fetch < 1000; i++) {
        if (m.pins.ctrl & W65C02_SYNC) {
            since_fetch = 0;
            wai_at = m.pins.addr;
        } else {
            since_fetch++;
        }
        machine_cycle(&m);
    }
    if (since_fetch < 1000) {
        FAIL("%s: the core never stopped in WAI", name);
        return 0;
    }
    if (m.mem[wai_at] != 0xCB || m.pins.addr != (uint16_t)(wai_at + 1) || !(m.pins.ctrl & W65C02_RWB)) {
        FAIL("%s: stopped, but not in WAI at $%04X reading $%04X", name, wai_at, (uint16_t)(wai_at + 1));
        return 0;
    }
    return 1;
}

static void interrupt_test(void)
{
    static char labels[65536];
    if (!load_interrupt_test(labels, sizeof labels)) return;

    const long start = labels_find(labels, "start"), success = labels_find(labels, "int_success");
    const long wai_set = labels_find(labels, "wai_i_set"), wai_set_ok = labels_find(labels, "wai_i_set_success");
    const long wai_clr = labels_find(labels, "wai_i_clear"), wai_clr_ok = labels_find(labels, "wai_i_clear_success");
    const long stp = labels_find(labels, "stp_test"), res_trap = labels_find(labels, "res_trap");
    if (start < 0 || success < 0 || wai_set < 0 || wai_set_ok < 0 || wai_clr < 0 || wai_clr_ok < 0 || stp < 0 ||
        res_trap < 0) {
        FAIL("interrupt test: a label is missing from its label file");
        return;
    }

    /* The automatic part: IRQ and NMI through the feedback port, then all three
     * of NMI, IRQ and BRK at once. */
    machine_jump(&m, (uint16_t)start);
    long at = machine_run_to_trap(&m, 10000000ull);
    if (at == success) {
        PASS("Klaus Dormann's interrupt test: IRQ, NMI, BRK and all three at once, %llu cycles "
             "(order NMI %u, IRQ %u, BRK %u)",
             (unsigned long long)m.cycles, m.mem[0x200], m.mem[0x201], m.mem[0x202]);
    } else {
        FAIL("interrupt test: trapped at $%04lX (success is $%04lX); see build/6502_interrupt_test.lst", at, success);
    }

    /* The manual part, done as its comments say: enter at the test, tie IRQ low
     * once the core sits in WAI, release it when the PC moves on. */
    for (int i_clear = 0; i_clear <= 1; i_clear++) {
        const char *name = i_clear ? "WAI with I clear" : "WAI with I set";
        m.port = 0;
        machine_jump(&m, (uint16_t)(i_clear ? wai_clr : wai_set));
        if (!wait_in_wai(name)) continue;
        m.irqb = 0;
        const int woke_next = machine_run_to_sync(&m, 1) == 1;
        m.irqb = 1;
        at = machine_run_to_trap(&m, 100000ull);
        const long want = i_clear ? wai_clr_ok : wai_set_ok;
        if (!woke_next) FAIL("%s: IRQB low did not bring a fetch on the next cycle", name);
        else if (at != want) FAIL("%s: trapped at $%04lX (success is $%04lX)", name, at, want);
        else PASS("Klaus Dormann's manual test, %s: woken on the next cycle, %s", name,
                  i_clear ? "the IRQ handler ran" : "no interrupt taken");
    }

    /* STP: it stops; then only RESB brings it back, to the reset vector. */
    m.port = 0;
    machine_jump(&m, (uint16_t)stp);
    long since_fetch = 0;
    for (long i = 0; i < 2000; i++) {
        since_fetch = (m.pins.ctrl & W65C02_SYNC) ? 0 : since_fetch + 1;
        machine_cycle(&m);
    }
    const w65c02_pins_t held = m.pins;
    int same = 1;
    m.irqb = 0;
    m.nmib = 0;
    for (int i = 0; i < 1000; i++) {
        machine_cycle(&m);
        same &= m.pins.addr == held.addr && m.pins.ctrl == held.ctrl;
    }
    m.irqb = m.nmib = 1;
    m.resb = 0;
    machine_cycle(&m);
    machine_cycle(&m);
    m.resb = 1;
    at = machine_run_to_trap(&m, 1000ull);
    if (since_fetch < 1000 || !same) FAIL("manual STP test: the core did not stay stopped");
    else if (at != res_trap) FAIL("manual STP test: after RESB, trapped at $%04lX, not res_trap ($%04lX)", at, res_trap);
    else PASS("Klaus Dormann's manual STP test: stopped through IRQB and NMIB, and RESB brought it to the reset vector");
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: programs SUITE_DIR BUILD_DIR\n");
        return 2;
    }
    snprintf(suites, sizeof suites, "%s", argv[1]);
    snprintf(build, sizeof build, "%s", argv[2]);

    printf("Whole programs:\n");
    trap_test("Klaus Dormann's functional test", path(suites, "klaus/6502_functional_test.bin"), 0x3469, 0x0200);
    trap_test("Klaus Dormann's 65C02 extended opcodes test", path(suites, "klaus/65C02_extended_opcodes_test.bin"),
              0x24F1, 0x0202);
    decimal_test();
    allsuitea();
    interrupt_test();

    if (failures) {
        printf("Whole programs: %d FAILED.\n", failures);
        return 1;
    }
    printf("Whole programs: all passed.\n");
    return 0;
}
