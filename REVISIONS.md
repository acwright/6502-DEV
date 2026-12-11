# Revisions

Every revision of every board in this repository, and what is known about each. The dates of the checks are at the end.

**Status** says what has happened to a revision:

- **Made, matches order:** JLCPCB's own copy of the order is byte-identical to the production zip here, and the PCB file regenerates the same copper, mask, outline and holes. This compares files with the order. It says nothing about whether the board works: that's the **Label**.
- **Made, not compared:** the board exists, but its files haven't been compared with an order.
- **Ordered:** placed, and not yet arrived.
- **Drawn:** the files are complete, and the board hasn't been ordered.
- **Never made**, or **To confirm** where nothing on record says either way.

**Label** says whether a builder can rely on a revision. Make the newest revision of a board, and check its label first:

- **Tested:** This revision was built and tested.
- **Proven design:** Not built at this revision, but its circuit is proven. Either it is a tested revision's circuit, or each change copies a circuit built and tested on another board or on the bench, or is a textbook circuit that leaves everything the tested revision does as it was. Any other change is silkscreen text, part values, mounting holes, outline clean-up, parts moved a fraction of a millimeter onto their grid, capacitor pitch, socket outlines, a footprint swap with the same holes, a solder jumper's default, the solder mask or paste at a card edge, or tracks rerouted or pours refilled with DRC and the netlist check passing. A builder can treat it as tested.
- **Untested:** The circuit, the power path or the layout changed in a way that only a built board proves, or the board has never been built at all.

**Holes** is how far the corner mounting holes sit from the board's edges. The standard is 6 mm, and 5 mm on the ACE Board, the ACE CF Adapter, the ACE SD Adapter and the Keyboard Helper. A dash means a card or cart, which has no corner holes.

| Board | Rev | Status | Label | Order | Ordered | Made from | Tindie stock | Size (mm) | Holes | Top panel | Enclosure | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| DEV Board | 1.0 | Made, matches order | **Tested** | Y68 | 2025-10-28 | `AC6502-COB 9b9e95d` | — | 100×100 | 6 mm | yes | — | symbol has pins the footprint lacks: J6 shield pads |
| DEV Board | 1.1 | Drawn | **Proven design**: rev 1.0's circuit, except that J6's CC resistors pull up to `5V_HOST` (56 kΩ), as a USB-C host's should, where Rev 1.0 pulls them down. Nothing Rev 1.0 was tested with changes. Two designators moved |  |  |  | — | 100×100 | 6 mm | yes | — | symbol has pins the footprint lacks: J6 shield pads |

JLCPCB's orders were checked on 2026-11-04: each production zip marked *Made, matches order* was compared byte for byte with JLCPCB's copy, and its PCB regenerated to the same copper, mask, outline and holes. Each time this table is written, every PCB is checked again against its production zip, for copper and drill holes. Tindie stock is from the listings as saved on 2026-10-23.

<!-- History: hand-written. Tools/revision-audit/register.py keeps everything from here to the end. -->

## History

What changed in each revision of each board, newest first. The table above has the facts about each one.

**The DEV Output Board and the DEV LCD Board retired, 2026-12-08.** Both are gone from this repository (owner, 2026-12-01), with the firmware that went with them, the DB Emulator and the DOB Display. A DEV is now the DEV Board with a COB Backplane and cards, and its firmware, the DB Controller, drives the bus itself: see the README. The DEV Output Board was the DEV's picture and sound, a Teensy 4.0 and a 2.4" ILI9341 TFT that drew the DB Emulator's emulated TMS9918A video and played its emulated SID, sent to it over serial. Its Rev 1.0 was made (order Y88, 2026-03-26), tested and sold; its Rev 1.1, drawn and never made, changed only its silkscreen. The DEV LCD Board was a 320×240 TFT, an Adafruit 2.8" ILI9341 breakout, behind a 65C22, a card for any machine's bus. Its Rev 1.0 was made as the COB LCD Board (order Y80, 2026-01-13) and tested, and moved here on 2026-11-14; its Rev 1.1 changed only its silkscreen. A DEV needs neither: a VGA Card and a Sound Card on the Backplane, or the VCS Output Board on the bus connector, give the picture and the sound. Their last files, both boards' revisions complete, the DB Emulator and the DOB Display, are in git at commit `4e9a78b`.

**The DEV LCD Board, 2026-11-14.** The LCD Board, a 320×240 TFT behind a 65C22, is a DEV board and moved here from AC6502-COB. Rev 1.0 moved as made; Rev 1.1 carries the new name in its logo. It was retired on 2026-12-08, as the note above says.

**The generated logos on the boards, 2026-11-14.** Every revision not yet made now prints its logo exactly as `Tools/logos/generate.py` draws it. KiCad keeps a copy of each footprint in the PCB, so when the library's logos were redrawn from Bebas Neue the boards still carried the older traced copies. `Tools/logos/embed.py` put the library's logo into each of the 2 revisions here (DEV Board 1.1, DEV Output Board 1.1), keeping the center of the print where it was, and its check in `derived-check.py` keeps them in step. The DEV Board 1.1's logo, which the owner ruled onto the design, changes visibly: its name is 3% narrower (0.34 mm), so the logo moved 0.17 mm to keep its end 11.5 mm from the corner. On the DEV Output Board 1.1 the difference is under 0.02 mm. `Tools/revision-audit/gproof.py` shows only the front silkscreen changed on each. Made revisions keep the logo they were made with.

