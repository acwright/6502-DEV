/*
 * w65c02.c: a W65C02S, one clock cycle at a time. The interface is in w65c02.h.
 *
 * HOW IT IS BUILT
 *
 * Every opcode has an addressing program (a mode below) and an operation. The
 * program is the instruction's bus cycles, one case per cycle; the operation is
 * the arithmetic, done in the cycle that has the operand. `step` holds the
 * program and the place in it, so one switch finds the cycle to end.
 *
 * Each case ends one cycle and starts the next. It takes the byte the ending
 * cycle read (d), and sets the pins for the cycle that follows. A case that
 * ends the instruction calls fetch(), which starts the next opcode fetch.
 *
 * Cycle 1 of every instruction is the opcode fetch; S(mode, n) is the case that
 * ends cycle n + 1 and starts cycle n + 2.
 *
 * THE INTERRUPT POLL
 *
 * At the end of every cycle the core notes whether an interrupt is due (`poll`):
 * an NMI edge waiting, or IRQB low with I clear. fetch() is given the note from
 * the cycle before the last one, the instruction's second-to-last cycle, and if
 * it was set, the fetch that follows becomes the interrupt sequence. That is the
 * 6502's own timing, and it is why an interrupt waits one more instruction after
 * CLI, and is taken straight after an RTI that clears I.
 */
#include "w65c02.h"

#define RWB  W65C02_RWB
#define SYNC W65C02_SYNC
#define VPB  W65C02_VPB
#define MLB  W65C02_MLB

#define FC W65C02_C
#define FZ W65C02_Z
#define FI W65C02_I
#define FD W65C02_D
#define FB W65C02_B
#define FU W65C02_U
#define FV W65C02_V
#define FN W65C02_N

/* The addressing programs. */
enum {
    M_FETCH,                 /* the opcode fetch, the first cycle of every instruction */
    M_IMP,                   /* implied and accumulator: 2 cycles */
    M_NOP1,                  /* the 1-cycle undefined NOPs */
    M_IMM,                   /* # */
    M_ZP_R, M_ZP_W, M_ZP_M,  /* zp: read, write, read-modify-write */
    M_ZPX_R, M_ZPX_W, M_ZPX_M,
    M_ZPY_R, M_ZPY_W,
    M_ABS_R, M_ABS_W, M_ABS_M,
    M_ABX_R, M_ABX_W, M_ABX_M,
    M_ABY_R, M_ABY_W,
    M_IZX_R, M_IZX_W,        /* (zp,x) */
    M_IZY_R, M_IZY_W,        /* (zp),y */
    M_IZP_R, M_IZP_W,        /* (zp) */
    M_JMP, M_JMPI, M_JMPIX,  /* JMP a, JMP (a), JMP (a,x) */
    M_JSR, M_RTS, M_RTI,
    M_BRK,                   /* BRK, IRQ, NMI and the end of the reset sequence */
    M_PUSH, M_PULL,
    M_BRANCH,                /* Bcc and BRA */
    M_BBX,                   /* BBR and BBS */
    M_WAI, M_STP,
    M_NOP4,                  /* $DC, $FC */
    M_NOP8,                  /* $5C */
    M_RESET,                 /* RESB low, and the reset sequence's first cycles */
    M_DECIMAL                /* the extra cycle of a decimal ADC or SBC */
};

/* The operations. */
enum {
    O_NONE,
    /* reads */
    O_LDA, O_LDX, O_LDY, O_ADC, O_SBC, O_AND, O_ORA, O_EOR,
    O_CMP, O_CPX, O_CPY, O_BIT, O_BITI, O_NOP,
    /* writes */
    O_STA, O_STX, O_STY, O_STZ,
    /* read-modify-write, on memory or, for the shifts, INC and DEC, on A */
    O_ASL, O_LSR, O_ROL, O_ROR, O_INC, O_DEC, O_TSB, O_TRB, O_RMB, O_SMB,
    /* implied */
    O_TAX, O_TXA, O_TAY, O_TYA, O_TSX, O_TXS, O_INX, O_INY, O_DEX, O_DEY,
    O_CLC, O_SEC, O_CLI, O_SEI, O_CLD, O_SED, O_CLV,
    /* stack */
    O_PHA, O_PHP, O_PHX, O_PHY, O_PLA, O_PLP, O_PLX, O_PLY
};

/* What the $00 sequence is doing. */
enum { K_BRK, K_IRQ, K_NMI, K_RESET };

#define S(mode, n) ((uint16_t)(((mode) << 3) | (n)))

typedef struct { uint8_t mode, op; } decode_t;

