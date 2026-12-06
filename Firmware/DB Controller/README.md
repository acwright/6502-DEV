# DB Controller

**Not yet run on a DEV Board.** This is the DEV Board's next firmware, being written. Until it has run on a
board, the DEV Board runs [`DB Emulator`](../DB%20Emulator/README.md), and that is the firmware to build and
flash.

## What it will be

The firmware makes the DEV Board's Teensy 4.1 the CPU of an AC6502. It runs the 65C02 one clock cycle at a time.
The ROM, the RAM and most of the cards are inside the Teensy, and the bus cycles that reach the video card, the
sound card or a card the builder adds go out on the bus, with a steady `PHI2`.

## What is here so far

**The CPU core,** in [`lib/w65c02/`](lib/w65c02/): a W65C02S written in plain C, one call for each clock cycle,
with every bus cycle of every instruction at the address and in the direction the chip uses, the dummy accesses
included. It takes `IRQB`, `NMIB`, `RDY` and `RESB` as the chip does, and gives `RWB`, `SYNC`, `VPB` and `MLB`.
[`w65c02.h`](lib/w65c02/w65c02.h) describes the interface: one cycle's pins in, the next cycle's pins out, and
the registers.

It is the same source on the Teensy and on a desktop computer, so it is tested on a desktop computer, with
[`test/cpu/run.sh`](test/cpu/README.md). Those tests check every cycle against Tom Harte's `wdc65c02` suite and
run Klaus Dormann's, Bruce Clark's and AllSuiteA's test programs, as well as tests of our own for reset,
interrupts, `RDY`, `WAI` and `STP`. [`test/cpu/README.md`](test/cpu/README.md) says how to run them and lists
every place where the core had to choose between the data sheet and the test suite.

## Licence

MIT, in [`LICENSE`](LICENSE). Klaus Dormann's interrupt test, translated for the tests in
`test/cpu/programs/`, keeps its own licence, the GPL-3.0, and is not part of the firmware.
