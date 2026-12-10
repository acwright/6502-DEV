# DB Controller

**The DEV Board's firmware, version 1.0.0, tested on the board.** It has passed the bench tests with cards on the bus, Ethernet and
the page, and a whole DEV on BIOS 1.8: a USB keyboard and an Xbox controller, a flat cart and a banked one from the SD
card, and a file, a setting and the time kept across a power-off. The bench scripts are in [`bench/`](bench/README.md),
and every run is in AC6502-DEV's [bench log](../../Bench/LOG.md).

## What it is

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
switched off so that a real card takes its window, and so can the RAM and the ROM. The stand-ins come from the
DB Emulator, the DEV's earlier firmware, changed only in what they touch outside the machine:

- **The Storage Card** shows `BSY` while the SD card is read or written, as a real CompactFlash card does while
  it reads its flash, so the SD card's work happens between bus cycles and never inside one.
- **The RTC Card** keeps the time of the Teensy's clock chip, so it is right at any clock speed and while the CPU
  is stopped. A time a program sets is written back to the chip, which keeps it across a power-off.
- **The Serial Card, the GPIO Card's keyboard and joystick, the Storage Card and the RTC Card** reach the USB
  port, the USB host, the SD card and the clock chip through mailboxes that the firmware's main loop empties.
  Nothing the machine does while it runs calls a library.

**The hardware layer,** in [`lib/hal/hal.h`](lib/hal/hal.h): the one place the firmware touches the Teensy. Its
Mac version, in `lib/hal/mac/`, puts the SD card in a folder, so the machine is tested on a desktop computer as
it is. The Teensy's, in `lib/hal/teensy/`, is the SD card (SdFat, through Teensy's SD), the three USB serial ports,
the clock chip, PSRAM on either footprint or both (`psram.cpp`), the USB keyboard and joysticks (USBHost_t36), the DEV Board's four
buttons, and the network (QNEthernet, with mDNS: the board answers as `6502.local`). Its `startup.cpp` drives
`RESB` and `PHI2` low within milliseconds of power-on, before the Teensy's start-up waits for USB.