#define E(m, o) { M_##m, O_##o }
static const decode_t DECODE[256] = {
/*        x0              x1             x2             x3            x4             x5             x6             x7             x8            x9             xA            xB            xC              xD             xE             xF */
/* 0x */ E(BRK,NONE),   E(IZX_R,ORA), E(IMM,NOP),   E(NOP1,NOP), E(ZP_M,TSB),  E(ZP_R,ORA),  E(ZP_M,ASL),  E(ZP_M,RMB),  E(PUSH,PHP), E(IMM,ORA),   E(IMP,ASL),  E(NOP1,NOP), E(ABS_M,TSB),  E(ABS_R,ORA), E(ABS_M,ASL), E(BBX,NONE),
/* 1x */ E(BRANCH,NONE),E(IZY_R,ORA), E(IZP_R,ORA), E(NOP1,NOP), E(ZP_M,TRB),  E(ZPX_R,ORA), E(ZPX_M,ASL), E(ZP_M,RMB),  E(IMP,CLC),  E(ABY_R,ORA), E(IMP,INC),  E(NOP1,NOP), E(ABS_M,TRB),  E(ABX_R,ORA), E(ABX_M,ASL), E(BBX,NONE),
/* 2x */ E(JSR,NONE),   E(IZX_R,AND), E(IMM,NOP),   E(NOP1,NOP), E(ZP_R,BIT),  E(ZP_R,AND),  E(ZP_M,ROL),  E(ZP_M,RMB),  E(PULL,PLP), E(IMM,AND),   E(IMP,ROL),  E(NOP1,NOP), E(ABS_R,BIT),  E(ABS_R,AND), E(ABS_M,ROL), E(BBX,NONE),
/* 3x */ E(BRANCH,NONE),E(IZY_R,AND), E(IZP_R,AND), E(NOP1,NOP), E(ZPX_R,BIT), E(ZPX_R,AND), E(ZPX_M,ROL), E(ZP_M,RMB),  E(IMP,SEC),  E(ABY_R,AND), E(IMP,DEC),  E(NOP1,NOP), E(ABX_R,BIT),  E(ABX_R,AND), E(ABX_M,ROL), E(BBX,NONE),
/* 4x */ E(RTI,NONE),   E(IZX_R,EOR), E(IMM,NOP),   E(NOP1,NOP), E(ZP_R,NOP),  E(ZP_R,EOR),  E(ZP_M,LSR),  E(ZP_M,RMB),  E(PUSH,PHA), E(IMM,EOR),   E(IMP,LSR),  E(NOP1,NOP), E(JMP,NONE),   E(ABS_R,EOR), E(ABS_M,LSR), E(BBX,NONE),
/* 5x */ E(BRANCH,NONE),E(IZY_R,EOR), E(IZP_R,EOR), E(NOP1,NOP), E(ZPX_R,NOP), E(ZPX_R,EOR), E(ZPX_M,LSR), E(ZP_M,RMB),  E(IMP,CLI),  E(ABY_R,EOR), E(PUSH,PHY), E(NOP1,NOP), E(NOP8,NOP),   E(ABX_R,EOR), E(ABX_M,LSR), E(BBX,NONE),
/* 6x */ E(RTS,NONE),   E(IZX_R,ADC), E(IMM,NOP),   E(NOP1,NOP), E(ZP_W,STZ),  E(ZP_R,ADC),  E(ZP_M,ROR),  E(ZP_M,RMB),  E(PULL,PLA), E(IMM,ADC),   E(IMP,ROR),  E(NOP1,NOP), E(JMPI,NONE),  E(ABS_R,ADC), E(ABS_M,ROR), E(BBX,NONE),
/* 7x */ E(BRANCH,NONE),E(IZY_R,ADC), E(IZP_R,ADC), E(NOP1,NOP), E(ZPX_W,STZ), E(ZPX_R,ADC), E(ZPX_M,ROR), E(ZP_M,RMB),  E(IMP,SEI),  E(ABY_R,ADC), E(PULL,PLY), E(NOP1,NOP), E(JMPIX,NONE), E(ABX_R,ADC), E(ABX_M,ROR), E(BBX,NONE),
/* 8x */ E(BRANCH,NONE),E(IZX_W,STA), E(IMM,NOP),   E(NOP1,NOP), E(ZP_W,STY),  E(ZP_W,STA),  E(ZP_W,STX),  E(ZP_M,SMB),  E(IMP,DEY),  E(IMM,BITI),  E(IMP,TXA),  E(NOP1,NOP), E(ABS_W,STY),  E(ABS_W,STA), E(ABS_W,STX), E(BBX,NONE),
/* 9x */ E(BRANCH,NONE),E(IZY_W,STA), E(IZP_W,STA), E(NOP1,NOP), E(ZPX_W,STY), E(ZPX_W,STA), E(ZPY_W,STX), E(ZP_M,SMB),  E(IMP,TYA),  E(ABY_W,STA), E(IMP,TXS),  E(NOP1,NOP), E(ABS_W,STZ),  E(ABX_W,STA), E(ABX_W,STZ), E(BBX,NONE),
/* Ax */ E(IMM,LDY),    E(IZX_R,LDA), E(IMM,LDX),   E(NOP1,NOP), E(ZP_R,LDY),  E(ZP_R,LDA),  E(ZP_R,LDX),  E(ZP_M,SMB),  E(IMP,TAY),  E(IMM,LDA),   E(IMP,TAX),  E(NOP1,NOP), E(ABS_R,LDY),  E(ABS_R,LDA), E(ABS_R,LDX), E(BBX,NONE),
/* Bx */ E(BRANCH,NONE),E(IZY_R,LDA), E(IZP_R,LDA), E(NOP1,NOP), E(ZPX_R,LDY), E(ZPX_R,LDA), E(ZPY_R,LDX), E(ZP_M,SMB),  E(IMP,CLV),  E(ABY_R,LDA), E(IMP,TSX),  E(NOP1,NOP), E(ABX_R,LDY),  E(ABX_R,LDA), E(ABY_R,LDX), E(BBX,NONE),
/* Cx */ E(IMM,CPY),    E(IZX_R,CMP), E(IMM,NOP),   E(NOP1,NOP), E(ZP_R,CPY),  E(ZP_R,CMP),  E(ZP_M,DEC),  E(ZP_M,SMB),  E(IMP,INY),  E(IMM,CMP),   E(IMP,DEX),  E(WAI,NONE), E(ABS_R,CPY),  E(ABS_R,CMP), E(ABS_M,DEC), E(BBX,NONE),
/* Dx */ E(BRANCH,NONE),E(IZY_R,CMP), E(IZP_R,CMP), E(NOP1,NOP), E(ZPX_R,NOP), E(ZPX_R,CMP), E(ZPX_M,DEC), E(ZP_M,SMB),  E(IMP,CLD),  E(ABY_R,CMP), E(PUSH,PHX), E(STP,NONE), E(NOP4,NOP),   E(ABX_R,CMP), E(ABX_M,DEC), E(BBX,NONE),
/* Ex */ E(IMM,CPX),    E(IZX_R,SBC), E(IMM,NOP),   E(NOP1,NOP), E(ZP_R,CPX),  E(ZP_R,SBC),  E(ZP_M,INC),  E(ZP_M,SMB),  E(IMP,INX),  E(IMM,SBC),   E(IMP,NOP),  E(NOP1,NOP), E(ABS_R,CPX),  E(ABS_R,SBC), E(ABS_M,INC), E(BBX,NONE),
/* Fx */ E(BRANCH,NONE),E(IZY_R,SBC), E(IZP_R,SBC), E(NOP1,NOP), E(ZPX_R,NOP), E(ZPX_R,SBC), E(ZPX_M,INC), E(ZP_M,SMB),  E(IMP,SED),  E(ABY_R,SBC), E(PULL,PLX), E(NOP1,NOP), E(NOP4,NOP),   E(ABX_R,SBC), E(ABX_M,INC), E(BBX,NONE),
};
#undef E

