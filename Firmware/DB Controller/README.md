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

**The machine,** in [`lib/machine/`](lib/machine/machine.h): the core with the RAM, the ROM, the cart and the
stand-in cards, and the table that sends each bus cycle to one of them or out to the bus. Each stand-in can be
switched off so that a real card takes its window, and so can the RAM and the ROM. The stand-ins are the DB
Emulator's cards, changed only in what they touch outside the machine:

- **The Storage Card** shows `BSY` while the SD card is read or written, as a real CompactFlash card does while
  it reads its flash, so the SD card's work happens between bus cycles and never inside one.
- **The RTC Card** keeps the time of the Teensy's clock chip, so it is right at any clock speed and while the CPU
  is stopped. A time a program sets is written back to the chip, which keeps it across a power-off.
- **The Serial Card, the GPIO Card's keyboard and joystick, the Storage Card and the RTC Card** reach the USB
  port, the USB host, the SD card and the clock chip through mailboxes that the firmware's main loop empties.
  Nothing the machine does while it runs calls a library.

**The hardware layer,** in [`lib/hal/hal.h`](lib/hal/hal.h): the one place the firmware touches the Teensy. Its
Mac version, in `lib/hal/mac/`, puts the SD card in a folder, so the machine is tested on a desktop computer as
it is.

## The tests

```
test/run.sh          # everything, about seven seconds
test/run.sh quick    # everything but the third-party CPU suites
```

| Folder | What it tests |
|---|---|
| [`test/cpu/`](test/cpu/README.md) | the CPU core |
| `test/machine/` | every address, read and written, under every combination of the switches, with and without a cart; `RDY` holding only a cycle on the bus; `IRQB`, `NMIB` and `RESB`; the RTC Card keeping the clock chip's time at any clock speed, and writing a time it is given back to the chip |
| `test/storage/` | the Storage Card against a real card's behaviour, and its busy handshake with the main loop |
| [`test/cart/`](test/cart/README.md) | the cart against the Flash Cart contract's shared fixtures |

## Licence

MIT, in [`LICENSE`](LICENSE). Klaus Dormann's interrupt test, translated for the tests in
`test/cpu/programs/`, keeps its own licence, the GPL-3.0, and is not part of the firmware.