The RAM Card's size is found at start-up, with no build setting: 512 KB in PSRAM when the Teensy has any, and 32
KB in the Teensy's own RAM when it hasn't. The Teensy's own start-up code finds only AP Memory's 8 MB chip, and only
on the smaller of its two footprints; `psram.cpp`, from `startup.cpp`, finds the rest of what Teensys are sold with:
one or two chips, 8 or 16 MB each (ISSI's too), on either footprint or both, with a flash chip on the larger one left
alone. It maps the chips and nothing past them, since a speculative read past them stalls the bus for 1.78 s. Its
decisions are tested on the Mac for every way the two footprints can be filled (`test/psram/`). Only one 8 MB chip,
on the larger footprint, has been tried on the board.

**The bus,** in [`lib/bus/`](lib/bus/BusRunner.h): the code that drives the DEV Board's pins. `PHI2` comes from
one of the Teensy's hardware timers and never waits for the code. The core runs a few cycles ahead of it, in
short bursts from a timer interrupt, and a cycle that goes to a real card waits for its own `PHI2` period: the
address goes out while `PHI2` is low, a read's byte is taken before `PHI2` falls, and the bus goes back to an
idle address before `PHI2` rises again. If the code is ever too late for a cycle's period, the cycle goes on the
next one, and to the cards it looks like a CPU held for a cycle by `RDY`. Run, Stop and Step stop `PHI2` with the
core, and slow clocks down to 1 Hz never hold the Teensy up.
[`BusRunner.h`](lib/bus/BusRunner.h) and [`timing.h`](lib/bus/timing.h) give the rules and the figures. The
figures come from a run on a Teensy, and the scope confirmed them on a board.

The code touches the Teensy only through [`bus_hw.h`](lib/bus/bus_hw.h): a handful of register reads and writes
and the two timers; on the Teensy, [`lib/bus/teensy/`](lib/bus/teensy/bus_hw_teensy.h). `PHI2` is QuadTimer 2 on
pin 13, exact at every speed in the list: below about 1,145 Hz two of its channels count together. The bus's
outputs are written with each port's set and clear registers, so other pins on the same ports keep their levels.
The core runs ahead in batches from the PIT's own interrupt vector, at the highest priority. If it ever falls more
than 50 ms behind `PHI2` (a long change from the menu, say), it goes on from the period under way, the periods
between idle, as `RDY` would hold a CPU. On the Mac those go to **a model of the DEV Board,** in
[`devsim/board/`](devsim/board/DevBoard.h): the Teensy's pins, the five level shifters as the schematic wires
them, `PHI2`, and cards on the far side. The model checks every rule of the bus as the code runs, such as the
Teensy and the data bus's level shifter never driving the same pins, the address never changing while `PHI2` is
high, and no card seeing an access that no cycle made, or one access twice.

**`devsim`,** in [`devsim/`](devsim/main.cpp): the firmware built for a Mac, with the same machine and the Mac's
hardware layer, and test cards on the bus in place of real ones: a TMS9918A at IO 8 and a SID at IO 7. It runs
the steps it is given, in order:

```
devsim/build.sh
devsim/build/devsim --sd SDFOLDER --until OK --type 'PRINT "HELLO"\r' --until HELLO --screen --picture screen.png
```

`--screen` prints the screen as text and `--picture` saves it as a PNG. With `--pins`, the bus is the pin code
driving the model of the board, and `devsim` stops at the first rule broken; `--late` makes the code late
wherever the Teensy can be. The comment at the top of [`devsim/main.cpp`](devsim/main.cpp) lists every option
and step. The TMS9918A test card is a port of AC6502-EMULATOR's, held to the same pictures.

**The network,** in [`lib/net/`](lib/net/NetServer.h): the same commands over Ethernet, as a POST. The body is one
agent-port line, and the answer is the agent port's line of JSON. It is written for the DEV's rule that the network
never holds the computer up: it answers one request at a time from the main loop, with fixed buffers, does a little
of the work on each pass of the loop, never waits for a client, and drops one that is too slow. The computer starts
first, and the network comes up behind it. Its request parser, [`http.c`](lib/net/http.c), is plain C, tested with
good, bad, cut-off and random requests.

**The page,** [`html/page.html`](html/page.html): the same controls in a browser, served by the Teensy at `/`. It
is one file, with its styles, script, icon and font inside it, and [`html/build.py`](html/build.py) compresses it
into the firmware as [`lib/net/page.c`](lib/net/page.c), so it needs no SD card and always matches the firmware it
came with. Everything it does is an agent-port line sent as a POST, so it can do nothing the ports can't. It shows
the registers and the last bus cycle, the files, memory, the cycle log and the I/O switches, and uploads files. It
asks for the state once a second while it is in view, and a browser keeps its copy until the firmware changes. After
changing `page.html`, run `html/build.py`; the tests fail while `page.c` is out of date.

## On the DEV Board

**`DB Controller.hex`** in this folder is the release, version 1.0.0, built with the network. Open it in PJRC's
Teensy Loader app, which comes with Teensyduino, and press the Teensy's button: it is written, and the app sets the
board's clock to the computer's local time. Or build and upload it with PlatformIO, as below. A new release is
built with `pio run -e devboard` and copied over the tracked file from `.pio/build/devboard/firmware.hex`.

```
pio run -e devboard -t upload       # the firmware, with the network
pio run -e devboard_nonet           # the same, built without it
pio run -e devboard_buslog          # a diagnostic build, never the release
pio run -e devboard_nonet_buslog    # the same, without the network
pio run -e devboard_core            # the core build: the bring-up ladder's first rung (below)
```

**The core build** ([`core/`](core/core.h)) is the first rung of the bring-up ladder: only the 6502 core, its RAM and
ROM, the batches that run it against PHI2, and an agent on the Teensy's one USB serial port. No SD card, PSRAM,
stand-in cards, cart, USB host, network or menu; each later rung adds one back. It carries its own memory images
in flash (Klaus Dormann's functional and 65C02 tests, run over and over, and BIOS 1.8), and a guard
([`core/guard.h`](core/guard.h)): the i.MX RT's watchdog resets the chip if `loop()` stops for 2 s, after a warning
at 0.5 s that records where the CPU was, and after such a reset the board starts in safe mode (USB and the agent
only, the bus idle, `RESB` low), where uploads work. [`bench/core.mjs`](bench/core.mjs) builds it, uploads it with
no hand on the board, soaks it and proves the recovery:

```
node bench/core.mjs flash                     # images, build, upload (recovers a hung board by itself)
node bench/core.mjs prove --setup SETUP.json  # each kind of hang, recovered by the watchdog; logged
node bench/core.mjs soak --minutes 30         # the workload watched; resets and anomalies logged
node bench/core.mjs info                      # or any of the agent's commands (core/agent.cpp)
```

The diagnostic build (`DBC_BUSLOG`) keeps a record of the last 64 external cycles: when each one's pin writes began and
ended, when its byte was taken and when the bus went idle, against its period's start and the PHI2 pin itself. A
write to `$9FFF` freezes it, so a test program can stop it at the moment it sees something wrong; the agent's
`buslog [COUNT]` reads it and `buslog clear` starts it again. It has a few more agent commands for finding a fault
on the board: `pinbench` times the pin registers and the pin code itself, with the bus idle; `batchstats` reports and
clears the longest batch, the longest gap between its checkpoints and the furthest wake asked for; `usbhost on|off`
and `pitflag early|late` change one thing at a time; `dbgregs` reads the core's debug registers.

`main.cpp` in [`src/`](src/main.cpp) starts the pins, the SD card, USB host and the buttons, then the machine; the
batches run from the PIT's interrupt, and `loop()` is everything else. The bus cycle's code is in the Teensy's
instruction memory and the machine in its data memory; the command layer, which only `loop()` touches, is in
RAM2. QNEthernet is pinned at 0.37.0. Built 2026-12-07: with the network, 281 KB of flash for code and 57 KB for
data, RAM1 155 KB of variables and 276 KB of code (74 KB free for the stack); without it, 160 KB and 20 KB.

**A bus cycle to a real card** costs the Teensy about 1,150 of its clocks, nearly two `PHI2` periods, and the core
can't run ahead past one. So a program that is busy on the video or sound card runs below 1 MHz, each such cycle
timed right: WizardsLab, from the SD card, runs at about 85%. A program that keeps to the Teensy's own memory and
cards runs at 1 MHz.

**The USB keyboard and joystick** reach the GPIO Card: any USB keyboard, and an Xbox One or Xbox 360 controller as
the joystick (others aren't read), one at a time on the board's USB host port, or both through a hub.

**The clock** is the Teensy's clock chip, kept by the board's battery, which the RTC Card shows. An upload through
PlatformIO (`pio run -e devboard -t upload`) or Teensyduino runs the Teensy Loader app, which sets it to the
computer's local time; PJRC's command-line loader doesn't. A program can set it through the RTC Card, as on any
AC6502.

**The board's buttons** are the menu's keys: Run/Stop (`R`), Step (`S`), Clock (`-`, one speed slower, round
from 1 Hz to 1 MHz) and Reset (`T`). They print on the menu port as the keys do.

**`selftest`** measures the board for a second: the share of the CPU the core and the bus take, how late the
batches were woken, the core's lowest lead on `PHI2`, the longest end of a cycle, where `PHI2` falls against its
schedule, the CPU and bus clocks, PSRAM, the SD card and `Storage.bin`, and the longest pass of `loop()`, with
each problem it finds as a sentence. On the DEV Board's own Teensy with nothing on the bus (2026-12-07): 1 MHz
held, nothing moved, the core 3,000 clocks ahead at least, `PHI2` within 21 clocks of its schedule, the core and
the bus 77–81% of the CPU.

## Controlling it

The Teensy shows the computer three USB serial ports:

| Port | What it's for |
|---|---|
| The menu (`Serial`, the first) | A person at a terminal: one key a command |
| The console (`SerialUSB1`, the second) | The AC6502's own serial console, through the Serial Card, as on any AC6502 |
| The agent port (`SerialUSB2`, the third) | Programs: one line in, one line of JSON out |

Both control ports and the network call the same commands, so none can do what the others can't. Every answer on the agent
port is one line: `{"ok":true,...}`, or `{"ok":false,"error":WORD,"message":SENTENCE}`. A command that takes effect
later (run, stop, a step, a change of clock) answers when it has.

| Command | Menu key | Agent line | Answer |
|---|---|---|---|
| Show the firmware, ROM, cart, program, PSRAM, clock, state and time | `F` | `info` | the same, the heap's bytes in use (`heap`), and the registers |
| The commands | `F` (the menu is part of Info) | `help` | `commands`: every agent line |
| Run, or stop | `R` | `run`, `stop` | `running` |
| Step one instruction | `S` | `step` | `cycles`: each of its cycles, and `registers` |
| Step one clock cycle | `K` | `tick` | the same |
| Reset: `RESB` low for 100 ms of cycles (two while stopped), and every card reset | `T` | `reset` | |
| The registers and the last cycles | `G` (16 cycles) | `registers`, `log [COUNT]` (1–64) | `registers`; `cycles`, oldest first |
| The clock: 1 Hz to 1 MHz in steps of 1, 2 and 5 | `+`, `-` (round at either end) | `clock`, `clock faster`, `clock slower`, `clock HZ` | `frequency`, `clock` (and `choices`) |
| Switch a stand-in to the bus, or back | `I`, then `0`–`7` | `switches`, `switch NAME internal\|bus` (`ram`, `rom`, `ramcard`, `rtc`, `storage`, `serial`, `gpio`) | `switches` |
| List the ROMs, carts or programs | `M`, `C`, `A`; `[` and `]` page | `list roms\|carts\|programs` | `folder`, `files` |
| Load one | `0`–`7` after the list | `load rom\|cart\|program NAME` | `rom`, `cart` or `program` |
| Unload the cart, saving what it wrote to itself | `U` | `unload` | |
| Save the cart's data now | `V` | `save` | |
| Read memory where that has no side effect: RAM, ROM, a cart | `D`; `[` and `]` page | `read ADDRESS [COUNT]` (1–256) | `bytes` in hexadecimal, `--` for the bus and the I/O windows |
| RAM to `/Snapshots/` on the SD card | `P` | `snapshot` | `path` |
| Measure the board for a second | `X` | `selftest` | `selftest`: the measures, and `problems`, each a sentence |
| The counts selftest measures from, at once: for a window timed by the one asking, with other commands going on in it (a selftest holds every port while it measures) | | `counts`, `counts phase` | `counts`: `cycles`, `externals`, `moves`, `lateIdles`, `lateLatches`, `busyClocks` and more since power-on, `millis`; with `phase`, PHI2's phase against its schedule (`phi2Phase`), measured after the counts |
| Upload a file to the SD card | `L`: the folder, the name, then XMODEM from the terminal | `upload SIZE CRC32 PATH`, `data OFFSET HEX [CRC32]` (up to 256 bytes a line, in order), `end`; `cancel` | `received`; `size` |
| The network: its address, or turn it on or off | `F` shows it; `N` turns it on or off | `network`, `network on\|off` | `network`: `on`, `listening`, `address`, `port`, the requests `answered`, `refused` and `dropped`, and the DHCP `renewals` sent and `renewed` (answered) (`null` in a build without the network) |
| Renew the DHCP lease now, to check the address survives one | | `network renew` | `network`; `renewed` goes up when the server answers (`no-address` with the network off or no address yet) |

An upload is written beside its place and put there only when it is whole and checked, so a failed one leaves the
old file as it was. A piece sent with its own CRC-32 that doesn't match is refused with the error `piece`, and the
upload stays where it was, so the piece can be sent again. XMODEM pads the last block with `$1A`, and the file keeps
the padding.

**Over the network,** each command is a POST to `/`, its body the agent line, and the answer is the agent port's
line of JSON:

```
curl -d info http://192.168.1.5/
```

Info on the menu shows the address. **The page** is at the same
address, `http://192.168.1.5/` (it sends its commands to `/?command`, which is the same as `/`, so that the
browser keeps its copy of `/`). Any other request is refused with an HTTP status and a line of JSON in the same
shape: `{"ok":false,"error":"http","status":405,"message":"Send a command by POST, or GET the page."}`. A client that hasn't sent its
whole request within 2 seconds, or takes none of the answer for 2 seconds, is dropped. Every answer closes the
connection. `Network = off` in the settings, or `N`, turns the network off; the firmware built without `DBC_NET`
has none.

**The settings** are in `/Settings.ini` on the SD card, read at power-on and rewritten when one changes: the ROM to
start with (the last one loaded), the clock, whether to run at power-on, the network, and each switch.

`devctl`, in AC6502-DEV's `Tools/bench/`, sends one agent line from the command line and prints the answer, or uploads
a file: `node Tools/bench/devctl.mjs info`, `node Tools/bench/devctl.mjs upload FILE /ROMs/NAME`. With `--net`, it
does the same over the network: `--net=192.168.1.5`, or `DEV_NET` set to the address.

**On a Mac, with no board,** `devsim --serve` is the firmware with its three ports as pseudo-terminals:

```
devsim/build/devsim --sd SDFOLDER --serve PORTS
screen PORTS/menu 19200
DEV_PORTS=PORTS node ../../Tools/bench/devctl.mjs info
```

It runs in real time at the clock, through the pin code and the model of the board, until Ctrl-C. A terminal,
`devctl` and the bench tools open `PORTS/menu`, `PORTS/console` and `PORTS/agent` as they would the board's ports.
Its network listens on 127.0.0.1, on the port `--net PORT` gives or any free one; `devsim` prints the address and
writes it to `PORTS/net`, where `devctl --net` finds it. `--net-delay MS` holds the address back, as DHCP can.

## The tests

```
test/run.sh          # everything, the Teensy builds too, about three minutes
test/run.sh quick    # only what needs nothing from another repository
test/run.sh sittings # the three bench sittings' scripts against devsim, about half an hour
```

The full run reads AC6502-EMULATOR (its CPU test suites, BIOS 1.8, a cart and its goldens) and AC6502-ASM
(BankedDemo's source), expected beside the `Kicad/` folder that holds this repository, and needs cc65 and
python3. Each folder's `run.sh` names what it reads and how to point it elsewhere.

| Folder | What it tests |
|---|---|
| [`test/cpu/`](test/cpu/README.md) | the CPU core |
| `test/machine/` | every address, read and written, under every combination of the switches, with and without a cart; `RDY` holding only a cycle on the bus; `IRQB`, `NMIB` and `RESB`; the RTC Card keeping the clock chip's time at any clock speed, and writing a time it is given back to the chip |
| `test/storage/` | the Storage Card against a real card's behaviour, and its busy handshake with the main loop |
| [`test/cart/`](test/cart/README.md) | the cart against the Flash Cart contract's shared fixtures |
| `test/bus/` | the pin code against the model of the board. Each program runs twice, through the pins and with the cards called directly, and must end the same: every kind of access with the RAM switched off and the COB Memory Card on the bus, a 65C22 (the GPIO Card's) and its timer, a card holding `RDY`, the SID, interrupts from the cards, a reset, Run, Stop and Step at random moments, and clocks from 1 MHz to 1 Hz. The code is made late wherever the Teensy can be late, at random and then at every such point in turn. A core slower than `PHI2` must catch up by moving to the period under way, and learn how long a cycle's end takes, with every rule kept. Then each rule is broken on purpose, 26 ways, and each must be caught. `run.sh whole` runs Klaus Dormann's functional test to its end with the RAM switched off, every cycle on the bus |
| `test/control/` | the commands, the settings file, uploads (good, short, out of order, the wrong CRC, the wrong place), the XMODEM receiver, the menu's keys and every agent command; then, in the full run, every agent command again against `devsim --serve` through the bench tools' own client, BASIC typed on the console, and an upload through the menu by XMODEM |
| `test/net/` | the network's request parser, with good requests, every refusal, every request cut off at every byte, and 600,000 random and mangled ones, under the address and undefined-behaviour sanitizers; then the server through real sockets with the computer running behind it: every command, every refusal, requests too slow, silent, dripped a byte at a time, cut off, reset, two in one, answers not read, several clients at once, the network turned off and on from each port, a late address, and no connection left open. Then each rule is broken on purpose, 15 ways, and each must be caught. The page is sent whole from its built-in copy, across many passes, a browser's copy is answered 304, and a browser that stops reading is dropped. `run.sh full` runs every agent command over the network against `devsim`, and the page in headless Chrome (`page.mjs`): every control, checked against what the agent port then says; an upload byte for byte; only grays and Bebas Neue; a reload answered 304; the network turned off from the page and back. `run.sh stability` is the stability check before the board: 100,000 commands from four clients, each answer checked, with clients misbehaving meanwhile and the page open in two browsers, the agent port and BASIC answering throughout, the clock at 1 MHz, and devsim's memory and open files the same at the end |
| `test/video/` | `devsim`'s TMS9918A against AC6502-EMULATOR's goldens, every pixel, and its sprites against the emulator's model in 40 random scenes |
| `test/devsim/` | `devsim` on the released BIOS 1.8: the emulator's TMS9918A goldens replayed, every byte of video memory the same at every checkpoint (the BIOS to its prompt, typing and scrolling, and the Wizards Lab cart playing itself); a file saved and loaded on the Storage Card, and again after a power-off; a program run; BankedDemo-512K through all eight banks; all 512 KB of the RAM Card; and the USB keyboard. All of it three times: with the cards called directly, through the pins and the model of the board, and through the pins made late |

## Licence

MIT, in [`LICENSE`](LICENSE). Klaus Dormann's interrupt test, translated for the tests in
`test/cpu/programs/`, keeps its own licence, the GPL-3.0, and is not part of the firmware. The page carries Bebas
Neue by Dharma Type, under the SIL Open Font License 1.1, in [`html/OFL.txt`](html/OFL.txt). The firmware built with
the network includes QNEthernet, under the AGPL-3.0-or-later: that build goes out under the AGPL's terms, its
source public, as this repository is; `devboard_nonet` doesn't include it.