static const uint8_t LENGTH[] = {
    [M_IMP] = 1, [M_NOP1] = 1, [M_IMM] = 2,
    [M_ZP_R] = 2, [M_ZP_W] = 2, [M_ZP_M] = 2,
    [M_ZPX_R] = 2, [M_ZPX_W] = 2, [M_ZPX_M] = 2, [M_ZPY_R] = 2, [M_ZPY_W] = 2,
    [M_ABS_R] = 3, [M_ABS_W] = 3, [M_ABS_M] = 3,
    [M_ABX_R] = 3, [M_ABX_W] = 3, [M_ABX_M] = 3, [M_ABY_R] = 3, [M_ABY_W] = 3,
    [M_IZX_R] = 2, [M_IZX_W] = 2, [M_IZY_R] = 2, [M_IZY_W] = 2, [M_IZP_R] = 2, [M_IZP_W] = 2,
    [M_JMP] = 3, [M_JMPI] = 3, [M_JMPIX] = 3, [M_JSR] = 3, [M_RTS] = 1, [M_RTI] = 1,
    [M_BRK] = 2, [M_PUSH] = 1, [M_PULL] = 1, [M_BRANCH] = 2, [M_BBX] = 3,
    [M_WAI] = 1, [M_STP] = 1, [M_NOP4] = 3, [M_NOP8] = 3,
};

uint8_t w65c02_length(uint8_t opcode)
{
    return LENGTH[DECODE[opcode].mode];
}

/* ---- The pins ---------------------------------------------------------- */

static inline void rd(w65c02_t *c, uint16_t addr)
{
    c->pins.addr = addr;
    c->pins.ctrl = RWB | VPB | MLB;
}

/* A read in a read-modify-write's modify cycle: MLB low. */
static inline void rd_locked(w65c02_t *c, uint16_t addr)
{
    c->pins.addr = addr;
    c->pins.ctrl = RWB | VPB;
}

static inline void rd_vector(w65c02_t *c, uint16_t addr)
{
    c->pins.addr = addr;
    c->pins.ctrl = RWB | MLB;
}

static inline void wr(w65c02_t *c, uint16_t addr, uint8_t data)
{
    c->pins.addr = addr;
    c->pins.data = data;
    c->pins.ctrl = VPB | MLB;
}

static inline void wr_locked(w65c02_t *c, uint16_t addr, uint8_t data)
{
    c->pins.addr = addr;
    c->pins.data = data;
    c->pins.ctrl = VPB;
}

/* End the instruction: the next cycle fetches an opcode at PC. If `take` is set,
 * that fetch becomes an interrupt sequence instead. */
static inline void fetch(w65c02_t *c, uint8_t take)
{
    c->take_int = take;
    c->pins.addr = c->pc;
    c->pins.ctrl = RWB | SYNC | VPB | MLB;
    c->step = S(M_FETCH, 0);
}

static inline uint16_t stack(const w65c02_t *c)
{
    return (uint16_t)(0x0100u | c->s);
}

/* ---- The operations ---------------------------------------------------- */

static inline void nz(w65c02_t *c, uint8_t v)
{
    c->p = (uint8_t)((c->p & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ));
}

static inline void compare(w65c02_t *c, uint8_t reg, uint8_t v)
{
    c->p = (uint8_t)((c->p & ~FC) | (reg >= v ? FC : 0));
    nz(c, (uint8_t)(reg - v));
}

/* ADC and SBC. Decimal mode follows Bruce Clark's account of the 65C02
 * ("Decimal Mode", 6502.org, appendix A): N and Z from the result, V as the
 * binary sum of the adjusted low nibble would set it, C from the decimal result.
 * Each returns 1 when the instruction takes the extra decimal cycle. */
static uint8_t adc(w65c02_t *c, uint8_t v)
{
    const unsigned carry = c->p & FC;
    const uint8_t a = c->a;

    if (!(c->p & FD)) {
        const unsigned sum = a + v + carry;
        const uint8_t r = (uint8_t)sum;
        c->p = (uint8_t)((c->p & ~(FC | FV)) | (sum > 0xFF ? FC : 0) | ((~(a ^ v) & (a ^ r) & 0x80) ? FV : 0));
        c->a = r;
        nz(c, r);
        return 0;
    }

    int lo = (a & 0x0F) + (v & 0x0F) + (int)carry;
    if (lo >= 0x0A) lo = ((lo + 0x06) & 0x0F) + 0x10;
    int sum = (a & 0xF0) + (v & 0xF0) + lo;
    const int sum_signed = (int)(int8_t)(a & 0xF0) + (int)(int8_t)(v & 0xF0) + lo;
    const uint8_t overflow = (sum_signed < -128 || sum_signed > 127) ? FV : 0;
    if (sum >= 0xA0) sum += 0x60;
    const uint8_t r = (uint8_t)sum;
    c->p = (uint8_t)((c->p & ~(FC | FV)) | (sum > 0xFF ? FC : 0) | overflow);
    c->a = r;
    nz(c, r);
    return 1;
}

