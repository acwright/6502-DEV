# Bench log

Every bench session on the DEV, newest first, one entry per session. Each entry gives the machine and its boards,
the parts that matter, the jumpers and switches, the clock, the ROM, the program, the result, the session's log
folder, and a one-line conclusion. A session on another machine that used a board from this repository has a
one-line pointer under *Sessions on other machines*. How the folders are laid out is in [README.md](README.md).

---

## 2026-12-08 · DB Controller sitting 3, cut down: the bench test on the release build
<!-- bench session: logs/2026-12-08-dbc-sitting3/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, one 8 MB PSRAM chip on the larger (second) footprint; the release build (devboard, 1.0.0), flashed three times as the fixes went in; the SD card DBCONTROL; a new coin cell in BT1 (the old one measured flat; the new one measured good, the owner); Ethernet to the router at 192.168.0.125; USB host: one of three keyboards (two wired, one wireless) or an official Xbox controller, one at a time (no hub); the Output Board Rev 1.0 (6502-VCS), pico9918 at IO 8, ARMSID at IO 7, on the DEV Board's J5 ribbon, no Backplane (the owner has no VGA Card or Sound Card); a VGA monitor and a speaker
- **Parts:** Three USB keyboards and an official Xbox controller; a VGA monitor (it sleeps, and once needed a reset to wake)
- **Supply:** the Teensy's USB from the Mac
- **Jumpers and switches:** none changed; every stand-in inside the DEV
- **Clock:** 1 MHz
- **ROM:** BIOS 1.8 (6502-BIOS v1.x) from the SD card's ROMs/BIOS.bin
- **Program:** by hand: `con.mjs`, `joy.mjs`, `cart.mjs`, `power.mjs`, `uploads.mjs` (in the folder)
- **Result**, in order:
  - the keyboard: none of three read, then (HID parsers back) `PRINT 6*7` gives 42
  - the Xbox controller: directions only and stray readings, then (its layout fixed) every direction and button right
  - WizardsLab: looks and sounds right; 84.7% of 1 MHz, about 760,000 periods moved in 5 s, nothing late
  - BankedDemo-512K: the picture right, the stick changes banks; 100% of 1 MHz
  - one power-off: the clock moved 43 s with the Mac's 44, the switch kept, the file loads and runs
  - the owner away: the clock set back at each BIOS start (-44 s, then the same moment), then 10, 10, 10 s on the fix
  - 512 KB uploads: 0 of 7 whole, then on the fix 4 of 4, without it 0 of 2, with it 2 of 2
- **Log:** [`logs/2026-12-08-dbc-sitting3/`](logs/2026-12-08-dbc-sitting3/)
- **Conclusion:** Every check of the cut-down phase 10 passed on the release build: the USB keyboard and the Xbox controller (after two fixes found here), WizardsLab right by eye and ear at 84.7% of 1 MHz, BankedDemo-512K right with the stick changing banks, and one power-off keeping the clock (on a new cell; the old one was flat), a file and a switch. Found and fixed besides, the owner away: each BIOS start set the clock back (the RTC stand-in read EOSC upside down; the board 10/10/10 s across resets after), and every long upload failed part way (SD.mediaPresent's CMD13 between an open file's writes; A/B/A/B 4/4, 0/2, 2/2 whole). The clock now holds local time from one Teensy Loader app upload.

