# DB Controller sitting 3 (cut down): notes

The owner ruled phase 10 cut down (2026-12-08): what sittings 1 and 2 already showed isn't repeated (the boot, the
RAM Card's 512 KB, the menu, agent port and network, video and sound on the Output Board, a stand-in switched for a
real card). The machine is the DEV Board with the VCS Output Board on J5 (no VGA Card or Sound Card to hand), on the
release build. Run by hand with the scripts here, the owner at the bench, the results relayed in the chat.

1. **The coin cell:** the old one measured flat (the owner, with a meter): that explains 2026-12-07's clock reading
   2019-01-01 after a power-off. A new one, measured good. The clock read 2019-01-01 00:04 after the change, and
   `teensy_loader_cli` doesn't set it (the Teensy Loader app does), so it counts from there; the power-off check
   compares its count with the Mac's, not the date.
2. **The release build** flashed with `core.mjs flash --env devboard` (taught the plain release here: it waited for a
   core build's answer).
3. **The USB keyboard: none worked,** three of them (two wired, one wireless), all of which the DB Emulator reads.
   devsim's test 7 types into BIOS 1.8 through the same GPIO stand-in, so the break was on the Teensy. The DB
   Emulator declares three `USBHIDParser`s; the DB Controller's port dropped them, and in this USBHost_t36
   `KeyboardController` is only a HID input, given a keyboard by a parser's `claim_collection()`. With the parsers
   back: `PRINT 6*7` typed on the keyboard, 42 on the screen (`con.mjs`, the BIOS's serial mirror on).
4. **The Xbox controller** (official, read as an Xbox One): `joy.mjs` prints `JOY(1)` when it changes. First: the
   directions came, A, B, X and Y never did, and readings no stick can give (79: up and down; 47: left and right).
   The code, as the DB Emulator's: A, B, X, Y from bits 0-3 (sync, start, back on an Xbox One; A-Y are bits 4-7),
   up taken as a negative Y (up is positive), and a stick counted as pushed past 128 of 32,768, which one at rest
   crosses. Fixed for the Xbox One (GIP) and the Xbox 360 (XInput's layout), a quarter of the travel to count:
   127 right, 239 up, 191 left, 223 down, 254 A, 253 B, 247 Y, 251 X, each back to 255, nothing stray.
5. **WizardsLab (32K, flat) from the SD card:** the owner: looks and sounds right. `cart.mjs`, two 5-second windows
   of `counts` while it ran: 4,243,650 and 4,231,903 cycles (84.8% and 84.6% of 1 MHz), 82,000 bus accesses a second
   (about one cycle in ten), 758,837 and 770,562 periods moved, no late idles or latches, PHI2 20 and 12 clocks, CPU
   83.0%. So it isn't the CPU running out: each bus access costs about 1,150 clocks (nearly two periods), the core
   can't run ahead past one, and each costs about 1.85 periods more on average. Ruling 24 allows the bus to slow
   on external cycles; the owner judged the result by eye and ear.

Left for when the owner is back: the banked cart (BankedDemo-512K from 6502-ASM's current build), then one
power-off with a file saved, a switch changed and the clock read before it.