static uint8_t sbc(w65c02_t *c, uint8_t v)
{
    const int carry = c->p & FC;
    const uint8_t a = c->a;
    const int diff = a - v + carry - 1;
    const uint8_t binary = (uint8_t)diff;
    const uint8_t flags = (uint8_t)((diff >= 0 ? FC : 0) | (((a ^ v) & (a ^ binary) & 0x80) ? FV : 0));

    c->p = (uint8_t)((c->p & ~(FC | FV)) | flags);
    if (!(c->p & FD)) {
        c->a = binary;
        nz(c, binary);
        return 0;
    }

    const int lo = (a & 0x0F) - (v & 0x0F) + carry - 1;
    int r = diff;
    if (r < 0) r -= 0x60;
    if (lo < 0) r -= 0x06;
    c->a = (uint8_t)r;
    nz(c, c->a);
    return 1;
}

/* A read instruction's operand has arrived. Returns 1 for the decimal cycle. */
static uint8_t op_read(w65c02_t *c, uint8_t v)
{
    switch (DECODE[c->ir].op) {
    case O_LDA: c->a = v; nz(c, v); break;
    case O_LDX: c->x = v; nz(c, v); break;
    case O_LDY: c->y = v; nz(c, v); break;
    case O_ADC: return adc(c, v);
    case O_SBC: return sbc(c, v);
    case O_AND: c->a &= v; nz(c, c->a); break;
    case O_ORA: c->a |= v; nz(c, c->a); break;
    case O_EOR: c->a ^= v; nz(c, c->a); break;
    case O_CMP: compare(c, c->a, v); break;
    case O_CPX: compare(c, c->x, v); break;
    case O_CPY: compare(c, c->y, v); break;
    case O_BIT:
        c->p = (uint8_t)((c->p & ~(FN | FV | FZ)) | (v & (FN | FV)) | ((c->a & v) ? 0 : FZ));
        break;
    case O_BITI: /* BIT #: Z only */
        c->p = (uint8_t)((c->p & ~FZ) | ((c->a & v) ? 0 : FZ));
        break;
    default: break; /* the undefined NOPs */
    }
    return 0;
}

static uint8_t op_write(const w65c02_t *c)
{
    switch (DECODE[c->ir].op) {
    case O_STA: return c->a;
    case O_STX: return c->x;
    case O_STY: return c->y;
    default:    return 0; /* STZ */
    }
}

static uint8_t op_modify(w65c02_t *c, uint8_t v)
{
    const uint8_t bit = (uint8_t)(1u << ((c->ir >> 4) & 7));
    uint8_t r;

    switch (DECODE[c->ir].op) {
    case O_ASL:
        c->p = (uint8_t)((c->p & ~FC) | (v >> 7));
        r = (uint8_t)(v << 1);
        break;
    case O_LSR:
        c->p = (uint8_t)((c->p & ~FC) | (v & 1));
        r = (uint8_t)(v >> 1);
        break;
    case O_ROL:
        r = (uint8_t)((v << 1) | (c->p & FC));
        c->p = (uint8_t)((c->p & ~FC) | (v >> 7));
        break;
    case O_ROR:
        r = (uint8_t)((v >> 1) | ((c->p & FC) << 7));
        c->p = (uint8_t)((c->p & ~FC) | (v & 1));
        break;
    case O_INC: r = (uint8_t)(v + 1); break;
    case O_DEC: r = (uint8_t)(v - 1); break;
    case O_TSB:
        c->p = (uint8_t)((c->p & ~FZ) | ((c->a & v) ? 0 : FZ));
        return (uint8_t)(v | c->a);
    case O_TRB:
        c->p = (uint8_t)((c->p & ~FZ) | ((c->a & v) ? 0 : FZ));
        return (uint8_t)(v & ~c->a);
    case O_RMB: return (uint8_t)(v & ~bit);
    case O_SMB: return (uint8_t)(v | bit);
    default:    return v;
    }
    nz(c, r);
    return r;
}

/* The data sheet's list of instructions that hold MLB low (section 3.5). */
static inline uint8_t locks(const w65c02_t *c)
{
    const uint8_t op = DECODE[c->ir].op;
    return op != O_RMB && op != O_SMB;
}

static void op_implied(w65c02_t *c)
{
    switch (DECODE[c->ir].op) {
    case O_TAX: c->x = c->a; nz(c, c->x); break;
    case O_TXA: c->a = c->x; nz(c, c->a); break;
    case O_TAY: c->y = c->a; nz(c, c->y); break;
    case O_TYA: c->a = c->y; nz(c, c->a); break;
    case O_TSX: c->x = c->s; nz(c, c->x); break;
    case O_TXS: c->s = c->x; break;
    case O_INX: c->x++; nz(c, c->x); break;
    case O_INY: c->y++; nz(c, c->y); break;
    case O_DEX: c->x--; nz(c, c->x); break;
    case O_DEY: c->y--; nz(c, c->y); break;
    case O_CLC: c->p &= (uint8_t)~FC; break;
    case O_SEC: c->p |= FC; break;
    case O_CLI: c->p &= (uint8_t)~FI; break;
    case O_SEI: c->p |= FI; break;
    case O_CLD: c->p &= (uint8_t)~FD; break;
    case O_SED: c->p |= FD; break;
    case O_CLV: c->p &= (uint8_t)~FV; break;
    case O_NOP: break;
    default:    c->a = op_modify(c, c->a); break; /* ASL A, LSR A, ROL A, ROR A, INC A, DEC A */
    }
}