## 2026-12-08 · DB Controller sitting 2: Ethernet, and the page
<!-- bench session: logs/2026-12-08-dbc-sitting2/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, one 8 MB PSRAM chip on the larger (second) footprint; the guarded release (devboard_guard, build 46bb9763, 6502-DEV a012401's firmware); the SD card DBCONTROL; coin cell BT1 out; Ethernet to the router, DHCP address 192.168.0.125; the Backplane Rev 1.0 (6502-COB), on its ribbon from the DEV Board's J5, no cards on it (the owner, 2026-12-08); dev-scope's reads of IO 7 and IO 8 go out to it with nothing there
- **Parts:** The Ethernet cable from the DEV Board to the router, pulled and put back by the owner when the script asks. Two headless Chrome browsers on the Mac for the page
- **Supply:** the Teensy's USB from the Mac
- **Jumpers and switches:** none changed; every stand-in inside the DEV
- **Clock:** 1 MHz, and every speed down to 1 Hz in 2.1 and 2.5
- **ROM:** BIOS 1.8 (6502-BIOS v1.x) from the SD card's ROMs/BIOS.bin
- **Program:** `sitting2`
- **Result**, run by run in order:
  - `sitting2` ×2: clean (2.6), clean (2.3-2.7)
  - two runs stopped before their records were written, kept as text: the whole sitting at full length (2.2: 171,974 commands right, heap +56; 2.1 failed only for a pull nobody was there to make), and 2.1 with the cable (pass); see NOTES.md
  - `relisten.mjs`: `network on` after `network off`, 121.7 s on build 46bb9763, 0.0 s on the fix (f4a19c8c)
- **Log:** [`logs/2026-12-08-dbc-sitting2/`](logs/2026-12-08-dbc-sitting2/)
- **Conclusion:** Every check of phase 9 passed on the board. 2.1 with the cable: 19 speeds on time out, in and flooded (CPU 93.8/93.7/93.8% at 1 MHz). 171,974 and 100,000 commands right, none lost, the heap +0 to +56 bytes; one real pull (14 s) with the page open: all answered. The DHCP renewal answered with the address kept, twice; 6502.local with _http._tcp on 80; the page in two browsers fine throughout and costing the bus nothing. Found and fixed: network on after network off took 121 s (lwIP TIME_WAIT on port 80); beginWithReuse, 0.0 s after (relisten.mjs). The owner ruled one pull, not five. Not chased: ~144,100 moved cycles and 6 late batches up to 1.7 ms with each load and reset of the timed program, outside the measured seconds. NOTES.md has the runs.

## 2026-12-08 · DB Controller sitting 1, taken up again: the Teensy, then the bus with real cards
<!-- bench session: logs/2026-12-08-dbc-sitting1/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, one 8 MB PSRAM chip on the larger (second) footprint; the guarded release (devboard_guard, build d36844df, 6502-DEV 710d6e2's firmware); the SD card DBCONTROL; coin cell BT1 out; the Backplane Rev 1.0 (6502-COB), on its ribbon from the DEV Board's J5; the scope's four probes on its J7. Only the GPIO Card on it: the Output Board and the Memory Card were never fitted after sitting 1 stopped at 1.5 on 2026-12-07 (the owner, 2026-12-08); the GPIO Card Rev 1.0 (6502-COB), W65C22N, JP1 bridged as shipped; at IO 6 ($9400); the Memory Card Rev 1.0 (6502-COB), BIOS 1.8 on its EEPROM; in the DEV Board's J4 for 1.8, and on the Backplane for the owner's test 1; the Output Board Rev 1.0 (6502-VCS), pico9918 at IO 8, ARMSID at IO 7, on J5's ribbon without the Backplane, for 1.6, 1.7 and 1.11
- **Parts:** GPIO Card W65C22N. The scope (DS1054Z) on Ethernet at 192.168.0.124, four 10x probes with their 15 cm ground clips on the Backplane's J7: CH1 PHI2 (pin 17), CH2 A14 (pin 10), CH3 RWB (pin 13), CH4 D0 (pin 37), grounds on pins 1 and 40
- **Supply:** the Teensy's USB from the Mac
- **Jumpers and switches:** GPIO Card JP1 bridged as shipped, its J2 at IO 6. Cards are fitted as the steps ask, one at a time, with the power off
- **Clock:** 1 MHz, then 500 kHz to 1 Hz
- **ROM:** BIOS 1.8 (6502-BIOS v1.x) from the SD card's ROMs/BIOS.bin
- **Program:** `sitting1`, `phi2phase`, `heldread`, `viacatch`, `hwcheck`, `viapresent`, `timerpair`, `t1count`, `viamove`
- **Result**, run by run in order:
  - `sitting1` ×71: fail (1.1), fail (1.1), fail (1.2-1.3), fail (1.2-1.3), fail (1.5), fail (1.5), clean (1.2), fail (1.10), fail (1.10), clean (1.4), fail (1.9), clean (1.9), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.1), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), fail (1.5), fail (1.5), clean (1.5), fail (1.5), clean (1.8), fail (1.6-1.7), fail (1.6-1.7), clean (1.7), clean (1.11), clean (1.8), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), fail (1.5), clean (1.5), clean (1.5), fail (1.5), fail (1.5), fail (1.1), fail (1.5), fail (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5), clean (1.5)
  - `phi2phase` ×1: clean
  - `heldread` ×1: fail (neither chip answers; the run's own verdict was wrong, see its txt)
  - `viacatch` ×9: fail (guard), fail (guard), fail (guard), fail (guard), fail (guard), fail (guard), fail (guard), fail (guard), fail (guard)
  - `hwcheck` ×1: clean
  - `viapresent` ×1: clean
  - `timerpair` ×6: fail (buslog), clean (j4), clean (j4-1), clean (j4-2), clean (j4-3), fail (backplane-fixed)
  - `t1count` ×2: fail, clean
  - `viamove` ×5: clean (j4), clean (j4-fixed-1), clean (j4-fixed-2), fail (backplane-fixed-1), fail (backplane-fixed-2)
- **Log:** [`logs/2026-12-08-dbc-sitting1/`](logs/2026-12-08-dbc-sitting1/)
- **Conclusion:** Sitting 1 run to its end; phase 8 closed by the owner with one item carried. Passed: 1.2, 1.4, 1.6 and 1.7 on the VCS Output Board on J5, 1.8 with the Memory Card in the DEV Board's J4, 1.9, 1.11 (5 minutes, the owner's change); 1.3 and 1.10 done, their records failing only on what wasn't there to measure. 1.5 passes with the GPIO Card in the DEV Board's J4 after the wake fix (6502-DEV a5ed8fe: every batch vector counted its wait before reprogramming the PIT, so every batch woke ~490 clocks late and accesses moved; found with the move record, devboard_guard_moves): twelve runs of twelve, the unfixed build 5-17 pairs of 256 off a run. 1.1 over selftest's 75% CPU line alone. Carried to phase 9: on the Backplane the card's timer counts one period more per bus access (256 of 256), the DEV's records showing its timing right; no cause named. Tooling faults found and fixed are in NOTES.md. Left: the GPIO Card in the DEV Board's J4, no ribbon, the fixed guarded release (71f4d567).