**Title blocks, 2026-11-14.** Every schematic's and PCB's title block names the family as it is: `AC6502 <Board>`, not `6502 <Board>`, on all 4 revisions, the made ones included. The title block is drawing-sheet text, which no Gerber layer carries: every PCB plots exactly as before (`Tools/revision-audit/gproof.py`), so no board and no label changed, and the made revisions' production zips are as JLCPCB received them. The schematic PDFs are regenerated. The production zip of each revision not yet made (2) is named from the title, so it is now `AC6502_<Board>_<Rev>.zip`, its contents unchanged. The board logos still read "6502". `Tools/revision-audit/audit.py` checks the titles.

**Reference text size, 2026-11-14.** Every reference printed on the silkscreen of a revision not yet made is 1.0 mm high and wide, with a 0.15 mm stroke, as 970 of the family's 991 already were. `Tools/revision-audit/audit.py` checks it. Resized: the DEV Board 1.1's BT1 (from 1.4 mm) and SW1–SW4 (from 0.8 mm), and the DEV Output Board 1.1's U3 (from a 0.1 mm stroke). Each grew or shrank about its own center, clear of pads and other silk. Silk only: no copper moved, and no label changed. The made revisions keep their silk as made.

**IC designators and values, 2026-11-13.** On every revision not yet made, each IC's designator sits centered at one short end of its footprint, the text running along that end, and a through-hole IC's value sits at the other end. Where the center is taken, the text is aligned to the end's left or right edge. A surface-mount IC's value is hidden, because a small package leaves no room for it, and a module whose outline names it keeps its silk as it is. A ZIF socket's texts sit on its silk outline, not its lever. `Tools/revision-audit/audit.py` checks the values. The DEV Board 1.1 is drawn with it (see its History); the DEV Output Board 1.1 has modules only. Silk only: no copper moved, and no label changed. The made revisions keep their silk as made.

**The board logo's place, 2026-11-13.** Every board logo on a revision not yet made sits in one place for its kind of board. A card's or cart's logo reads bottom to top on the left, 2.5 mm from the edge and centered on the body; any other board's runs along its edge on the line of that edge's corner holes, centered or with its end 11.5 mm from the corner (`Tools/logos/standard.json`, checked by `Tools/logos/placement.py`). Moved: DEV Output Board 1.1. Silk only: no copper moved, DRC is unchanged, and no label changed. The made revisions keep their logos where they are.

**JLCPCB's order-number marker, 2026-11-13.** The `JLCJLCJLCJLC` text is gone from the silkscreen of every revision not yet made: DEV Output Board 1.1. It told JLCPCB where to print its order number. JLCPCB stopped printing order numbers in May 2026, and its help page now asks for the text not to be there. Only the front silkscreen changed, so no label did. The made revisions keep the text, which JLCPCB ignores.

**Schematic drawing, 2026-11-06.** Every schematic's 6502 bus, cart and card connectors are drawn one way, made revisions included: a short wire and a global label on each used pin, a no-connect flag on each unused one, and GND and VCC as global labels. Bus lines, bus entries and local labels for the bus are gone. Each label's name matches the board's silk. Where pins 4 and 6 carry `EXP1` and `EXP0`, or a cartridge grounds them, a note on the schematic says what `HRDB` does with them (see the hardware README's [Extra pins](Hardware/README.md#extra-pins-exp0exp3-and-hrdb)). No netlist changed, so no board did: the schematic PDFs are regenerated, and a few PCB files carry the new net names, as text only.

### DEV Board

**Rev 1.1** (drawn, not yet made; Rev 1.0 is sold first)

- Drawn so the family's boards end as one set of Rev 1.1s under one set of rules (owner, 2026-11-13). The circuit, parts, copper, holes and outline are Rev 1.0's.
- R9 and R10, J6's CC resistors, pull CC1 and CC2 up to `5V_HOST`, the port's VBUS, where Rev 1.0 pulls them down to GND (owner, 2026-11-15). J6 is a USB host port, and a USB-C host signals that it supplies power with a 56 kΩ pull-up on each CC pin (USB Type-C's Rp for default USB power); a pull-down is what a device presents. On Rev 1.0 a device on a USB-C to USB-C cable that waits for the host's pull-up before it starts may stay off; one plugged in through a USB-A adapter, or that simply runs from VBUS, works, as the tested Rev 1.0 does. The values stay 56 kΩ. Routed by the owner (2026-11-15).
- J6 is updated to KiCad's current `USB_C_Receptacle_HRO_TYPE-C-31-M-12` footprint (owner, 2026-11-15): rounded-rectangle pads, and shield pads named `SH`, as the schematic's symbol names them, so the shield's parity mismatch is gone. The shield pads stay on GND, and the 3D model is the repository's own, as on every other board's USB-C connector.
- SW1–SW4 are marked surface-mount, as their pads are: the `Tact Switch SMD 5.1mm` footprint was marked through-hole, which DRC reported as a footprint-type mismatch. The parts list now shows them pre-soldered, as JLCPCB placed them on Rev 1.0.
- U3's and U6's designators move to the ends of their chips, as every IC's on a revision not yet made does. The IC values stay hidden: all five are surface mount.
- The silkscreen's revision reads Rev 1.1.

**Rev 1.0**

- Initial release. Built and tested. `Hardware/DEV Board/Rev 1.0/` and `Production/DEV Board/Rev 1.0/` match the boards JLCPCB made (order Y68). The Gerbers and drill files in the production zip are byte-for-byte what JLCPCB received.
- The PCB file was restored to that layout on 2026-11-04. Later edits only changed pad shapes, when footprints were refreshed, so they don't make a Rev 1.1. The schematic and BOM are today's, and they match this copper.