static uint8_t op_push(const w65c02_t *c)
{
    switch (DECODE[c->ir].op) {
    case O_PHA: return c->a;
    case O_PHX: return c->x;
    case O_PHY: return c->y;
    default:    return (uint8_t)(c->p | FB | FU); /* PHP */
    }
}

static void op_pull(w65c02_t *c, uint8_t v)
{
    switch (DECODE[c->ir].op) {
    case O_PLA: c->a = v; nz(c, v); break;
    case O_PLX: c->x = v; nz(c, v); break;
    case O_PLY: c->y = v; nz(c, v); break;
    default:    c->p = (uint8_t)(v | FB | FU); break; /* PLP */
    }
}

static inline uint8_t branch_taken(const w65c02_t *c)
{
    static const uint8_t flag[4] = { FN, FV, FC, FZ };
    const uint8_t op = c->ir;
    if (op == 0x80) return 1; /* BRA */
    return (uint8_t)(((c->p & flag[op >> 6]) != 0) == ((op >> 5) & 1));
}

/* ---- The cycle --------------------------------------------------------- */

w65c02_pins_t w65c02_init(w65c02_t *c)
{
    *c = (w65c02_t){ 0 };
    c->p = FB | FU | FI;
    c->s = 0xFD;
    c->nmi_level = 1;
    c->in_reset = 1;
    c->pins.addr = 0xFFFF;
    c->pins.ctrl = RWB | VPB | MLB;
    c->step = S(M_RESET, 0);
    return c->pins;
}

w65c02_pins_t w65c02_jump(w65c02_t *c, uint16_t pc)
{
    c->pc = pc;
    c->in_reset = 0;
    c->stopped = 0;
    c->poll = 0;
    c->nmi_edge = 0;
    fetch(c, 0);
    return c->pins;
}

/* Where the extra cycle of a decimal ADC or SBC reads: the operand's address
 * again, except in immediate mode, where ADC reads $007F and SBC $0000 (Harte's
 * suite; the data sheet does not say). */
static inline uint16_t decimal_cycle(const w65c02_t *c)
{
    if (DECODE[c->ir].mode != M_IMM) return c->pins.addr;
    return DECODE[c->ir].op == O_SBC ? 0x0000 : 0x007F;
}

/* The end of a read instruction: its operand has come. */
#define READ_DONE(v)                              \
    do {                                          \
        if (op_read(c, (v))) {                    \
            rd(c, decimal_cycle(c));              \
            c->step = S(M_DECIMAL, 1);            \
        } else {                                  \
            fetch(c, was);                        \
        }                                         \
    } while (0)