## 2026-12-08 · DB Controller and DB Emulator: PSRAM found however a Teensy 4.1 is sold with it
<!-- bench session: logs/2026-12-08-dbc-psram-configs/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, one 8 MB PSRAM chip on the larger (second) footprint, the smaller pads empty; the SD card DBCONTROL; coin cell BT1 out; the Backplane Rev 1.0 (6502-COB), with the GPIO Card alone, as sitting 1 left it (corrected 2026-12-08: the Output Board and the Memory Card, named here before, were never fitted)
- **Supply:** USB from the Mac
- **Clock:** 1 MHz
- **ROM:** BIOS 1.8 from the SD card
- **Program:** `psramab`, `dbeprobe`, `infocheck`, `ramcard`
- **Result**, run by run in order:
  - `psramab` ×3: clean (1-sealed), fail (2-unsealed), clean (3-sealed)
  - `dbeprobe` ×1: clean
  - `infocheck` ×1: clean
  - `ramcard` ×1: clean
- **Log:** [`logs/2026-12-08-dbc-psram-configs/`](logs/2026-12-08-dbc-psram-configs/)
- **Conclusion:** psram.cpp (6502-DEV 710d6e2), shared by the DB Controller and the DB Emulator, finds every way the Teensy 4.1 is sold with memory: one or two PSRAM chips, 8 or 16 MB, AP Memory's or ISSI's, on either footprint, with flash on the larger one left alone; its decisions are tested on the Mac for 64 ways to fill the two footprints (test/psram). Only the configuration on hand ran here, one 8 MB chip on the larger pads. On it the new code sets exactly the layout the 30-minute soak of dbc-psram-fix passed (A1 0, A2 8 MB, port B 0, the MPU region 8 MB, RASR 130B002D): sealed 0 of 30 slow selftests, the unsealed control 8 of 30, sealed 0 of 30 again. The DB Emulator reads "PSRAM: 8 MB, on the larger pads" and answered 582 menu requests in 60 s, none over 1 s. The guarded release reads the same on its Info screen, info's psramPads is [0,8], and RAMCARD OK in 25.1 s. Left on the board: the guarded release.

## 2026-12-08 · DB Controller: the PSRAM fix on the DEV's own Teensy, the guarded release (Q12)
<!-- bench session: logs/2026-12-08-dbc-psram-fix/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, PSRAM on the larger (second) footprint; the SD card DBCONTROL; coin cell BT1 out; the Backplane Rev 1.0 (6502-COB), with the GPIO Card alone, as sitting 1 left it (corrected 2026-12-08: the Output Board and the Memory Card, named here before, were never fitted)
- **Supply:** USB from the Mac
- **Clock:** 1 MHz
- **ROM:** BIOS 1.8 from the SD card
- **Program:** `prove-release`, `ramcard`, `soak-release-storage`
- **Result**, run by run in order:
  - `prove-release` ×2: fail, clean
  - `ramcard` ×1: clean
  - `soak-release-storage` ×1: clean
