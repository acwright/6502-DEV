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

6. **The owner back.** Sending 6502-ASM's current BankedDemo-512K failed part way, three ways: a `data` line
   refused as unparseable, then "the SD card wouldn't take it", also with the machine stopped, at 271,104, 197,888
   and 200,448 bytes; a 3-byte upload and `selftest`'s SD read were fine. To keep the owner's time, the copy already
   on the card was run instead.
7. **BankedDemo-512K (the card's copy):** the owner: the picture right, and the stick changes banks. 100.0% of 1 MHz
   while it waits for the stick, nothing on the bus or moved; the board shows bank $00 between moves (it switches
   a bank in to draw, then back). PHI2 34 clocks once, over selftest's 30; 10 and 14 otherwise.
8. **The power-off** (`power.mjs`): before it, `SAVE "DEVTEST"` (the console's first characters after a reset were
   lost once, typed while BASIC was still starting: "KE 774, 2 ?SYNTAX ERROR" on the screen; a bare Return goes
   first now), the RAM Card's stand-in switched to the bus, the clock read. The owner unplugged USB and put it
   back: **the clock moved 43 s while the Mac's moved 44 (its whole-second reading); the switch kept; `LOAD` and
   `RUN` printed KEPT ACROSS A POWER-OFF.** The switch put back.

**Found, the owner away (the machine left running for it):**

- **Each BIOS start set the clock back** to one moment. Across 2,262 s of the evening the board's clock moved 478.
  A/B on the board: 10 s without a reset, 10 s; across a reset, -44 s, then the same moment again. devsim did the
  same (-6 s, then 0). The RTC stand-in read EOSC (bit 7 of the month register) as 1 = running; the DS1511's
  datasheet: "This bit when set to logic 0 starts the oscillator. When this bit is set to logic 1, the oscillator
  is stopped", and 0 at power-up. BIOS 1.8's ProbeRTC writes EOSC 0 at every start (freeze, the month register,
  thaw), so each start stopped the stand-in's clock, its user copy froze, and the next start's thaw committed the
  frozen time to the Teensy's clock chip. Fixed (`RTCCard.cpp`), with a test replaying ProbeRTC three times after
  time has passed (`test/machine/rtc.cpp`; on the old polarity it fails as the board did). After: devsim 8, 8, 8 s
  and the board 10, 10, 10 s, across resets. 6502-EMULATOR's and the PicoCalc's models had it right; the DB
  Emulator has it wrong (phase 11 deletes it).
- **The clock's time:** `teensy_loader_cli` doesn't set it, so it counted from 2019 all evening; one upload through
  PlatformIO's own (the Teensy Loader app) set it, **to the Mac's local time** (16:17 against 22:17 UTC). The menu's
  Info and the page called it UTC; they name no zone now, and `hal.h` says what it is.
- **Long uploads: every one failed part way** (seven of seven, at 37,120 to 271,104 bytes). On the Teensy 4.1
  `SD.mediaPresent()` is a SEND_STATUS (CMD13) with no sync, and `Machine::service` asks it every 500 ms, between an
  upload's writes, which SdFat streams as one open multi-block write. The Storage Card closes Storage.bin after
  each sector, which is why its soak never failed. `hal_sd_present` no longer asks while a file is open.
  `uploads.mjs`, A/B/A/B on the board: **the fix 4 of 4 whole, without it 0 of 2, the fix again 2 of 2** (2.8 s
  for 512 KB). The card now has 6502-ASM's current BankedDemo-512K, which runs at 100% of 1 MHz.
