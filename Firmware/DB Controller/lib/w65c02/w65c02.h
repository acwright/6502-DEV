/*
 * w65c02.h: a W65C02S, one clock cycle at a time.
 *
 * Plain C. No Arduino header, no allocation, no callbacks, no waiting. The same
 * source runs on the Teensy 4.1 and on a desktop.
 *
 * THE CYCLE
 *
 * The core is a chip with pins. Each call of w65c02_tick() is one clock cycle:
 *
 *     w65c02_pins_t pins = w65c02_init(&cpu);       // the first cycle's outputs
 *     for (;;) {
 *         if (pins.ctrl & W65C02_RWB) pins.data = read(pins.addr);
 *         else                        write(pins.addr, pins.data);
 *         pins.ctrl = (pins.ctrl & W65C02_OUTPUTS) | inputs();  // IRQB NMIB RDY RESB
 *         pins = w65c02_tick(&cpu, pins);           // end this cycle, start the next
 *     }
 *
 * The pins handed to w65c02_tick() are the cycle that is ending: its address and
 * direction as the core gave them, the byte read (on a read cycle), and the four
 * inputs as they stood when PHI2 fell. What comes back is the next cycle: its
 * address, its direction, SYNC, VPB, MLB, and the byte to write on a write cycle.
 * On a real bus, the address and RWB go out while PHI2 is low, the data moves
 * while PHI2 is high, and the byte read is taken as PHI2 falls.
 *
 * Every cycle is a bus cycle, the dummy accesses included, at the address and in
 * the direction that Tom Harte's wdc65c02 suite gives for it; the tests in
 * test/cpu/ check every one. Where the data sheet says otherwise, the data sheet
 * wins, and the tests' README lists each case. A card on the far side sees the
 * same accesses, in the same order, as it would from the chip. Repeats happen
 * only where the chip repeats an access: while RDY is low, or WAI or STP waits.
 *
 * THE INPUTS
 *
 * Each input bit is the pin's level: 1 is high. IRQB, NMIB and RESB are active
 * low, as on the chip; RDY is active high.
 *
 *   RESB  low: the core abandons what it was doing and reads, at the address it
 *         had, until RESB is high again. Then the seven-cycle reset sequence runs
 *         and the program starts at the vector at $FFFC. I is set and D cleared;
 *         A, X, Y and the other flags are left as they were. RDY has no effect
 *         while RESB is low. w65c02_init() leaves the core in reset, so RESB need
 *         not be held low for the first cycles, though it may be.
 *   RDY   low: the cycle is held, read or write. The same pins come back and
 *         nothing inside moves, so the address, RWB and the write data stay on
 *         the bus until a cycle ends with RDY high.
 *   IRQB  a level. Sampled at the end of every cycle. If it is low with I clear
 *         at the end of an instruction's second-to-last cycle, the interrupt
 *         sequence follows the instruction.
 *   NMIB  an edge. A fall from high to low, seen at the end of any cycle, is
 *         held until the core takes it at the end of an instruction.
 *
 * BRK followed by an interrupt: BRK runs, then the interrupt (the data sheet's
 * caveats, table 7-1). An NMI never takes over a BRK or IRQ already started.
 *
 * WAI waits, in its third cycle, until IRQB is low or an NMI edge comes. With I
 * set, IRQB ends the wait and the next instruction runs. While it waits, the
 * cycle repeats as a read of the byte after WAI. The chip also pulls its RDY pin
 * low while it waits; the core has no such output.
 *
 * STP repeats its third cycle, a read of the byte after STP, until RESB.
 *
 * THE OUTPUTS
 *
 *   RWB   1 = read, 0 = write.
 *   SYNC  1 during an opcode fetch.
 *   VPB   0 while an interrupt or reset vector is read.
 *   MLB   0 during the modify and write cycles of ASL, DEC, INC, LSR, ROL, ROR,
 *         TRB and TSB on memory, the list in the data sheet (section 3.5).
 *
 * VPB and MLB are not on the AC6502's bus. They are here because the chip has
 * them and they cost nothing.
 *
 * THE REGISTERS
 *
 * pc, a, x, y, s and p in w65c02_t are the registers. Read them at any time.
 * Set a, x, y, s or p only between instructions, that is, when the pins last
 * returned have SYNC high. To set the PC, call w65c02_jump(), which starts an
 * opcode fetch there. In p, bits 4 (B) and 5 are always 1: the chip has no
 * flip-flop for either, and BRK, PHP, an interrupt and the reset sequence each
 * decide what they push.
 *
 * SAVING AND LOADING
 *
 * w65c02_t is plain data, with no pointers in it. Copying the struct saves the
 * whole state, the cycle in progress and any interrupt waiting included; copying
 * it back loads it. Keep the pins the core last returned with it.
 * W65C02_STATE_VERSION changes whenever the struct's layout or meaning does.
 */