- **Log:** [`logs/2026-12-08-dbc-psram-fix/`](logs/2026-12-08-dbc-psram-fix/)
- **Conclusion:** The fix (bcb096c) on the Teensy that stalled: the guarded release, which died within seconds of each start here before, passed its recovery proof (both hangs back in about 3 s, an upload onto a hung board in 12.4 s), read back all 512 KB of the RAM Card in PSRAM (RAMCARD OK), and soaked clean for 30 minutes with the GPIO Card on the Backplane (1,798 s at 999,799 cycles or more, 19,050 BASIC rounds, no reset, warning or late batch). The first prove-release ran against the DB Emulator left on the board by mistake (prove doesn't upload); it is not a result.

## 2026-12-07 · DB Controller: the stall is the PSRAM remap's gap, not the chip (Q12)
<!-- bench session: logs/2026-12-07-dbc-psram-code/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, PSRAM on the larger (second) footprint, left in place; the SD card DBCONTROL; coin cell BT1 out; the Backplane Rev 1.0 (6502-COB), with the GPIO Card alone, as sitting 1 left it (corrected 2026-12-08: the Output Board and the Memory Card, named here before, were never fitted)
- **Supply:** USB from the Mac
- **Clock:** 1 MHz
- **ROM:** BIOS 1.8 from the SD card
- **Program:** `psramab`, `dbeprobe`
- **Result**, run by run in order:
  - `psramab` ×11: fail (control), fail (unused), clean (noremap), clean (sealed), fail (control), clean (sealmpu), clean (sealspi), fail (control), fail (unsealed), clean (sealed), fail (unsealed)
  - `dbeprobe` ×3: clean (db-emulator-unsealed), clean (db-emulator-sealed), clean (db-emulator-unsealed)
- **Log:** [`logs/2026-12-07-dbc-psram-code/`](logs/2026-12-07-dbc-psram-code/)
- **Conclusion:** Code, not the chip: the remap to 0x70000000 left FlexSPI2's port B chip selects at their reset 64 MB, so the 8 MB above the chip (still in the MPU's 16 MB region) decoded to a chip select with no pins or read sequence. The chip set up but never used stalls (8 of 30); the chip used without the remap, or with the gap closed on either side (port B sized 0, or the MPU region cut to 8 MB, which never faulted), never does (0 of 30 each, 0 of 120 with both). Fixed in the release; no chip swap needed. The DB Emulator has the same remap and gets the same fix; it never stalled either way (dbeprobe: 0 replies over 1 s in 60 s, three runs), so what reaches the gap is the DB Controller's.

## 2026-12-07 · DB Controller: the loose Teensy in the DEV Board (Q12)
<!-- bench session: logs/2026-12-07-dbc-teensy-swap/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy replaced by the loose Teensy 4.1 (no PSRAM, no Ethernet, USB host or battery headers: only its edge pins); the SD card DBCONTROL; the Backplane Rev 1.0 (6502-COB), with the GPIO Card alone, as sitting 1 left it (corrected 2026-12-08: the Output Board and the Memory Card, named here before, were never fitted)
- **Supply:** USB from the Mac
- **Clock:** 1 MHz
- **ROM:** BIOS 1.8 from the SD card
- **Program:** `prove-release`, `soak-release-storage`, `stallcount`
- **Result**, run by run in order:
  - `prove-release` ×1: clean
  - `soak-release-storage` ×1: clean
  - `stallcount` ×2: clean (guarded-release), clean (plain-release)
- **Log:** [`logs/2026-12-07-dbc-teensy-swap/`](logs/2026-12-07-dbc-teensy-swap/)
- **Conclusion:** The stall and the guarded release’s death stay with the DEV’s own Teensy: the loose Teensy (no PSRAM) in the same DEV Board, with the same cards, SD card and firmware, never stalled (0 of 120 selftests), passed the guarded release’s recovery proof, and soaked clean for 10 minutes with the GPIO Card on the Backplane.

## 2026-12-07 · DB Controller: the hang fixed, and the stall traced to the PSRAM chip (Q12)
<!-- bench session: logs/2026-12-07-dbc-stall-psram/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, PSRAM on the larger (second) footprint; the SD card DBCONTROL; coin cell BT1 out for these runs; the Backplane Rev 1.0 (6502-COB), with the GPIO Card alone, as sitting 1 left it (corrected 2026-12-08: the Output Board and the Memory Card, named here before, were never fitted)
- **Supply:** USB from the Mac
- **Clock:** 1 MHz
- **ROM:** BIOS 1.8 from the SD card
- **Program:** `stallcount`
- **Result**, run by run in order:
  - `stallcount` ×4: fail (old-release), fail (fixed-release), clean (no-psram), fail (fixed-release-again)
