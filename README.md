6502-DEV
========

![6502-DEV.png](./Images/6502-DEV.png)

An **AC6502** retro-style 8-bit computer based on the **65C02** microprocessor.

> 📖 **Guide:** [AC6502 Documentation](https://acwright.github.io/6502-DOCS/) — the user's and programmer's guide for the whole family.
> See [DEV's page in the family appendix](https://acwright.github.io/6502-DOCS/family/dev).

---

**Building one? Every part you need, with supplier numbers and known issues, is in [BOM.md](BOM.md).**

## Table of Contents

- [Overview](#overview)
- [Architecture](#architecture)
- [Systems](#systems)
- [Software](#software)
- [Hardware](#hardware)
  - [DEV Board](#dev-board)
  - [DEV Output Board](#dev-output-board)
  - [DEV LCD Board](#dev-lcd-board)
- [Which revision to make](#which-revision-to-make)
- [Works with the stock BIOS](#works-with-the-stock-bios)
- [Firmware](#firmware)
  - [DB Emulator](#db-emulator)
  - [DOB Display](#dob-display)
- [CAD](#cad)
- [Production](#production)
- [Schematics](#schematics)
- [Shared lines](#shared-lines)
- [Extra pins: `EXP0`–`EXP3` and `HRDB`](#extra-pins-exp0exp3-and-hrdb)
- [Jumpers](#jumpers)
- [Off-board headers](#off-board-headers)
- [Docs](#docs)
- [Bench](#bench)
- [Libraries](#libraries)
- [Bill of Materials](#bill-of-materials)
- [License](#license)

---

## Overview

The AC6502 ecosystem is a family of open-source, 65C02-based computers sharing a common architecture, memory map, and [BIOS](https://github.com/acwright/6502-BIOS). Each computer in the family is purpose-built for a different use case but runs the same software and firmware.

The **DEV** is an emulation-based development system. It replaces the physical 65C02 CPU with a [Teensy 4.1](https://www.pjrc.com/store/teensy41.html) running cycle-accurate 65C02 emulation via [vrEmu6502](https://github.com/visrealm/vrEmu6502).
## Architecture

All AC6502 computers share:

- **CPU**: 65C02 (or accurate emulation)
- **Memory**: 32KB RAM + 32KB ROM, with optional banked RAM expansion
- **Memory Map**: Standardized across the ecosystem — zero page, stack, I/O space ($8000–$9FFF), system ROM, and interrupt vectors at $FFFA–$FFFF
- **Bus**: 16-bit address bus, 8-bit bidirectional data bus, standard 65C02 control signals (RW, PHI2, RESET, IRQ, NMI, RDY, SYNC)
- **BIOS**: A common [BIOS](https://github.com/acwright/6502-BIOS) provides the kernel, monitor, and BASIC interpreter across all systems

## Systems

| Project | Description |
|---------|-------------|
| [6502-ACE](https://github.com/acwright/6502-ACE) | All-in-one Computer Experience — A single board computer |
| [6502-COB](https://github.com/acwright/6502-COB) | Computer On a Backplane — Modular desktop computer with expandable card slots |
| [6502-DEV](https://github.com/acwright/6502-DEV) | Development Environment Vehicle — Emulation-based dev system (YOU ARE HERE) |
| [6502-KIM](https://github.com/acwright/6502-KIM) | Keypad Input Monitor - KIM-1 inspired minimal computer |
| [6502-VCS](https://github.com/acwright/6502-VCS) | Video Computer System — Cartridge-based retro gaming console |

## Software

| Project | Description |
|---------|-------------|
| [6502-BIOS](https://github.com/acwright/6502-BIOS) | The shared BIOS (kernel, monitor, BASIC) for all AC6502 computers |
| [6502-EMULATOR](https://github.com/acwright/6502-EMULATOR) | Emulator for the whole family — desktop app, browser build, and a command line for scripted runs |
| [6502-PRG](https://github.com/acwright/6502-PRG) | Template project for writing assembly language programs |
| [6502-CRT](https://github.com/acwright/6502-CRT) | Template project for writing assembly language cartridges |
| [6502-ASM](https://github.com/acwright/6502-ASM) | Assembly language example programs and demos |
| [6502-BAS](https://github.com/acwright/6502-BAS) | BASIC program listings |
| [6502-WOZMON](https://github.com/acwright/6502-WOZMON) | Wozmon as a standalone ROM |
| [6502-NOP](https://github.com/acwright/6502-NOP) | An all-NOP ROM, for probing a board during bring-up |
| [6502-DOCS](https://github.com/acwright/6502-DOCS) | The documentation site — the guide, the printable reference cards, branding and label artwork |
| [cffs](https://github.com/acwright/cffs) | Builds CompactFlash disk images for the BIOS filesystem |
| [bastok](https://github.com/acwright/bastok) | Tokenizes BASIC listings into `.prg` images, and back |
| [bin2woz](https://github.com/acwright/bin2woz) | Converts a binary into a Wozmon serial upload |

## Hardware

This repository contains KiCad 7.0+ PCB designs for the boards of the DEV system: the two that make it up, and an LCD board for its bus.

### DEV Board
`Hardware/DEV Board/`

The main board hosting the Teensy 4.1. Provides 65C02 bus emulation, SD card storage, Ethernet, USB keyboard/joystick input, and hardware control buttons (Run/Stop, Step, Reset, Frequency). Includes a bus connector and card slot with level shifters for optional real hardware expansion.

**Fitting the Teensy 4.1.** Use the version with the Ethernet chip, not the `NE` version. Its USB host, Ethernet and clock battery are on pads inside its edge rows, so the board's USB jack (J6), Ethernet jack (J8) and battery holder (BT1) work only once those pads are joined to the board. There are two ways:

1. **Under the Teensy:** pins and sockets that meet the board's pads below, with the two boards about 11 mm apart. Ethernet needs PJRC's [Pins & Socket for Teensy 4.1 Ethernet](https://www.pjrc.com/store/header_socket_3x2.html). Choose this for a board with its top on, or in a case. **Tested:** the tested Rev 1.0 is built this way.
2. **Jumper wires:** headers on top of the Teensy, wired to the board's `USB HOST` (J7), `ETHERNET` (J9) and `VBAT` (J1) headers. This has no test on record.

An 8 MB PSRAM chip on the Teensy's underside is optional, and the tested Rev 1.0 has one. The RAM Card's full 512 KB and the 512 KB and 1 MB cartridge images need it, and the firmware is built differently without it. A Teensy sold with memory already fitted works as it comes: the firmware finds one or two PSRAM chips, 8 or 16 MB each, on either set of pads, and leaves a flash chip on the larger pads unused. Only a single 8 MB chip has been tried on a DEV Board. The steps, the wiring and the checks are in *Fitting the Teensy 4.1* in the build guides ([Rev 1.0](Docs/Build%20Guide/Rev%201.0/DEV%20Build%20Guide.pdf), [Rev 1.1](Docs/Build%20Guide/Rev%201.1/DEV%20Build%20Guide.pdf)), and the parts are in [BOM.md](BOM.md).

### DEV Output Board
`Hardware/DEV Output Board/`

The AV output board hosting a Teensy 4.0 and a 2.4" ILI9341 TFT LCD. Emulates a TMS9918A Video Display Processor and a MOS 6581 SID audio synthesizer, driven in real time via high-speed serial from the DEV Board. The DEV Board sends the same AV packets over USB at the same time, so a browser can render the output in parallel with this board — the two paths are simultaneous, not alternatives.

**Joining it to the DEV Board:** four female-to-female jumper wires, the kind made for 2.54 mm pin headers, from the DEV Board's J2 (`SPI`) to this board's J2 (`SERIAL`). The link crosses over, and this board takes its 3.3 V power over the first wire:

| DEV Board J2 | DEV Output Board J2 | Carries |
|---|---|---|
| 1, `3V3` | 1, `3V3` | This board's power |
| 5, `CS1` (Teensy 4.1 pin 29, TX7) | 2, `RX` (Teensy 4.0 pin 0) | The video and sound packets, at 6 Mbps |
| 3, `CS0` (Teensy 4.1 pin 28, RX7) | 3, `TX` (Teensy 4.0 pin 1) | Nothing yet: the DOB Display firmware doesn't send |
| 8, `GND` | 4, `GND` | Ground |

The DB Emulator uses the DEV Board's `CS0` and `CS1` pins as this serial link, so an SPI device on J2 can use `CS2` only.

This board's Teensy can be programmed over USB with the wires connected; that has caused no problems. Its USB then also powers the DEV Board's Teensy, back through the 3V3 wire, but not the DEV Board's 5 V, so the DEV Board needs its own USB to run.

**On the base plate,** it goes in the Backplane's place, on the same four holes. Its LCD sits in a standard socket, with a pin header, on four female-female M2 × 10 nylon standoffs, each with an M2 nylon washer to make up the height. An M2 × 6 nylon pan head goes in each end of each standoff (eight in all), above the LCD and under the board.

### DEV LCD Board
`Hardware/DEV LCD Board/`

A 320×240 TFT LCD (an Adafruit 2.8" ILI9341 breakout) driven through a 65C22 VIA, on the AC6502 bus. Rev 1.0 was made as the COB LCD Board, and its silkscreen says `6502 LCD BOARD`; it moved here on 2026-11-14.

<!-- Which revision to make: generated by Tools/revision-audit/register.py from Tools/data/orders.json. Edit that file, not this section. -->
## Which revision to make

**Make the newest revision of a board, and check its label first.** The table below gives each board's newest revision. A newer revision fixes what was found on the older ones. Every revision, old and new, is in [REVISIONS.md](REVISIONS.md), with what changed in each.

Each revision carries one of three labels:

- **Tested:** This revision was built and tested.
- **Proven design:** Not built at this revision, but its circuit is proven. Either it is a tested revision's circuit, or each change copies a circuit built and tested on another board or on the bench, or is a textbook circuit that leaves everything the tested revision does as it was. Any other change is silkscreen text, part values, mounting holes, outline clean-up, parts moved a fraction of a millimetre onto their grid, capacitor pitch, socket outlines, a footprint swap with the same holes, a solder jumper's default, the solder mask or paste at a card edge, or tracks rerouted or pours refilled with DRC and the netlist check passing. A builder can treat it as tested.
- **Untested:** The circuit, the power path or the layout changed in a way that only a built board proves, or the board has never been built at all.

[BOM.md](BOM.md) has the parts for every revision, and its known issues.

| Board | Newest revision | Label | Why |
|---|---|---|---|
| DEV Board | 1.1 | **Proven design** | Rev 1.0's circuit, except that J6's CC resistors pull up to `5V_HOST` (56 kΩ), as a USB-C host's should, where Rev 1.0 pulls them down. Nothing Rev 1.0 was tested with changes. Two designators moved. |
| DEV LCD Board | 1.1 | **Proven design** | The DEV's name in the logo, JLCPCB's marker removed; silkscreen only. |
| DEV Output Board | 1.1 | **Proven design** | Silkscreen text only. |
<!-- End of which revision to make -->

<!-- Stock BIOS: generated by Tools/bios/gen.py from Tools/data/bios.json. Edit that file, not this section. -->
## Works with the stock BIOS

Whether each board works with the stock BIOS, and what it takes if not. The stock BIOS for the DEV is **BIOS 1.x**, from the `v1.x` branch of [6502-BIOS](https://github.com/acwright/6502-BIOS). The ACE runs BIOS 2.x, for a 6502-PICOVDP. The DEV can't run BIOS 2.x yet: its DB Emulator firmware is written for BIOS 1.x. The BIOS looks for each card in its own 1 KB window at boot, and uses only what it finds.

- **Compatible:** the BIOS finds the board and uses it, built from its parts list with the jumpers the [Jumpers](#jumpers) table gives. A card counts only on the window the BIOS expects; on another window it's the builder's experiment.
- **After a step:** it works once the builder does what the entry names, beyond the parts list and the jumpers.
- **Not used by the BIOS:** safe beside it, but your own software drives it.
- **Nothing to support:** the board has no registers for the BIOS to find, such as a backplane, a helper behind a card, or a cartridge's programmer.

| Board | Rev | Stock BIOS | Why | Source |
|---|---|---|---|---|
| DEV Board | 1.0, 1.1 | **Compatible** | Its Teensy 4.1 runs `BIOS.bin` from its SD card on an emulated 65C02, with every card the BIOS looks for emulated in its window, IO 1 to IO 8. | [DB Emulator](Firmware/DB%20Emulator/README.md) |
| DEV LCD Board | 1.0, 1.1 | **Not used by the BIOS** | Your own software drives the LCD: the BIOS has no LCD support. In IO 6 the BIOS finds the board's 65C22 VIA at start-up and takes it for a GPIO Card, setting both its ports to inputs for a keyboard, but it never drives the LCD. The VIA goes in IO 6 (`$9400`), the GPIO window, or in a window no other card uses in a machine with a GPIO Card. | README [Jumpers](#jumpers); BIOS 1.x and 2.x `Kernal.asm` `ProbeGPIO`, `InitKBImpl` |
| DEV Output Board | 1.0, 1.1 | **Nothing to support** | No registers on the bus: it shows the DEV Board's emulated video and plays its emulated SID, sent over serial. | [DB Emulator](Firmware/DB%20Emulator/README.md) |

<!-- End of stock BIOS -->

## Firmware

This repository contains [PlatformIO](https://platformio.org/)-based firmware for both boards.

### DB Emulator
`Firmware/DB Emulator/`

Firmware for the Teensy 4.1 on the DEV Board. Provides:

- Cycle-accurate 65C02 emulation
- SD card ROM/cartridge/program loading and memory snapshots
- Ethernet with mDNS (`6502.local`) and an embedded web control interface
- USB keyboard and joystick support (Xbox 360/One)
- AV packet output to both destinations at once — over USB to the browser (Web Serial API) and over hardware UART at 6 Mbps to the DOB Display
- Serial terminal interface (115200 baud)
- Hardware button control (Run/Stop, Step, Reset, Frequency)
- Variable CPU clock speed

See [Firmware/DB Emulator/README.md](./Firmware/DB%20Emulator/README.md) for setup and usage instructions.

### DOB Display
`Firmware/DOB Display/`

Firmware for the Teensy 4.0 on the DEV Output Board. Provides:

- TMS9918A VDP emulation (all four display modes, 256×192 active area)
- MOS 6581 SID audio emulation (3 voices, ADSR envelopes, PWM audio output)
- AV packet stream input at 6 Mbps over hardware UART from the DB Emulator (which also streams the same packets over USB to the browser)

See [Firmware/DOB Display/README.md](./Firmware/DOB%20Display/README.md) for setup and usage instructions.

## CAD
`CAD/`

3D-printable enclosure parts and laser-cut top panels for the DEV system.

**Board images** are in `CAD/Images/<Board>/Rev X/`, all on white, and show a board in up to three states. `Front.png` and `Back.png` show it fully populated, with every part fitted. `Front SMD.png` and `Back SMD.png` show it as it comes from the factory, with only the surface-mount parts JLCPCB fits (the parts its `bom.csv` gives an LCSC number); a board with none has no SMD images. `Front PCB.png` and `Back PCB.png` show the bare board with no parts. All are framed the same way, so each lines up with its `Front.png` or `Back.png`. Every image is a 3D render at the same size, with the black solder mask and white silkscreen the boards are made with.

**Top panels are versioned by board revision**, like `Hardware/`: `CAD/Tops/<Board>/Rev X/`. Each revision has its own complete folder, even when two revisions share the same files. `Parts/` holds the parts for a whole computer, not for one board, each in its own folder (`Parts/DEV Multi-Board Plate/`, `Parts/Corner/`), so it isn't versioned; a part kept in more than one repository, such as the Corner, is the same file in each. `Drawings/` holds the drawings: the plate's mounting drawing and the parts' dimensioned drawings.

The base plate is the **DEV Multi-Board Plate**, in [`CAD/Parts/DEV Multi-Board Plate/`](CAD/Parts/DEV%20Multi-Board%20Plate/). Its [mounting drawing](CAD/Drawings/DEV%20Multi-Board%20Plate%20Mounting%20Drawing.png) ([SVG](CAD/Drawings/DEV%20Multi-Board%20Plate%20Mounting%20Drawing.svg)) shows where the DEV Board and a Backplane mount on the base plate, with every hole's position and the hardware the build needs. The Backplane is the standard passive one from [6502-COB](https://github.com/acwright/6502-COB). The DEV Output Board mounts on the same four holes, in its place. The plate is a stack of three 3 mm acrylic layers.

Its [dimensioned drawing](CAD/Drawings/DEV%20Multi-Board%20Plate%20Drawing.png) ([SVG](CAD/Drawings/DEV%20Multi-Board%20Plate%20Drawing.svg)) is the plate as it is cut: its outline, every hole's position and size, and the material.

The **printed parts** of the computer: the **Corner** ([drawing](CAD/Drawings/Corner%20Drawing.png), [STL](CAD/Parts/Corner/Corner.stl)), the **Reset Button** ([drawing](CAD/Drawings/Reset%20Button%20Drawing.png), [STL](CAD/Parts/Reset%20Button/Reset%20Button.stl)) and the **SMD Reset Button** ([drawing](CAD/Drawings/SMD%20Reset%20Button%20Drawing.png); its STL is made once its drawing is approved), which goes over the DEV Board's four low surface-mount buttons. Each is made from the data file beside its STL, which lists its shape step by step.

**The plate's data** is a file beside its cut file, `DEV Multi-Board Plate.json`: which boards go on the plate, at which revision, where each sits and which way round, and where the printed parts go. Each top's data is a file beside its cut file (`<Board> Top.json`, or an enclosure's `Top.json`): the top as it is cut, opening by opening, and when its drawing was approved. Each board's outline, holes and parts are in `CAD/Boards/`, measured once by `Tools/forge/forge measure "Board/Rev"`. `Tools/forge/forge make NAME` makes a part's cut file, STL, mock-up and drawing from that data. Edit the data, not the generated files. Beside each top is its mock-up, `<Board> Top Mockup.png`: the board rendered from above, to scale, with the top drawn over it as frosted acrylic, to see how the top lines up before cutting it. The SVGs are what a laser cutter takes. Beside each is its STL, the same part as one 3 mm layer, for a builder who prints the plate or a top instead (stretch it in the slicer for a thicker part). LightBurn and slicer files (`.lbrn2`, `.3mf`, `.bgcode`) are set up for one maker's machines and aren't kept in this repository.

## Production
`Production/`

[REVISIONS.md](REVISIONS.md) lists every board revision: whether it was made, its JLCPCB order, the commit it was made from, and what fits it.

JLCPCB-ready Gerber files and BOM/CPL for PCB fabrication and assembly.

## Schematics
`Schematics/`

PDF schematics for each board.

## Shared lines

Five lines of the 6502 bus are shared by every board on it: `RESB`, `IRQB`, `NMIB`, `RDY` and `BE`. A board may pull one of these lines low, and nothing drives one high. Each line is held high by one 10kΩ pull-up resistor to VCC, on the board with the CPU: the ACE Board, the KIM Board, the VCS Board, the VCS Main Board, the COB CPU Card or CPU Card Pro, or the DEV Board. No other board has one. Two pull-ups on the same line would sit in parallel and lower its resistance, so a card that adds its own pull-up changes the machine for every other board. The VIAs and PIAs in the BOMs, the W65C22N and W65C21N, have open-drain interrupt outputs for this reason.

**Interrupt outputs.** Whatever drives `IRQB` or `NMIB` may only pull it low. Every board is drawn for the parts in its BOM and works as shipped, with no jumper to cut or bridge:

- **A part whose interrupt output is open-drain** (the W65C22N, W65C21N, W65C21S, R6551AP, DS1511Y, DS1501 and TMS9918A) drives the line directly, or through a diode with a solder jumper across it that ships bridged. The diode is fitted either way. To use a part that drives its interrupt high as well as low instead, such as a W65C22S or a replacement of your own, cut the jumper: the diode then lets the part only pull the line low. A board with no diode in the line can't take such a part. Of the two WDC port chips, only the VIA changes with its suffix: the W65C22S drives its interrupt both ways, but the W65C21S's two interrupt outputs are open-drain, as the W65C21N's are, so a PIA needs no diode.
- **A part that drives its interrupt high as well as low** (the pico9918, the VERA module, and a microcontroller such as the ATmega1284 or a Raspberry Pi Pico) reaches the line through a diode, a BAT85 or a 1N914, with its cathode toward the part. Where a solder jumper sits across that diode, it ships open. The diode is then the only path to the line, so fit it, and never bridge the jumper, because the part would then hold the line high against every other interrupt source.
- **A microcontroller wired to the line directly,** as on the ACE Board, the Mega Helper and the Flash Helper, drives it open-drain in its firmware: it sets the pin low or leaves it as an input, and never drives it high.

The *Jumpers* section below gives each board's interrupt jumper.

The same holds where a board has its own reset circuit. A reset switch, its timer and the transistor that pulls `RESB` low can be on any board, such as the COB Backplane Pro or the Clock Card, but the `RESB` pull-up is only ever on the board with the CPU. Each of those boards draws its pull-ups together, in one group on its schematic.

The DEV Board is the exception on `RESB`. It stands in for a Main Board, so it owns reset: its Reset button goes to the Teensy, and the Teensy drives `RESB` onto the bus through U3, a level shifter that only sends signals out, as it drives `PHI2`. U3 holds `RESB` high or low, so the DEV Board has no `RESB` pull-up, and nothing else on its bus may pull `RESB` low. Connect a DEV only to a passive backplane, never to the COB Backplane Pro, whose reset circuit would pull against U3.

**Not compatible with the DEV Board** (all COB boards, every revision):

- **RTC Card:** its clock chip can pull `RESB` low against U3. The DEV's clock is the Teensy's own.
- **Clock Card:** it drives `PHI2` and pulls `RESB` low, and U3 drives both.
- **Clock Helper:** it halts and steps a real CPU through `RDY`. The DEV Board has its own Run/Stop and Step buttons.
- **Blinkenlights Card:** the DEV's CPU and memory are inside the Teensy and their traffic stays there, so the LEDs wouldn't show the program running.
- **Mega Helper:** its Arduino Mega is wired to drive the bus, and the DEV Board can't let go of it.

The DEV Board can't release the bus, so `BE` is unsupported.

`SOB` is a CPU pin that isn't on the bus. It is tied to VCC, directly or through a 10kΩ resistor.

A few chips have a pull-up of their own inside the chip, such as an ATmega's reset pin. Where such a pin is wired to `RESB`, its pull-up of 30–60kΩ sits in parallel with the 10kΩ one. That's harmless, because whatever pulls `RESB` low can sink the extra current many times over.

A revision that doesn't follow this yet says so in its known issues in [BOM.md](BOM.md), with what to fit or remove.

## Extra pins: `EXP0`–`EXP3` and `HRDB`

`EXP` stands for "extra pin". Four pins of the 6502 bus are left for a builder's own use: pin 4 is `EXP1`, pin 6 is `EXP0`, pin 19 is `EXP3` and pin 21 is `EXP2`.

Pins 4 and 6 have a second job. A cartridge ties both of them to GND. That pulls `HRDB` ("High ROM disable bar", active low) low on the board with the ROM, which takes `$C000–$FFFF` away from the ROM so that the cartridge answers there instead. So in a build that uses cartridges, pins 4 and 6 are reserved for `HRDB`, and nothing else may drive them. They are free as `EXP1` and `EXP0` only in a build that never uses cartridges. `EXP2` and `EXP3` are always free.

How the boards treat pins 4 and 6:

- **The ACE Board, the KIM Board and the VCS Board** join them to their ROM's `HRDB` input, and their silk says `HRDB`. The VCS Main Board joins them the same way from Rev 1.1.
- **The COB Memory Card** joins them to its `HRDB` only through jumpers: fit two shunts on J2, or bridge JP1 and JP2, in a COB that takes cartridges. It is the only board with these jumpers, because the COB is the experimenter's build. The VCS Main Board Rev 1.0 had them too (J5, or JP3 and JP4); fit them, because the VCS always takes cartridges.
- **A cartridge** (the ROM Cart, the Flash Cart, the KIM Keypad Card) ties them to GND.
- **A board that only carries the bus through**, such as a backplane or a helper, calls them `EXP1` and `EXP0`, as its silk does, and a note on its schematic says what they carry.

<!-- Jumpers: generated by Tools/jumpers/gen.py from Tools/data/jumpers.json. Edit that file, not this section. -->
## Jumpers

Some boards have solder jumpers, and pin headers that take a shunt. The tables below give every one: what it's for, how the board is shipped, and what to do with it. The **Needed** column marks the ones that matter:

- **To run**: the board doesn't work until this is set. Set it before the first power-up.
- **For serial**, **For interrupts**, **For cartridges**: the board runs without it, but that feature doesn't.
- Blank: leave it as shipped unless you want what it offers.

Where a header needs a shunt, the board's BOM lists it.

**DEV LCD Board**

| Rev | Jumper | What it's for | As shipped | What to do | Needed |
|---|---|---|---|---|---|
| 1.0, 1.1 | J2 | I/O window: one shunt picks the 1 KB window the board answers in. | No shunt. | Fit the shunt beside `$9400`: IO 6, the GPIO window, as the board's VIA is a 65C22, the GPIO Card's chip. The BIOS has no LCD support, so your own software drives the LCD. Two boards can't share a window: in a machine with a GPIO Card, which the BIOS needs in IO 6, fit the shunt beside a window no other card uses. | To run |
| 1.0, 1.1 | JP1 | Across D2, the diode in the W65C22N's interrupt line. | Bridged. | Leave it. The W65C22N's interrupt output is open-drain: it only pulls the line low, so the board works as shipped and D2 isn't needed. To fit a part that drives its interrupt high as well as low, such as a W65C22S, cut JP1 so the interrupt goes through D2. |  |

<!-- End of jumpers -->

<!-- Off-board headers: generated by Tools/offboard/gen.py from Tools/offboard/offboard.json, Tools/data/offboard.json and the PCB files. Edit those, not this section. -->
## Off-board headers

Some boards have small headers, such as `RESET SW`, `CLOCK ENBL SW`, `POWER LED` and `VCC`, that a standard build leaves empty. They are for a machine built into a full enclosure, which AC6502 doesn't offer today. In such a build, the parts a person handles are mounted on the case and wired to the board through these headers: the power jack, the switches, the LEDs and the keyboard. The matching parts on the board are then left off. For example, an ACE Board can sit inside a case with its power jack, power switch and key switches left off, and a Keyboard Helper as its keyboard.

To build a board for a case:

1. Fit the header, and wire the part on the case to it. The table says what goes on each pin.
2. Leave off the parts on the board that the table names. A button on the case can work beside the board's own button, but some parts, such as an LED that shares the board's resistor, can't share.
3. Set any jumper the table mentions. The [Jumpers](#jumpers) section has the rest.

The connector follows the kind of build. A single-board machine, the ACE Board, the KIM Board or the VCS Board, uses plain 2.54 mm pin headers, which are simpler and cheaper. A board in a multi-board machine, every COB board and the separate boards of the VCS, the DEV and the KIM, uses JST XH, the family's standard for these headers.

The table lists every off-board header on each board's newest revision, read from the board's PCB file.

| Board | Rev | Header | Label | Connector | What it's for | Leave off |
|---|---|---|---|---|---|---|
| DEV Board | 1.1 | J3 | `PANEL` | Pin header, 2×4, 2.54 mm | Four buttons on the case, each between its pin and ground: Run/Stop on pin 1, Step on pin 3, Clock on pin 5 and Reset on pin 7. Pins 2, 4, 6 and 8 are ground. Each button is wired across one of SW1–SW4, the board's own buttons. | SW1–SW4, if the case covers them. Both sets of buttons work if they stay. |

<!-- End of off-board headers -->

## Docs
`Docs/`

**Build guides** (PDF, for printing), one for each revision of the DEV, for the computer you are assembling:
- **[DEV Rev 1.0 Build Guide](Docs/Build%20Guide/Rev%201.0/DEV%20Build%20Guide.pdf)**: the DEV Board, the DEV Output Board and the DEV LCD Board at Rev 1.0, which need nothing beyond their parts lists: a check of the DEV Board's pull-ups, and an optional, untried change to its USB-C port. Then the jumpers, the programmed parts, fitting the Teensy 4.1 and the first power-on.
- **[DEV Rev 1.1 Build Guide](Docs/Build%20Guide/Rev%201.1/DEV%20Build%20Guide.pdf)**: the same boards at Rev 1.1. Rev 1.1 needs no hand work, and the guide says so: it gives the boards, the programmed parts, how to fit the Teensy 4.1, the meter check and the first power-on.

`Tools/forge/forge make guides` builds both (with `Tools/build-notes/`) from the boards' PCB files and the guides' sources in `Tools/data/build-notes/`.

## Bench

**[Bench](Bench/README.md)**: the log of every bench session on the DEV, with the sessions' raw logs, and a pointer to each session on another machine that used a board from this repository.

## Libraries
`Libraries/`

Shared KiCad symbol and footprint libraries used across all AC6502 hardware projects, with their 3D models in `Models/`. A part is named for what it is and its shape, such as `RJ45 Jack LED` or `CR2032 Holder`, never for a manufacturer's part number, so a replacement part with the same footprint fits without renaming anything. The part numbers to buy are in [BOM.md](BOM.md). Every AC6502 repository carries the same copy of each part.

## Bill of Materials

Every part for every board, by revision, is in **[BOM.md](BOM.md)**, with supplier numbers, known issues, build notes and files to upload to Digi-Key and Mouser. What changed in each revision, and what is known about each one, is in **[REVISIONS.md](REVISIONS.md)**.

## License

Hardware designs are released under the [CERN Open Hardware Licence Version 2 – Permissive](https://ohwr.org/cern_ohl_p_v2.txt).  
Firmware is released under the MIT License — [DB Emulator](./Firmware/DB%20Emulator/LICENSE), [DOB Display](./Firmware/DOB%20Display/LICENSE).
