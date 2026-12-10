# CPU tests

The tests for the W65C02S core in [`lib/w65c02/`](../../lib/w65c02/). They run on a desktop computer, with no
Teensy and no PlatformIO:

```
./run.sh          # everything, about four seconds
./run.sh own      # only our own tests, which need nothing downloaded
```

`run.sh` builds each test with the computer's C compiler, with every warning an error, and stops at the first
failure. A test suite that cannot be found makes `run.sh` fail, so a missing suite is never taken for a pass.

## What you need

- **A C compiler** (`cc`), which macOS has once the command line tools are installed.
- **cc65**, for `ca65` and `ld65`, to build Klaus Dormann's interrupt test: `brew install cc65`.
- **The third-party test suites.** These are not in this repository: Tom Harte's alone is about a gigabyte.
  AC6502-EMULATOR downloads them into its `test-suites/` folder with `npm run fetch:conformance`, and `run.sh`
  reads them from there, expecting AC6502-EMULATOR to be checked out at `NodeJS/AC6502-EMULATOR` beside the
  `Kicad/` folder that holds this repository. If it is somewhere else, set `CPU_SUITES` to its `test-suites`
  folder:

  ```
  CPU_SUITES=/path/to/6502-EMULATOR/test-suites ./run.sh
  ```

## What the tests show

| Test | Program | What it shows |
|---|---|---|
| Tom Harte's `wdc65c02` suite | `harte.c` | 254 opcodes, 10,000 cases each. For every case: **every bus cycle's address, data and direction, in order,** then the registers and memory. WAI and STP are not in the suite. |
| Klaus Dormann's functional test | `programs.c` | every NMOS 6502 instruction and addressing mode, as one program |
| Klaus Dormann's 65C02 extended opcodes test | `programs.c` | every instruction the CMOS part added, the Rockwell and WDC ones included, and the undefined opcodes |
| Bruce Clark's decimal test, 65C02 build | `programs.c` | ADC and SBC in decimal mode for every pair of bytes, with both carries: the result and N, V, Z and C |
| AllSuiteA | `programs.c` | the basic instruction set, as a program by a fourth author |
| Klaus Dormann's interrupt test | `programs.c` | IRQ and NMI through a feedback port, with I set and clear; NMI, IRQ and BRK all at once; and its manual WAI and STP tests, which `programs.c` steps through as its comments describe |
| Our own | `own.c` | the rest. **Reset** from power-on and in the middle of a store. **An IRQ and an NMI arriving at every cycle of every opcode:** the instruction is undisturbed, and the interrupt is taken after it, or after the next, by the rule below. **RDY held at every cycle of every opcode:** the held cycle repeats, and nothing else changes. MLB and VPB on the right cycles. WAI and STP, the NMI edge, and the state saved and loaded in the middle of every instruction. |

Our own tests were checked by breaking the core on purpose: they fail when interrupts are polled on the wrong
cycle, when RDY is ignored, when MLB is held on the wrong instructions, and when the interrupt sequence sets I too
late.

## Where the core and the data sheet part

The W65C02S data sheet is the authority. Harte's suite gives the cycles the data sheet does not describe. Where
the two disagree, the data sheet wins, except where the suite and both of the family's emulators agree against
one general sentence of it. There are two cases, and `harte.c` checks both:

- **`$5C`, an undefined opcode.** The data sheet gives three bytes and **eight** cycles (table 7-1). The suite
  gives four. The core takes eight: the suite's four, then the last operand byte read four more times. The
  emulators take eight too.
- **INC and DEC a,x.** Table 7-1 says a read-modify-write instruction, absolute indexed, takes six cycles when it
  stays in one page. ASL, LSR, ROL and ROR a,x do. INC and DEC a,x take **seven** every time in the suite and in
  the emulators, and so they do here.

## What comes from the suite alone

The data sheet does not say what these cycles do. The core does what the suite says:

- zp,x and zp,y read the unindexed zero page address while the index is added; (zp,x) reads its operand there too.
- An indexed read that crosses a page, and every a,x or a,y store, reads the instruction's last byte while the
  high byte is fixed (the data sheet says this much for the page crossing). (zp),y reads its operand byte.
- A read-modify-write reads its address twice, then writes it (two reads and a write, as table 7-1 says).
- JMP (a) reads the pointer's low byte, then the high byte's address **without** the carry, then the high byte
  itself. The middle read is the NMOS part's mistake, kept only as a dummy read: it matters only for a pointer at
  `$xxFF`, where the right high byte is still the one used.
- JMP (a,x) reads its first operand byte again while X is added.
- A branch that crosses a page reads the old page at the new low byte.
- **BBR and BBS take six cycles, taken or not:** the zero page byte is read, then written back unchanged, then the
  offset is read, then the next instruction's page at the target's low byte.
- **The extra cycle of a decimal ADC or SBC** reads the operand's address again. In immediate mode it reads
  `$007F` for ADC and `$0000` for SBC.
- `$DC` and `$FC` read their last operand byte again in their fourth cycle.

## What no test here can show

**When an interrupt is taken.** The core polls IRQB and NMI at the end of each cycle and acts on the poll from an
instruction's second-to-last cycle, which is the 6502's documented rule. It is why an interrupt waits one more
instruction after CLI, and is taken straight after an RTI that clears I. Our own tests show that the core keeps
the rule in every opcode at every cycle; they cannot show that a W65C02S keeps it in every opcode. If the chip
differs somewhere, an interrupt is one instruction later or earlier there.

**What the reset sequence puts on the bus.** The data sheet says seven cycles that end with reads of `$FFFC`
and `$FFFD`. The core's first five are two reads of the PC and three of the stack, with S dropping by three, as
on other 6502s.

**Bits 4 and 5 of P.** The chip has no flip-flop for either. The core keeps both set in `p` and pushes what BRK,
PHP and an interrupt each call for; `harte.c` compares the other six bits of P, and every pushed byte exactly.

## Files

- `run.sh` builds and runs everything.
- `machine.h` is the core on 64 KB of RAM, one call a clock cycle, with the interrupt test's feedback port.
- `harte.c`, `programs.c` and `own.c` are the tests above.
- `programs/6502_interrupt_test.ca65` is Klaus Dormann's interrupt test (GPL-3.0, its notice kept), translated
  from his AS65 source to ca65 with only the settings for a CMOS part and some labels added. Built, it is byte for
  byte the image that AS65 1.42 makes from the original. `programs/klaus.cfg` is its memory map.
- `build/` is where everything is built. Git ignores it.