- **Log:** [`logs/2026-12-07-dbc-stall-psram/`](logs/2026-12-07-dbc-stall-psram/)
- **Conclusion:** The 1.78 s stall comes with the PSRAM chip: present, 7-9 stalls in 30 selftests; left alone (devboard_nopsram), none in 120. The hang (a long batch left the PIT pending) is a different bug, fixed in ee081fb.

## 2026-12-07 · DB Controller core build, the ladder's rung 1, on the loose Teensy
<!-- bench session: logs/2026-12-07-dbc-core/ -->

- **Machine:** DEV
- **Parts:** the loose Teensy 4.1 from phase 1b (no PSRAM), nothing on its pins, no SD card; the DEV Board's own Teensy unplugged
- **Supply:** USB from the Mac, alone
- **Clock:** 1 MHz
- **ROM:** the core build's own images in flash: Klaus Dormann's functional and 65C02 extended-opcode tests, looping; BIOS 1.8
- **Program:** `prove`, `soak-klaus`, `soak-bios`, `soak-storage`, `prove-release`, `soak-release-storage`
- **Result**, run by run in order:
  - `prove` ×1: clean
  - `soak-klaus` ×2: clean, clean
  - `soak-bios` ×3: clean, clean, clean
  - `soak-storage` ×5: fail, fail, clean, clean, clean
  - `prove-release` ×3: fail, fail, clean
  - `soak-release-storage` ×1: clean
- **Log:** [`logs/2026-12-07-dbc-core/`](logs/2026-12-07-dbc-core/)
- **Conclusion:** (to be written)

## 2026-12-07 · DB Controller sitting 1: the Teensy, then the bus with real cards
<!-- bench session: logs/2026-12-07-dbc-sitting1/ -->

- **Machine:** DEV: the DEV Board Rev 1.0, its own Teensy 4.1, PSRAM on the larger footprint; DB Controller 1.0.0; SD card DBCONTROL; the Backplane Rev 1.0 (6502-COB), on its ribbon from the DEV Board's J5, in the DEV Output Board's place; the PHI2 probe on its J7; the GPIO Card Rev 1.0 (6502-COB), W65C22N, JP1 bridged as shipped; at IO 6 ($9400), the DEV's stand-in switched off for it; the Output Board Rev 1.0 (6502-VCS), in place of the VGA Card and the Sound Card: pico9918 at IO 8 ($9C00), ARMSID at IO 7 ($9800), both socketed (planned for 1.6; never fitted: the sitting stopped before 1.6. Corrected 2026-12-08); the Memory Card Rev 1.0 (6502-COB), BIOS 1.8 on its EEPROM (planned for 1.8; never fitted: the sitting stopped before 1.6. Corrected 2026-12-08)
- **Parts:** VCS Output Board U1 pico9918, U2 ARMSID; GPIO Card W65C22N. The scope (DS1054Z) on Ethernet, a 10x probe with its 15 cm ground clip
- **Supply:** the Teensy's USB from the Mac
- **Jumpers and switches:** VCS Output Board: J7 shunts at $9800 and $9C00, J6 on IRQB, JP1 cut (to confirm at the bench)
- **Clock:** 1 MHz, then 500 kHz to 1 Hz
- **ROM:** BIOS 1.8 (6502-BIOS v1.x) from the SD card's ROMs/BIOS.bin
- **Program:** `sitting1`, `via-elimination`, `assessment`, `j4`, `buslog`, `fix`, `fix-backplane`
- **Result**, run by run in order:
  - `sitting1` ×1: fail
  - `via-elimination` ×1: fail
  - `assessment` ×1: fail
  - `j4` ×1: fail
  - `buslog` ×1: fail
  - `fix` ×1: clean
  - `fix-backplane` ×1: clean
- **Log:** [`logs/2026-12-07-dbc-sitting1/`](logs/2026-12-07-dbc-sitting1/)
- **Conclusion:** (to be written)

## 2026-11-23 · The DB Emulator's BIOS to 1.8

- **Machine:** no machine: the DEV Board's SD card, in the Mac.
- **Program:** `ROMs/BIOS.bin` on the card replaced, then the card unmounted, remounted and the file hashed.
- **Result:** BIOS 1.6 → 1.8, SHA-256 `0343d53e…` after the remount.
- **Log:** none.
- **Conclusion:** the DB Emulator boots BIOS 1.8 from here on.
