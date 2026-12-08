# Bill of materials: 6502-DEV

Every part for every board in this repository, by revision, with supplier numbers.

## How to use this

1. **Find your board and revision** in [Which revision do I have?](#which-revision-do-i-have)
2. **Read the [known issues](#known-issues)** for that revision, because they change what you buy or fit.
3. **Order from the table for your revision.** Each revision links to files you can upload to Digi-Key and Mouser. Those files are for one board, so multiply the quantities if you're building more. If a site asks which column is which, the first column is its part number and the third is the quantity. A cart only holds what that supplier sells, so check the table for anything else, such as chips from Jameco.
4. **Set the jumpers** before the first power-up. The README's [Jumpers](README.md#jumpers) section says which ones each board needs, and the table for your revision lists the shunts.

**Pre-soldered parts.** Some boards on Tindie come with their surface-mount parts already soldered. Parts marked **Yes** under Pre-soldered are the ones soldered on those boards. Check your listing, because others are sold as a bare PCB. Each revision that has such parts also has a `through-hole` cart that leaves them out. To solder a bare board yourself, use the full cart.

**Suppliers.** Every part has one set of numbers, so the same resistor is the same order line on every board. The numbers were read from Digi-Key and Mouser on 2026-11-04, and stock changes. A blank supplier cell means that supplier doesn't sell the part, or only sells it in bulk.

**The `bom.csv` files** under `Production/` are for JLCPCB assembly. They list the same parts. A blank LCSC cell there means JLCPCB doesn't place that part, and JLCPCB's "missing parts" warning about it is expected.

## Which revision do I have?

Look on the board: the silk prints the revision next to the copyright line. [REVISIONS.md](REVISIONS.md) has the facts for each one, and its history lists what changed between them.

**To make a new board, make the newest revision**, and check its label first. The README's [Which revision to make](README.md#which-revision-to-make) explains the three labels: **Tested**, **Proven design** and **Untested**.

| Board | Revision | What the silk says | Status | Label |
|---|---|---|---|---|
| [DEV Board](#dev-board) | 1.0 | Rev 1.0 | Made, tested | **Tested** |
| [DEV Board](#dev-board) | 1.1 | Rev 1.1 | Drawn, not made yet | **Proven design**: rev 1.0's circuit, except that J6's CC resistors pull up to `5V_HOST` (56 kΩ), as a USB-C host's should, where Rev 1.0 pulls them down. Nothing Rev 1.0 was tested with changes. Two designators moved |
| [DEV LCD Board](#dev-lcd-board) | 1.0 | Rev 1.0 | Made, tested | **Tested** |
| [DEV LCD Board](#dev-lcd-board) | 1.1 | Rev 1.1 | Drawn, not made yet | **Proven design**: the DEV's name in the logo, JLCPCB's marker removed; silkscreen only |
| [DEV Output Board](#dev-output-board) | 1.0 | Rev 1.0 | Made, tested | **Tested** |
| [DEV Output Board](#dev-output-board) | 1.1 | Rev 1.1 | Drawn, not made yet | **Proven design**: silkscreen text only |

## Known issues

These change what you buy or fit. The boards themselves stay as they were made.

| Board | Revision | Parts | Issue |
|---|---|---|---|
| DEV Board | 1.0 | R1–R4 | Fit 10k, not 1k. If your board came with 1k soldered here, replace it. See the build notes. |
| DEV Board | 1.0 | BT1 | `BAT-HLD-001-THM`, on the tested boards, is obsolete. `BAT-HLD-001-THM-TR` is its listed continuation, with no stock today and no board built with it yet. |
| DEV Board | 1.1 | BT1 | `BAT-HLD-001-THM`, on the tested boards, is obsolete. `BAT-HLD-001-THM-TR` is its listed continuation, with no stock today and no board built with it yet. |

### Build notes

How to build each board, where it needs more than its parts list.

<!-- Build notes: hand-written. Tools/bom/gen_bom.py keeps everything between these two markers. -->

**Build guides:** each revision of the DEV has a printed guide for the whole computer, in `Docs/Build Guide/`: the [DEV Rev 1.0 Build Guide](Docs/Build%20Guide/Rev%201.0/DEV%20Build%20Guide.pdf) and the [DEV Rev 1.1 Build Guide](Docs/Build%20Guide/Rev%201.1/DEV%20Build%20Guide.pdf). Each follows these notes, step by step, with figures, the jumpers, the meter checks and the first power-on.

**DEV Board**

**Rev 1.0's limits:**
- **Pull-ups:** fit 10kΩ for R1–R4, as the parts list says. Rev 1.0 was first drawn with 1kΩ there, and its files have said 10kΩ since 2026-11-04. With a 1kΩ pull-up, a device that pulls `IRQB` low sinks 5 mA, more than the 3.2 mA that the W65C22's and W65C21's IRQ outputs are rated for.

**Building a Rev 1.0:** nothing to do, as built. Rev 1.1 moves two designators on the silkscreen, and pulls J6's CC pins up to `5V_HOST` through R9 and R10 (56 kΩ), as a USB-C host should; Rev 1.0 pulls them down to GND. A keyboard or controller through a USB-A adapter, or one that simply runs from VBUS, works on Rev 1.0, as tested. A device on a USB-C to USB-C cable that waits for a host's pull-up may stay off. To make a Rev 1.0 match Rev 1.1 (optional, not yet tried): lift the GND end of R9 and of R10 (pad 1, away from J6's CC tracks) off its pad, and wire both lifted ends to `5V_HOST` at J7 pin 1. The [DEV Rev 1.0 Build Guide](Docs/Build%20Guide/Rev%201.0/DEV%20Build%20Guide.pdf) has the pull-up check as change 1 and this optional change as change 2, each with a figure.

**Fitting the Teensy 4.1 (Rev 1.0 and Rev 1.1):** it plugs into two 1×24 sockets. Its USB host, Ethernet and clock battery (`VBAT`) are on pads inside its edge rows, so J6, J8 and BT1 do nothing until those pads are joined to the board, in one of two ways. Both build guides have the steps, the figures, the pin-to-pin wiring and the meter checks.
- **Option 1, under the Teensy (tested: the tested Rev 1.0 is built this way):** pin headers under it and 8.5 mm sockets on the board, for the edge rows, the USB host and the row with `VBAT`. For Ethernet, PJRC's [pins and socket](https://www.pjrc.com/store/header_socket_3x2.html), the socket under the Teensy and the longer pins on the board; J9's header is too short for this. The two boards end up about 11 mm apart. Choose this for a board with its top on, or in a case. J1, J7 and J9 aren't needed.
- **Option 2, jumper wires:** headers on top of the Teensy, wired to J7 (`USB HOST`), J9 (`ETHERNET`) and J1 (`VBAT`, its `+`). The wiring comes from the schematic, and has no test on record. It needs a second 2×3 2 mm header like J9, a 1×5 header and a single pin cut from the strip, six 2.54 mm female-to-female jumper wires, and six 2 mm ones or the ribbon cable from PJRC's [Ethernet kit](https://www.pjrc.com/store/ethernet_kit.html). Allow about 30 mm above the board for the plugs.
- **The PSRAM chip** is optional, soldered to the smaller pads on the Teensy's underside before any header. With it, the RAM Card has its full 512 KB and every cartridge image loads, to 1 MB. Without it, the RAM Card has 32 KB, the 512 KB and 1 MB images are refused, and `-D MEM_EXTMEM` has to come out of `platformio.ini` before you build the firmware. It clears the board and option 1's headers: the tested Rev 1.0 has a PSRAM chip and option 1 together.
- **A Teensy with memory already fitted**, as some sellers offer it, needs no chip from this list. The firmware finds one or two PSRAM chips, 8 or 16 MB each (AP Memory's APS6404L and its equivalents, or ISSI's IS66WVS16M8FBLL), on either set of pads, and leaves a flash chip on the larger pads unused. It uses less than 2 MB, so a second chip or a 16 MB chip adds nothing. Only a single 8 MB chip has been tried on a DEV Board, on the larger pads.

**What it connects to:**
- **`RESB`:** the DEV Board stands in for a Main Board, so it owns reset. The Teensy drives `RESB` onto the bus through U3, a level shifter that only sends signals out, so there's no `RESB` pull-up, and nothing else may pull `RESB` low. Connect a DEV only to a passive backplane, never to the COB Backplane Pro, whose reset circuit would pull against U3.
- **Not compatible** (all COB boards, every revision):
  - **RTC Card:** its clock chip can pull `RESB` low against U3. The DEV's clock is the Teensy's own.
  - **Clock Card:** it drives `PHI2` and pulls `RESB` low, and U3 drives both.
  - **Clock Helper:** it halts and steps a real CPU through `RDY`. The DEV Board has its own Run/Stop and Step buttons.
  - **Blinkenlights Card:** the DEV's CPU and memory are inside the Teensy and their traffic stays there, so the LEDs wouldn't show the program running.
  - **Mega Helper:** its Arduino Mega is wired to drive the bus, and the DEV Board can't let go of it.
- **`BE`:** unsupported, because the DEV Board can't release the bus.

**DEV LCD Board**

**Building a Rev 1.0:** nothing to do. Rev 1.1 changes only the silkscreen: the logo carries the DEV's name and JLCPCB's order-number marker is gone; a Rev 1.0 is built and used the same way.

**DEV Output Board**

**Building a Rev 1.0:** nothing to do. Rev 1.1 changes only the silkscreen. J1 reads `AUDIO`, with a `+` beside pin 1, where a Rev 1.0's reads `SPEAKER`. On both revisions J1 is an audio output for an amplified speaker or a line input, not for a bare speaker, and pin 1 is the signal, pin 2 ground.

<!-- End of build notes. -->

## DEV Board

### DEV Board Rev 1.1

Drawn, not made yet. **Proven design**: rev 1.0's circuit, except that J6's CC resistors pull up to `5V_HOST` (56 kΩ), as a USB-C host's should, where Rev 1.0 pulls them down. Nothing Rev 1.0 was tested with changes. Two designators moved.

Cart files: [digikey.csv](BOM/DEV%20Board/Rev%201.1/digikey.csv), [mouser.csv](BOM/DEV%20Board/Rev%201.1/mouser.csv), [digikey-through-hole.csv](BOM/DEV%20Board/Rev%201.1/digikey-through-hole.csv), [mouser-through-hole.csv](BOM/DEV%20Board/Rev%201.1/mouser-through-hole.csv)

| Reference | Qty | Value | Part | Digi-Key | Mouser | Other | Pre-soldered |
|---|---|---|---|---|---|---|---|
| BT1 | 1 | CR2032 | TE Connectivity Linx BAT-HLD-001-THM-TR | [343-BAT-HLD-001-THM-TRCT-ND](https://www.digikey.com/en/products/filter?keywords=343-BAT-HLD-001-THM-TRCT-ND) |  |  | |
| C1–C8 | 8 | 100nF | YAGEO CC0805KRX7R9BB104 | [311-1140-1-ND](https://www.digikey.com/en/products/filter?keywords=311-1140-1-ND) | [603-CC805KRX7R9BB104](https://www.mouser.com/ProductDetail/603-CC805KRX7R9BB104) | LCSC [C49678](https://www.lcsc.com/search?q=C49678) | Yes |
| J1 | 1 | VBAT | Pin header 1×2, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  | |
| J2 | 1 | SPI | Pin header 2×4, 2.54 mm, cut from a strip | [S2011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S2011EC-40-ND) | [649-67996-140HLF](https://www.mouser.com/ProductDetail/649-67996-140HLF) |  | |
| J3 | 1 | PANEL | Pin header 2×4, 2.54 mm, cut from a strip | [S2011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S2011EC-40-ND) | [649-67996-140HLF](https://www.mouser.com/ProductDetail/649-67996-140HLF) |  | |
| J4 | 1 | 6502 Card Connector | TE Connectivity 5-5530843-4 | [A31723-ND](https://www.digikey.com/en/products/filter?keywords=A31723-ND) | [571-5-5530843-4](https://www.mouser.com/ProductDetail/571-5-5530843-4) |  | |
| J5 | 1 | 6502 Bus | Würth Elektronik 61204021621 | [732-5401-ND](https://www.digikey.com/en/products/filter?keywords=732-5401-ND) | [710-61204021621](https://www.mouser.com/ProductDetail/710-61204021621) |  | |
| J6 | 1 | USB Host | G-Switch GT-USB-7010ASV |  |  | LCSC [C2988369](https://www.lcsc.com/search?q=C2988369) | Yes |
| J7 | 1 | USB HOST | Pin header 1×5, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  | |
| J8 | 1 | RJ45_LED | Taoglas TMJDD111B083FC2A1D | [931-TMJDD111B083FC2A1D-ND](https://www.digikey.com/en/products/filter?keywords=931-TMJDD111B083FC2A1D-ND) | [960-TDD111B083FC2A1D](https://www.mouser.com/ProductDetail/960-TDD111B083FC2A1D) |  | |
| J9 | 1 | ETHERNET | Adam Tech 2PH2-06-UA | [2057-2PH2-06-UA-ND](https://www.digikey.com/en/products/filter?keywords=2057-2PH2-06-UA-ND) | [200-TMM10301TD](https://www.mouser.com/ProductDetail/200-TMM10301TD) |  | |
| R1–R4 | 4 | 10k | YAGEO RC0805FR-0710KL | [311-10.0KCRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-10.0KCRCT-ND) | [603-RC0805FR-0710KL](https://www.mouser.com/ProductDetail/603-RC0805FR-0710KL) | LCSC [C17414](https://www.lcsc.com/search?q=C17414) | Yes |
| R5–R8 | 4 | 1k | YAGEO RC0805FR-071KL | [311-1.00KCRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-1.00KCRCT-ND) | [603-RC0805FR-071KL](https://www.mouser.com/ProductDetail/603-RC0805FR-071KL) | LCSC [C17513](https://www.lcsc.com/search?q=C17513) | Yes |
| R9, R10 | 2 | 56k | YAGEO RC0805FR-0756KL | [311-56.0KCRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-56.0KCRCT-ND) | [603-RC0805FR-0756KL](https://www.mouser.com/ProductDetail/603-RC0805FR-0756KL) | LCSC [C169923](https://www.lcsc.com/search?q=C169923) | Yes |
| R11 | 1 | 150 | YAGEO RC0805FR-07150RL | [311-150CRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-150CRCT-ND) | [603-RC0805FR-07150RL](https://www.mouser.com/ProductDetail/603-RC0805FR-07150RL) | LCSC [C17471](https://www.lcsc.com/search?q=C17471) | Yes |
| SW1 | 1 | Run/Stop | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | Yes |
| SW2 | 1 | Step | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | Yes |
| SW3 | 1 | Clock | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | Yes |
| SW4 | 1 | Reset | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | Yes |
| U1–U3, U5, U6 | 5 | SN74LVC4245APWR | Texas Instruments SN74LVC4245APWR | [296-12183-1-ND](https://www.digikey.com/en/products/filter?keywords=296-12183-1-ND) | [595-SN74LVC4245APWR](https://www.mouser.com/ProductDetail/595-SN74LVC4245APWR) | LCSC [C7859](https://www.lcsc.com/search?q=C7859) | Yes |
| U4 | 1 | Teensy4.1 | Teensy4.1, Teensy41 |  |  | [PJRC](https://www.pjrc.com/store/teensy41.html) | |
| U4 | 2 | | Pin socket 1×24, 2.54 mm, 8.5 mm tall | [S7022-ND](https://www.digikey.com/en/products/filter?keywords=S7022-ND) | [200-SSW12401TS](https://www.mouser.com/ProductDetail/200-SSW12401TS) |  | |
| U4, option 1 | 2 | | Pin socket 1×5, 2.54 mm, 8.5 mm tall | [S6103-ND](https://www.digikey.com/en/products/filter?keywords=S6103-ND) | [200-SSW10501TS](https://www.mouser.com/ProductDetail/200-SSW10501TS) |  | |
| U4, option 1 | 1 | | Pins and socket for the Teensy 4.1's Ethernet, 2×3, 2 mm, sold as a pair |  |  | [PJRC](https://www.pjrc.com/store/header_socket_3x2.html) | |
| U4, optional | 1 | | AP Memory APS6404L-3SQR-SN, 8 MB PSRAM |  | [878-APS6404L-3SQR-SN](https://www.mouser.com/ProductDetail/878-APS6404L-3SQR-SN) | [PJRC](https://www.pjrc.com/store/psram.html) | |

Pin headers are cut from strips, and the cart files count whole strips.

The pin headers under the Teensy, two 1×24 and, for option 1, two 1×5, are cut from the strips. *Option 1* is the Teensy's USB host, Ethernet and clock battery joined to the board by pins and sockets under it. For option 2, jumper wires, take the option 1 rows out of your cart. The PSRAM chip is optional, and the Mouser cart includes it. See the build notes, *Fitting the Teensy 4.1*.

- **BT1:** Retainer for a CR2032 cell. BAT-HLD-001-THM, on the tested boards, is obsolete; this is its listed continuation. Digi-Key has none in stock today.
- **J5:** Male box header with a keying notch, for a 40-way ribbon cable.
- **J6:** What LCSC C2988369 is. The footprint is HRO TYPE-C-31-M-12, and JLCPCB placed this part on the made boards.
- **J8:** Replaces WIZnet J1B1211CCD, now discontinued, which older builds used. Its pinout, LEDs and pad positions match this footprint on the datasheet. No board has been built with it yet.
- **J9:** Mouser sells Samtec TMM-103-01-T-D, the same 2 mm 2×3; its Adam Tech listing has a minimum of 10,000.
- **U4:** The Teensy 4.1 with the Ethernet chip, not the `NE` version, which has none.

### DEV Board Rev 1.0

Made, tested. **Tested**.

Cart files: [digikey.csv](BOM/DEV%20Board/Rev%201.0/digikey.csv), [mouser.csv](BOM/DEV%20Board/Rev%201.0/mouser.csv), [digikey-through-hole.csv](BOM/DEV%20Board/Rev%201.0/digikey-through-hole.csv), [mouser-through-hole.csv](BOM/DEV%20Board/Rev%201.0/mouser-through-hole.csv)

| Reference | Qty | Value | Part | Digi-Key | Mouser | Other | Pre-soldered |
|---|---|---|---|---|---|---|---|
| BT1 | 1 | CR2032 | TE Connectivity Linx BAT-HLD-001-THM-TR | [343-BAT-HLD-001-THM-TRCT-ND](https://www.digikey.com/en/products/filter?keywords=343-BAT-HLD-001-THM-TRCT-ND) |  |  | |
| C1–C8 | 8 | 100nF | YAGEO CC0805KRX7R9BB104 | [311-1140-1-ND](https://www.digikey.com/en/products/filter?keywords=311-1140-1-ND) | [603-CC805KRX7R9BB104](https://www.mouser.com/ProductDetail/603-CC805KRX7R9BB104) | LCSC [C49678](https://www.lcsc.com/search?q=C49678) | Yes |
| J1 | 1 | VBAT | Pin header 1×2, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  | |
| J2 | 1 | SPI | Pin header 2×4, 2.54 mm, cut from a strip | [S2011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S2011EC-40-ND) | [649-67996-140HLF](https://www.mouser.com/ProductDetail/649-67996-140HLF) |  | |
| J3 | 1 | PANEL | Pin header 2×4, 2.54 mm, cut from a strip | [S2011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S2011EC-40-ND) | [649-67996-140HLF](https://www.mouser.com/ProductDetail/649-67996-140HLF) |  | |
| J4 | 1 | 6502 Card Connector | TE Connectivity 5-5530843-4 | [A31723-ND](https://www.digikey.com/en/products/filter?keywords=A31723-ND) | [571-5-5530843-4](https://www.mouser.com/ProductDetail/571-5-5530843-4) |  | |
| J5 | 1 | 6502 Bus | Würth Elektronik 61204021621 | [732-5401-ND](https://www.digikey.com/en/products/filter?keywords=732-5401-ND) | [710-61204021621](https://www.mouser.com/ProductDetail/710-61204021621) |  | |
| J6 | 1 | USB Host | G-Switch GT-USB-7010ASV |  |  | LCSC [C2988369](https://www.lcsc.com/search?q=C2988369) | Yes |
| J7 | 1 | USB HOST | Pin header 1×5, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  | |
| J8 | 1 | RJ45_LED | Taoglas TMJDD111B083FC2A1D | [931-TMJDD111B083FC2A1D-ND](https://www.digikey.com/en/products/filter?keywords=931-TMJDD111B083FC2A1D-ND) | [960-TDD111B083FC2A1D](https://www.mouser.com/ProductDetail/960-TDD111B083FC2A1D) |  | |
| J9 | 1 | ETHERNET | Adam Tech 2PH2-06-UA | [2057-2PH2-06-UA-ND](https://www.digikey.com/en/products/filter?keywords=2057-2PH2-06-UA-ND) | [200-TMM10301TD](https://www.mouser.com/ProductDetail/200-TMM10301TD) |  | |
| R1–R4 | 4 | 10k | YAGEO RC0805FR-0710KL | [311-10.0KCRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-10.0KCRCT-ND) | [603-RC0805FR-0710KL](https://www.mouser.com/ProductDetail/603-RC0805FR-0710KL) | LCSC [C17414](https://www.lcsc.com/search?q=C17414) | Yes |
| R5–R8 | 4 | 1k | YAGEO RC0805FR-071KL | [311-1.00KCRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-1.00KCRCT-ND) | [603-RC0805FR-071KL](https://www.mouser.com/ProductDetail/603-RC0805FR-071KL) | LCSC [C17513](https://www.lcsc.com/search?q=C17513) | Yes |
| R9, R10 | 2 | 56k | YAGEO RC0805FR-0756KL | [311-56.0KCRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-56.0KCRCT-ND) | [603-RC0805FR-0756KL](https://www.mouser.com/ProductDetail/603-RC0805FR-0756KL) | LCSC [C169923](https://www.lcsc.com/search?q=C169923) | Yes |
| R11 | 1 | 150 | YAGEO RC0805FR-07150RL | [311-150CRCT-ND](https://www.digikey.com/en/products/filter?keywords=311-150CRCT-ND) | [603-RC0805FR-07150RL](https://www.mouser.com/ProductDetail/603-RC0805FR-07150RL) | LCSC [C17471](https://www.lcsc.com/search?q=C17471) | Yes |
| SW1 | 1 | Run/Stop | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | |
| SW2 | 1 | Step | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | |
| SW3 | 1 | Clock | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | |
| SW4 | 1 | Reset | TS-1187A-B-A-B |  |  | LCSC [C318884](https://www.lcsc.com/search?q=C318884) | |
| U1–U3, U5, U6 | 5 | SN74LVC4245APWR | Texas Instruments SN74LVC4245APWR | [296-12183-1-ND](https://www.digikey.com/en/products/filter?keywords=296-12183-1-ND) | [595-SN74LVC4245APWR](https://www.mouser.com/ProductDetail/595-SN74LVC4245APWR) | LCSC [C7859](https://www.lcsc.com/search?q=C7859) | Yes |
| U4 | 1 | Teensy4.1 | Teensy4.1, Teensy41 |  |  | [PJRC](https://www.pjrc.com/store/teensy41.html) | |
| U4 | 2 | | Pin socket 1×24, 2.54 mm, 8.5 mm tall | [S7022-ND](https://www.digikey.com/en/products/filter?keywords=S7022-ND) | [200-SSW12401TS](https://www.mouser.com/ProductDetail/200-SSW12401TS) |  | |
| U4, option 1 | 2 | | Pin socket 1×5, 2.54 mm, 8.5 mm tall | [S6103-ND](https://www.digikey.com/en/products/filter?keywords=S6103-ND) | [200-SSW10501TS](https://www.mouser.com/ProductDetail/200-SSW10501TS) |  | |
| U4, option 1 | 1 | | Pins and socket for the Teensy 4.1's Ethernet, 2×3, 2 mm, sold as a pair |  |  | [PJRC](https://www.pjrc.com/store/header_socket_3x2.html) | |
| U4, optional | 1 | | AP Memory APS6404L-3SQR-SN, 8 MB PSRAM |  | [878-APS6404L-3SQR-SN](https://www.mouser.com/ProductDetail/878-APS6404L-3SQR-SN) | [PJRC](https://www.pjrc.com/store/psram.html) | |

Pin headers are cut from strips, and the cart files count whole strips.

The pin headers under the Teensy, two 1×24 and, for option 1, two 1×5, are cut from the strips. *Option 1* is the Teensy's USB host, Ethernet and clock battery joined to the board by pins and sockets under it. For option 2, jumper wires, take the option 1 rows out of your cart. The PSRAM chip is optional, and the Mouser cart includes it. See the build notes, *Fitting the Teensy 4.1*.

- **BT1:** Retainer for a CR2032 cell. BAT-HLD-001-THM, on the tested boards, is obsolete; this is its listed continuation. Digi-Key has none in stock today.
- **J5:** Male box header with a keying notch, for a 40-way ribbon cable.
- **J6:** What LCSC C2988369 is. The footprint is HRO TYPE-C-31-M-12, and JLCPCB placed this part on the made boards.
- **J8:** Replaces WIZnet J1B1211CCD, now discontinued, which older builds used. Its pinout, LEDs and pad positions match this footprint on the datasheet. No board has been built with it yet.
- **J9:** Mouser sells Samtec TMM-103-01-T-D, the same 2 mm 2×3; its Adam Tech listing has a minimum of 10,000.
- **U4:** The Teensy 4.1 with the Ethernet chip, not the `NE` version, which has none.


## DEV LCD Board

### DEV LCD Board Rev 1.1

Drawn, not made yet. **Proven design**: the DEV's name in the logo, JLCPCB's marker removed; silkscreen only.

Cart files: [digikey.csv](BOM/DEV%20LCD%20Board/Rev%201.1/digikey.csv), [mouser.csv](BOM/DEV%20LCD%20Board/Rev%201.1/mouser.csv)

| Reference | Qty | Value | Part | Digi-Key | Mouser | Other |
|---|---|---|---|---|---|---|
| C1–C4 | 4 | 100nF | KYOCERA AVX SR205C104KAR | [478-3187-ND](https://www.digikey.com/en/products/filter?keywords=478-3187-ND) | [581-SR205C104KAR](https://www.mouser.com/ProductDetail/581-SR205C104KAR) |  |
| D1, D2 | 2 | BAT85 | Vishay BAT85S-TR | [BAT85SCT-ND](https://www.digikey.com/en/products/filter?keywords=BAT85SCT-ND) | [78-BAT85S](https://www.mouser.com/ProductDetail/78-BAT85S) |  |
| J1 | 1 | 6502 Bus | Würth Elektronik 61204021621 | [732-5401-ND](https://www.digikey.com/en/products/filter?keywords=732-5401-ND) | [710-61204021621](https://www.mouser.com/ProductDetail/710-61204021621) |  |
| J2 | 1 | Conn_02x08_Odd_Even | Pin header 2×8, 2.54 mm, cut from a strip | [S2011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S2011EC-40-ND) | [649-67996-140HLF](https://www.mouser.com/ProductDetail/649-67996-140HLF) |  |
| J3 | 1 | HVSYNC | Pin header 1×1, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  |
| R1 | 1 | 10k | YAGEO MFR-12FTF52-10K | [13-MFR-12FTF52-10KCT-ND](https://www.digikey.com/en/products/filter?keywords=13-MFR-12FTF52-10KCT-ND) | [603-MFR-12FTF52-10K](https://www.mouser.com/ProductDetail/603-MFR-12FTF52-10K) |  |
| U1 | 1 | W65C22N | Western Design Center (WDC) W65C22N6TPG-14 |  | [955-W65C22N6TPG-14](https://www.mouser.com/ProductDetail/955-W65C22N6TPG-14) |  |
| U2 | 1 | Adafruit 2.8 TFT LCD | Adafruit 2.8 TFT LCD, Adafruit 2.8 TFT LCD |  |  | [Adafruit](https://www.adafruit.com/product/1770) |
| U3 | 1 | 74HC138 | Texas Instruments SN74HC138N | [296-1575-5-ND](https://www.digikey.com/en/products/filter?keywords=296-1575-5-ND) | [595-SN74HC138N](https://www.mouser.com/ProductDetail/595-SN74HC138N) |  |
| U3 | 1 | Socket | IC socket, 16-pin, 0.3 in | [3M5475-ND](https://www.digikey.com/en/products/filter?keywords=3M5475-ND) | [517-4816-3004-CP](https://www.mouser.com/ProductDetail/517-4816-3004-CP) | |
| U1 | 1 | Socket | IC socket, 40-pin, 0.6 in | [3M5471-ND](https://www.digikey.com/en/products/filter?keywords=3M5471-ND) | [517-4840-6000-CP](https://www.mouser.com/ProductDetail/517-4840-6000-CP) | |
| J2 | 1 | | Shunt, 2.54 mm, white: Amphenol 63429-202LF | [609-2997-ND](https://www.digikey.com/en/products/filter?keywords=609-2997-ND) | [649-63429-202LF](https://www.mouser.com/ProductDetail/649-63429-202LF) |  |

Pin headers are cut from strips, and the cart files count whole strips.

- **D1, D2:** A 1N914 also works.
- **J1:** Male box header with a keying notch, for a 40-way ribbon cable.

### DEV LCD Board Rev 1.0

Made, tested. **Tested**.

Cart files: [digikey.csv](BOM/DEV%20LCD%20Board/Rev%201.0/digikey.csv), [mouser.csv](BOM/DEV%20LCD%20Board/Rev%201.0/mouser.csv)

| Reference | Qty | Value | Part | Digi-Key | Mouser | Other |
|---|---|---|---|---|---|---|
| C1–C4 | 4 | 100nF | KYOCERA AVX SR205C104KAR | [478-3187-ND](https://www.digikey.com/en/products/filter?keywords=478-3187-ND) | [581-SR205C104KAR](https://www.mouser.com/ProductDetail/581-SR205C104KAR) |  |
| D1, D2 | 2 | BAT85 | Vishay BAT85S-TR | [BAT85SCT-ND](https://www.digikey.com/en/products/filter?keywords=BAT85SCT-ND) | [78-BAT85S](https://www.mouser.com/ProductDetail/78-BAT85S) |  |
| J1 | 1 | 6502 Bus | Würth Elektronik 61204021621 | [732-5401-ND](https://www.digikey.com/en/products/filter?keywords=732-5401-ND) | [710-61204021621](https://www.mouser.com/ProductDetail/710-61204021621) |  |
| J2 | 1 | Conn_02x08_Odd_Even | Pin header 2×8, 2.54 mm, cut from a strip | [S2011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S2011EC-40-ND) | [649-67996-140HLF](https://www.mouser.com/ProductDetail/649-67996-140HLF) |  |
| J3 | 1 | HVSYNC | Pin header 1×1, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  |
| R1 | 1 | 10k | YAGEO MFR-12FTF52-10K | [13-MFR-12FTF52-10KCT-ND](https://www.digikey.com/en/products/filter?keywords=13-MFR-12FTF52-10KCT-ND) | [603-MFR-12FTF52-10K](https://www.mouser.com/ProductDetail/603-MFR-12FTF52-10K) |  |
| U1 | 1 | 65C22 | Western Design Center (WDC) W65C22N6TPG-14 |  | [955-W65C22N6TPG-14](https://www.mouser.com/ProductDetail/955-W65C22N6TPG-14) |  |
| U2 | 1 | Adafruit 2.8 TFT LCD | Adafruit 2.8 TFT LCD, Adafruit 2.8 TFT LCD |  |  | [Adafruit](https://www.adafruit.com/product/1770) |
| U3 | 1 | 74HC138 | Texas Instruments SN74HC138N | [296-1575-5-ND](https://www.digikey.com/en/products/filter?keywords=296-1575-5-ND) | [595-SN74HC138N](https://www.mouser.com/ProductDetail/595-SN74HC138N) |  |
| U3 | 1 | Socket | IC socket, 16-pin, 0.3 in | [3M5475-ND](https://www.digikey.com/en/products/filter?keywords=3M5475-ND) | [517-4816-3004-CP](https://www.mouser.com/ProductDetail/517-4816-3004-CP) | |
| U1 | 1 | Socket | IC socket, 40-pin, 0.6 in | [3M5471-ND](https://www.digikey.com/en/products/filter?keywords=3M5471-ND) | [517-4840-6000-CP](https://www.mouser.com/ProductDetail/517-4840-6000-CP) | |
| J2 | 1 | | Shunt, 2.54 mm, white: Amphenol 63429-202LF | [609-2997-ND](https://www.digikey.com/en/products/filter?keywords=609-2997-ND) | [649-63429-202LF](https://www.mouser.com/ProductDetail/649-63429-202LF) |  |

Pin headers are cut from strips, and the cart files count whole strips.

- **D1, D2:** A 1N914 also works.
- **J1:** Male box header with a keying notch, for a 40-way ribbon cable.


## DEV Output Board

### DEV Output Board Rev 1.1

Drawn, not made yet. **Proven design**: silkscreen text only.

Cart files: [digikey.csv](BOM/DEV%20Output%20Board/Rev%201.1/digikey.csv), [mouser.csv](BOM/DEV%20Output%20Board/Rev%201.1/mouser.csv)

| Reference | Qty | Value | Part | Digi-Key | Mouser | Other |
|---|---|---|---|---|---|---|
| C1 | 1 | 3.3nF | KYOCERA AVX SR151C332KAR | [478-3175-ND](https://www.digikey.com/en/products/filter?keywords=478-3175-ND) | [581-SR151C332KAR](https://www.mouser.com/ProductDetail/581-SR151C332KAR) |  |
| J1 | 1 | AUDIO | JST Sales America Inc. B2B-XH-A | [455-B2B-XH-A-ND](https://www.digikey.com/en/products/filter?keywords=455-B2B-XH-A-ND) |  |  |
| J2 | 1 | SERIAL | Pin header 1×4, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  |
| R6 | 1 | 1K | YAGEO MFR-12FTF52-1K | [13-MFR-12FTF52-1KCT-ND](https://www.digikey.com/en/products/filter?keywords=13-MFR-12FTF52-1KCT-ND) | [603-MFR-12FTF52-1K](https://www.mouser.com/ProductDetail/603-MFR-12FTF52-1K) |  |
| U1 | 1 | Waveshare 2.4in LCD Header | Pin header 1×8, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  |
| U2 | 1 | Teensy4.0 | Teensy4.0, Teensy40 |  |  | [PJRC](https://www.pjrc.com/store/teensy40.html) |
| U3 | 1 | Waveshare 2.4in LCD | Waveshare 2.4in LCD, Waveshare 2.4in LCD |  |  | [Amazon](https://www.amazon.com/dp/B08H24H7KX) |

Pin headers are cut from strips, and the cart files count whole strips.

### DEV Output Board Rev 1.0

Made, tested. **Tested**.

Cart files: [digikey.csv](BOM/DEV%20Output%20Board/Rev%201.0/digikey.csv), [mouser.csv](BOM/DEV%20Output%20Board/Rev%201.0/mouser.csv)

| Reference | Qty | Value | Part | Digi-Key | Mouser | Other |
|---|---|---|---|---|---|---|
| C1 | 1 | 3.3nF | KYOCERA AVX SR151C332KAR | [478-3175-ND](https://www.digikey.com/en/products/filter?keywords=478-3175-ND) | [581-SR151C332KAR](https://www.mouser.com/ProductDetail/581-SR151C332KAR) |  |
| J1 | 1 | SPEAKER | JST Sales America Inc. B2B-XH-A | [455-B2B-XH-A-ND](https://www.digikey.com/en/products/filter?keywords=455-B2B-XH-A-ND) |  |  |
| J2 | 1 | SERIAL | Pin header 1×4, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  |
| R6 | 1 | 1K | YAGEO MFR-12FTF52-1K | [13-MFR-12FTF52-1KCT-ND](https://www.digikey.com/en/products/filter?keywords=13-MFR-12FTF52-1KCT-ND) | [603-MFR-12FTF52-1K](https://www.mouser.com/ProductDetail/603-MFR-12FTF52-1K) |  |
| U1 | 1 | Waveshare 2.4in LCD Header | Pin header 1×8, 2.54 mm, cut from a strip | [S1011EC-40-ND](https://www.digikey.com/en/products/filter?keywords=S1011EC-40-ND) | [200-TSW14007TS](https://www.mouser.com/ProductDetail/200-TSW14007TS) |  |
| U2 | 1 | Teensy4.0 | Teensy4.0, Teensy40 |  |  | [PJRC](https://www.pjrc.com/store/teensy40.html) |
| U3 | 1 | Waveshare 2.4in LCD | Waveshare 2.4in LCD, Waveshare 2.4in LCD |  |  | [Amazon](https://www.amazon.com/dp/B08H24H7KX) |

Pin headers are cut from strips, and the cart files count whole strips.