w65c02_pins_t w65c02_tick(w65c02_t *c, w65c02_pins_t in)
{
    const uint8_t ctl = in.ctrl;
    const uint8_t d = in.data;

    c->cycles++;

    if (!(ctl & W65C02_NMIB) && c->nmi_level) c->nmi_edge = 1;
    c->nmi_level = (ctl & W65C02_NMIB) ? 1 : 0;

    if (!(ctl & W65C02_RESB)) {
        /* Reset: drop everything and read, at the address already out. */
        c->in_reset = 1;
        c->stopped = 0;
        c->take_int = 0;
        c->poll = 0;
        c->nmi_edge = 0;
        c->pins.ctrl = RWB | VPB | MLB;
        c->step = S(M_RESET, 0);
        return c->pins;
    }

    if (!(ctl & W65C02_RDY) || c->stopped) {
        return c->pins; /* held: nothing moves */
    }

    const uint8_t was = c->poll;
    c->poll = (uint8_t)(c->nmi_edge || (!(ctl & W65C02_IRQB) && !(c->p & FI)));

    switch (c->step) {

    /* ---- The opcode fetch ---- */
    case S(M_FETCH, 0):
        if (c->take_int) {
            /* The fetched opcode is dropped, PC is not advanced, and the
             * interrupt sequence runs in its place. */
            c->take_int = 0;
            c->ir = 0x00;
            if (c->nmi_edge) {
                c->irq_kind = K_NMI;
                c->nmi_edge = 0;
            } else {
                c->irq_kind = K_IRQ;
            }
            rd(c, c->pc);
            c->step = S(M_BRK, 1);
            break;
        }
        c->ir = d;
        c->pc++;
        if (DECODE[d].mode == M_NOP1) {
            fetch(c, was);
            break;
        }
        c->irq_kind = K_BRK;
        rd(c, c->pc); /* cycle 2 always reads the byte after the opcode */
        c->step = S(DECODE[d].mode, 1);
        break;

    /* ---- Implied and accumulator ---- */
    case S(M_IMP, 1):
        op_implied(c);
        fetch(c, was);
        break;

    /* ---- Immediate ---- */
    case S(M_IMM, 1):
        c->pc++;
        READ_DONE(d);
        break;

    case S(M_DECIMAL, 1):
        fetch(c, was);
        break;

    /* ---- Zero page ---- */
    case S(M_ZP_R, 1):
        c->pc++;
        c->ea = d;
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ZP_R, 2):
        READ_DONE(d);
        break;

    case S(M_ZP_W, 1):
        c->pc++;
        c->ea = d;
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_ZP_W, 2):
        fetch(c, was);
        break;

    case S(M_ZP_M, 1):
        c->pc++;
        c->ea = d;
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ZP_M, 2):
        c->dl = op_modify(c, d);
        if (locks(c)) rd_locked(c, c->ea); else rd(c, c->ea);
        c->step++;
        break;
    case S(M_ZP_M, 3):
        if (locks(c)) wr_locked(c, c->ea, c->dl); else wr(c, c->ea, c->dl);
        c->step++;
        break;
    case S(M_ZP_M, 4):
        fetch(c, was);
        break;

    /* ---- Zero page indexed: zp,x and zp,y ---- */
    case S(M_ZPX_R, 1):
    case S(M_ZPX_W, 1):
    case S(M_ZPX_M, 1):
        c->pc++;
        c->ea = (uint8_t)(d + c->x);
        rd(c, d);
        c->step++;
        break;
    case S(M_ZPY_R, 1):
        c->pc++;
        c->ea = (uint8_t)(d + c->y);
        rd(c, d);
        c->step = S(M_ZPX_R, 2);
        break;
    case S(M_ZPY_W, 1):
        c->pc++;
        c->ea = (uint8_t)(d + c->y);
        rd(c, d);
        c->step = S(M_ZPX_W, 2);
        break;

    case S(M_ZPX_R, 2):
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ZPX_R, 3):
        READ_DONE(d);
        break;

    case S(M_ZPX_W, 2):
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_ZPX_W, 3):
        fetch(c, was);
        break;

    case S(M_ZPX_M, 2):
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ZPX_M, 3):
        c->dl = op_modify(c, d);
        rd_locked(c, c->ea);
        c->step++;
        break;
    case S(M_ZPX_M, 4):
        wr_locked(c, c->ea, c->dl);
        c->step++;
        break;
    case S(M_ZPX_M, 5):
        fetch(c, was);
        break;

    /* ---- Absolute ---- */
    case S(M_ABS_R, 1):
    case S(M_ABS_W, 1):
    case S(M_ABS_M, 1):
    case S(M_ABX_R, 1):
    case S(M_ABX_W, 1):
    case S(M_ABX_M, 1):
    case S(M_ABY_R, 1):
    case S(M_ABY_W, 1):
    case S(M_JMP, 1):
    case S(M_JMPI, 1):
    case S(M_JMPIX, 1):
    case S(M_NOP4, 1):
    case S(M_NOP8, 1):
        c->pc++;
        c->bal = d;
        rd(c, c->pc);
        c->step++;
        break;

    case S(M_ABS_R, 2):
        c->pc++;
        c->ea = (uint16_t)((d << 8) | c->bal);
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ABS_R, 3):
        READ_DONE(d);
        break;

    case S(M_ABS_W, 2):
        c->pc++;
        c->ea = (uint16_t)((d << 8) | c->bal);
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_ABS_W, 3):
        fetch(c, was);
        break;

    case S(M_ABS_M, 2):
        c->pc++;
        c->ea = (uint16_t)((d << 8) | c->bal);
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ABS_M, 3):
        c->dl = op_modify(c, d);
        rd_locked(c, c->ea);
        c->step++;
        break;
    case S(M_ABS_M, 4):
        wr_locked(c, c->ea, c->dl);
        c->step++;
        break;
    case S(M_ABS_M, 5):
        fetch(c, was);
        break;

    /* ---- Absolute indexed: a,x and a,y ----
     * A page crossed costs a cycle, spent re-reading the instruction's last
     * byte (the data sheet's caveats, table 7-1). */
    case S(M_ABX_R, 2):
    case S(M_ABY_R, 2): {
        const uint16_t base = (uint16_t)((d << 8) | c->bal);
        c->ea = (uint16_t)(base + (c->step == S(M_ABX_R, 2) ? c->x : c->y));
        c->pc++;
        if ((base ^ c->ea) & 0xFF00) {
            rd(c, (uint16_t)(c->pc - 1));
            c->step = S(M_ABX_R, 3);
        } else {
            rd(c, c->ea);
            c->step = S(M_ABX_R, 4);
        }
        break;
    }
    case S(M_ABX_R, 3):
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ABX_R, 4):
        READ_DONE(d);
        break;

    case S(M_ABX_W, 2):
    case S(M_ABY_W, 2): {
        const uint16_t base = (uint16_t)((d << 8) | c->bal);
        c->ea = (uint16_t)(base + (c->step == S(M_ABX_W, 2) ? c->x : c->y));
        c->pc++;
        rd(c, (uint16_t)(c->pc - 1));
        c->step = S(M_ABX_W, 3);
        break;
    }
    case S(M_ABX_W, 3):
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_ABX_W, 4):
        fetch(c, was);
        break;

    /* ASL, LSR, ROL and ROR a,x take 6 cycles in one page and 7 across two;
     * INC and DEC a,x always take 7. */
    case S(M_ABX_M, 2): {
        const uint16_t base = (uint16_t)((d << 8) | c->bal);
        const uint8_t op = DECODE[c->ir].op;
        c->ea = (uint16_t)(base + c->x);
        c->pc++;
        if (((base ^ c->ea) & 0xFF00) || op == O_INC || op == O_DEC) {
            rd(c, (uint16_t)(c->pc - 1));
            c->step = S(M_ABX_M, 3);
        } else {
            rd(c, c->ea);
            c->step = S(M_ABX_M, 4);
        }
        break;
    }
    case S(M_ABX_M, 3):
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_ABX_M, 4):
        c->dl = op_modify(c, d);
        rd_locked(c, c->ea);
        c->step++;
        break;
    case S(M_ABX_M, 5):
        wr_locked(c, c->ea, c->dl);
        c->step++;
        break;
    case S(M_ABX_M, 6):
        fetch(c, was);
        break;

    /* ---- (zp,x) ---- */
    case S(M_IZX_R, 1):
    case S(M_IZX_W, 1):
        c->pc++;
        c->bal = (uint8_t)(d + c->x);
        rd(c, d);
        c->step++;
        break;
    case S(M_IZX_R, 2):
    case S(M_IZX_W, 2):
        rd(c, c->bal);
        c->step++;
        break;
    case S(M_IZX_R, 3):
    case S(M_IZX_W, 3):
        c->dl = d;
        rd(c, (uint8_t)(c->bal + 1));
        c->step++;
        break;
    case S(M_IZX_R, 4):
        c->ea = (uint16_t)((d << 8) | c->dl);
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_IZX_R, 5):
        READ_DONE(d);
        break;
    case S(M_IZX_W, 4):
        c->ea = (uint16_t)((d << 8) | c->dl);
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_IZX_W, 5):
        fetch(c, was);
        break;

    /* ---- (zp),y and (zp) ---- */
    case S(M_IZY_R, 1):
    case S(M_IZY_W, 1):
    case S(M_IZP_R, 1):
    case S(M_IZP_W, 1):
        c->pc++;
        c->bal = d;
        rd(c, c->bal);
        c->step++;
        break;
    case S(M_IZY_R, 2):
    case S(M_IZY_W, 2):
    case S(M_IZP_R, 2):
    case S(M_IZP_W, 2):
        c->dl = d;
        rd(c, (uint8_t)(c->bal + 1));
        c->step++;
        break;

    case S(M_IZY_R, 3): {
        const uint16_t base = (uint16_t)((d << 8) | c->dl);
        c->ea = (uint16_t)(base + c->y);
        if ((base ^ c->ea) & 0xFF00) {
            rd(c, (uint16_t)(c->pc - 1));
            c->step = S(M_IZY_R, 4);
        } else {
            rd(c, c->ea);
            c->step = S(M_IZY_R, 5);
        }
        break;
    }
    case S(M_IZY_R, 4):
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_IZY_R, 5):
        READ_DONE(d);
        break;

    case S(M_IZY_W, 3):
        c->ea = (uint16_t)(((d << 8) | c->dl) + c->y);
        rd(c, (uint16_t)(c->pc - 1));
        c->step++;
        break;
    case S(M_IZY_W, 4):
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_IZY_W, 5):
        fetch(c, was);
        break;

    case S(M_IZP_R, 3):
        c->ea = (uint16_t)((d << 8) | c->dl);
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_IZP_R, 4):
        READ_DONE(d);
        break;
    case S(M_IZP_W, 3):
        c->ea = (uint16_t)((d << 8) | c->dl);
        wr(c, c->ea, op_write(c));
        c->step++;
        break;
    case S(M_IZP_W, 4):
        fetch(c, was);
        break;

    /* ---- Jumps ---- */
    case S(M_JMP, 2):
        c->pc = (uint16_t)((d << 8) | c->bal);
        fetch(c, was);
        break;

    /* JMP (a): the pointer's low byte; then its high byte's address without
     * the carry (the NMOS part's mistake, here only a dummy read); then the
     * high byte itself. The two differ only for a pointer at $xxFF. */
    case S(M_JMPI, 2):
        c->pc++;
        c->ea = (uint16_t)((d << 8) | c->bal);
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_JMPI, 3):
        c->dl = d;
        rd(c, (uint16_t)((c->ea & 0xFF00) | ((c->ea + 1) & 0x00FF)));
        c->step++;
        break;
    case S(M_JMPI, 4):
        rd(c, (uint16_t)(c->ea + 1));
        c->step++;
        break;
    case S(M_JMPI, 5):
        c->pc = (uint16_t)((d << 8) | c->dl);
        fetch(c, was);
        break;

    /* JMP (a,x): the first operand byte read again while X is added. */
    case S(M_JMPIX, 2):
        c->ea = (uint16_t)(((d << 8) | c->bal) + c->x);
        rd(c, (uint16_t)(c->pc - 1));
        c->pc++;
        c->step++;
        break;
    case S(M_JMPIX, 3):
        rd(c, c->ea);
        c->step++;
        break;
    case S(M_JMPIX, 4):
        c->dl = d;
        rd(c, (uint16_t)(c->ea + 1));
        c->step++;
        break;
    case S(M_JMPIX, 5):
        c->pc = (uint16_t)((d << 8) | c->dl);
        fetch(c, was);
        break;

    case S(M_JSR, 1):
        c->pc++;
        c->bal = d;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_JSR, 2):
        wr(c, stack(c), (uint8_t)(c->pc >> 8));
        c->s--;
        c->step++;
        break;
    case S(M_JSR, 3):
        wr(c, stack(c), (uint8_t)c->pc);
        c->s--;
        c->step++;
        break;
    case S(M_JSR, 4):
        rd(c, c->pc);
        c->step++;
        break;
    case S(M_JSR, 5):
        c->pc = (uint16_t)((d << 8) | c->bal);
        fetch(c, was);
        break;

    case S(M_RTS, 1):
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTS, 2):
        c->s++;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTS, 3):
        c->dl = d;
        c->s++;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTS, 4):
        c->pc = (uint16_t)((d << 8) | c->dl);
        rd(c, c->pc);
        c->step++;
        break;
    case S(M_RTS, 5):
        c->pc++;
        fetch(c, was);
        break;

    case S(M_RTI, 1):
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTI, 2):
        c->s++;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTI, 3):
        c->p = (uint8_t)(d | FB | FU);
        c->s++;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTI, 4):
        c->dl = d;
        c->s++;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_RTI, 5):
        c->pc = (uint16_t)((d << 8) | c->dl);
        fetch(c, was);
        break;

    /* ---- BRK, IRQ, NMI, and the reset sequence's last five cycles ---- */
    case S(M_BRK, 1):
        if (c->irq_kind == K_BRK) c->pc++; /* skip the signature byte */
        if (c->irq_kind == K_RESET) rd(c, stack(c));
        else wr(c, stack(c), (uint8_t)(c->pc >> 8));
        c->s--;
        c->step++;
        break;
    case S(M_BRK, 2):
        if (c->irq_kind == K_RESET) rd(c, stack(c));
        else wr(c, stack(c), (uint8_t)c->pc);
        c->s--;
        c->step++;
        break;
    case S(M_BRK, 3):
        if (c->irq_kind == K_RESET) rd(c, stack(c));
        else wr(c, stack(c), (uint8_t)(c->irq_kind == K_BRK ? (c->p | FB | FU) : ((c->p | FU) & ~FB)));
        c->s--;
        /* Set here, so the polls at the end of the next two cycles see I set,
         * and the handler's first instruction runs before another IRQ. */
        c->p = (uint8_t)((c->p | FI) & ~FD);
        c->step++;
        break;
    case S(M_BRK, 4):
        rd_vector(c, c->irq_kind == K_NMI ? 0xFFFA : c->irq_kind == K_RESET ? 0xFFFC : 0xFFFE);
        c->step++;
        break;
    case S(M_BRK, 5):
        c->dl = d;
        rd_vector(c, (uint16_t)(c->pins.addr + 1));
        c->step++;
        break;
    case S(M_BRK, 6):
        c->pc = (uint16_t)((d << 8) | c->dl);
        c->in_reset = 0;
        fetch(c, was);
        break;

    /* ---- The reset sequence's first two cycles ----
     * S(M_RESET, 0) ends a cycle begun with RESB low. RESB is high now, so the
     * seven cycles start: two reads at PC, three at the stack, two vectors. */
    case S(M_RESET, 0):
        c->ir = 0x00;
        c->irq_kind = K_RESET;
        rd(c, c->pc);
        c->step++;
        break;
    case S(M_RESET, 1):
        rd(c, c->pc);
        c->step = S(M_BRK, 1);
        break;

    /* ---- Stack ---- */
    case S(M_PUSH, 1):
        wr(c, stack(c), op_push(c));
        c->s--;
        c->step++;
        break;
    case S(M_PUSH, 2):
        fetch(c, was);
        break;

    case S(M_PULL, 1):
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_PULL, 2):
        c->s++;
        rd(c, stack(c));
        c->step++;
        break;
    case S(M_PULL, 3):
        op_pull(c, d);
        fetch(c, was);
        break;

    /* ---- Branches ---- */
    case S(M_BRANCH, 1):
        c->pc++;
        if (!branch_taken(c)) {
            fetch(c, was);
            break;
        }
        c->ea = (uint16_t)(c->pc + (int8_t)d);
        rd(c, c->pc);
        c->step++;
        break;
    case S(M_BRANCH, 2):
        if ((c->ea ^ c->pc) & 0xFF00) {
            rd(c, (uint16_t)((c->pc & 0xFF00) | (c->ea & 0x00FF)));
            c->step++;
            break;
        }
        c->pc = c->ea;
        fetch(c, was);
        break;
    case S(M_BRANCH, 3):
        c->pc = c->ea;
        fetch(c, was);
        break;

    /* ---- BBR and BBS: six cycles, taken or not, a page crossed or not ----
     * The zero page byte is written back unchanged in cycle 4, and cycle 6
     * reads the next instruction's page at the target's low byte. */
    case S(M_BBX, 1):
        c->pc++;
        c->bal = d;
        rd(c, c->bal);
        c->step++;
        break;
    case S(M_BBX, 2):
        c->dl = d;
        wr(c, c->bal, d);
        c->step++;
        break;
    case S(M_BBX, 3):
        rd(c, c->pc);
        c->step++;
        break;
    case S(M_BBX, 4): {
        const uint8_t bit = (uint8_t)((c->dl >> ((c->ir >> 4) & 7)) & 1);
        c->pc++;
        c->ea = (uint16_t)(c->pc + (int8_t)d);
        rd(c, (uint16_t)((c->pc & 0xFF00) | (c->ea & 0x00FF)));
        if (bit == (c->ir >> 7)) c->pc = c->ea;
        c->step++;
        break;
    }
    case S(M_BBX, 5):
        fetch(c, was);
        break;

    /* ---- WAI and STP ---- */
    case S(M_WAI, 1):
        rd(c, c->pc);
        c->step++;
        break;
    case S(M_WAI, 2):
        /* Waiting. IRQB low ends it whatever I is; the poll then decides whether
         * the fetch that follows is the interrupt. */
        if (!(ctl & W65C02_IRQB) || c->nmi_edge) fetch(c, c->poll);
        break;

    case S(M_STP, 1):
        rd(c, c->pc);
        c->stopped = 1;
        c->step++;
        break;

    /* ---- $DC and $FC: three bytes, four cycles; $5C: three bytes, eight
     * cycles (the data sheet's table 7-1). The cycles after the operands read
     * the last operand byte again. ---- */
    case S(M_NOP4, 2):
    case S(M_NOP8, 2):
        c->pc++;
        rd(c, (uint16_t)(c->pc - 1));
        c->step++;
        break;
    case S(M_NOP4, 3):
        fetch(c, was);
        break;
    case S(M_NOP8, 3):
    case S(M_NOP8, 4):
    case S(M_NOP8, 5):
    case S(M_NOP8, 6):
        c->step++;
        break;
    case S(M_NOP8, 7):
        fetch(c, was);
        break;

    default:
        /* Not reachable: every step set above has a case. */
        fetch(c, 0);
        break;
    }

    return c->pins;
}