#ifndef W65C02_H
#define W65C02_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define W65C02_STATE_VERSION 1

/* The control pins, one bit each; a set bit is a high pin. */
#define W65C02_RWB  0x01u /* out: 1 read, 0 write */
#define W65C02_SYNC 0x02u /* out: 1 opcode fetch */
#define W65C02_VPB  0x04u /* out: 0 vector read */
#define W65C02_MLB  0x08u /* out: 0 memory lock */
#define W65C02_IRQB 0x10u /* in:  0 interrupt request */
#define W65C02_NMIB 0x20u /* in:  falling edge, non-maskable interrupt */
#define W65C02_RDY  0x40u /* in:  0 hold the cycle */
#define W65C02_RESB 0x80u /* in:  0 reset */

#define W65C02_OUTPUTS (W65C02_RWB | W65C02_SYNC | W65C02_VPB | W65C02_MLB)
#define W65C02_INPUTS  (W65C02_IRQB | W65C02_NMIB | W65C02_RDY | W65C02_RESB)

/* The status register's bits. */
#define W65C02_C 0x01u
#define W65C02_Z 0x02u
#define W65C02_I 0x04u
#define W65C02_D 0x08u
#define W65C02_B 0x10u
#define W65C02_U 0x20u
#define W65C02_V 0x40u
#define W65C02_N 0x80u

typedef struct w65c02_pins {
    uint16_t addr; /* A0-A15, out */
    uint8_t  data; /* D0-D7: out on a write, in on a read */
    uint8_t  ctrl; /* the W65C02_ pin bits above */
} w65c02_pins_t;

typedef struct w65c02 {
    /* The registers. */
    uint16_t pc;
    uint8_t  a, x, y, s, p;

    /* Inside the core: read them, but leave them alone. */
    uint8_t  ir;        /* the opcode being run; $00 during any interrupt sequence */
    uint16_t step;      /* the next cycle's place in its instruction */
    uint8_t  irq_kind;  /* during the $00 sequence: BRK, IRQ, NMI or reset */
    uint8_t  dl;        /* a byte read and kept for a later cycle */
    uint8_t  bal;       /* a pointer or base address's low byte */
    uint16_t ea;        /* the address being formed */
    uint8_t  poll;      /* an interrupt was due at the end of the last cycle */
    uint8_t  take_int;  /* the fetch in progress turns into an interrupt */
    uint8_t  nmi_edge;  /* an NMI edge is waiting to be taken */
    uint8_t  nmi_level; /* NMIB at the end of the last cycle */
    uint8_t  stopped;   /* STP has run */
    uint8_t  in_reset;  /* RESB is low, or the reset sequence has not finished */
    w65c02_pins_t pins; /* the cycle in progress */
    uint32_t cycles;    /* cycles ended, held ones included; wraps */
} w65c02_t;

/* Power on: the core is in reset, and the first cycle is a read. Returns its pins. */
w65c02_pins_t w65c02_init(w65c02_t *cpu);

/* End the cycle described by pins (the byte read and the inputs filled in) and
 * return the next one. */
w65c02_pins_t w65c02_tick(w65c02_t *cpu, w65c02_pins_t pins);

/* Abandon whatever is in progress and start an opcode fetch at pc. Ends a reset,
 * a WAI or an STP, and forgets an interrupt not yet taken. Returns the fetch's pins.
 * For loading a program and starting it, as a monitor's go command does. */
w65c02_pins_t w65c02_jump(w65c02_t *cpu, uint16_t pc);

/* The number of bytes an opcode takes, its operands included, for a
 * disassembler. BRK counts as two, as the data sheet has it: the byte after it
 * is skipped. */
uint8_t w65c02_length(uint8_t opcode);

#ifdef __cplusplus
}
#endif

#endif
