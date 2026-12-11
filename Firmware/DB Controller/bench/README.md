# The DB Controller at the bench

Three sittings, each a script that does every step the tools can and asks for the rest. Each run is logged in
AC6502-DEV's `Bench/LOG.md`, as every bench run is (forge's `bench/README.md`, *A session*).

```sh
cd "Firmware/DB Controller"
pio run -e devboard -t upload                   # the DB Controller on the DEV Board's Teensy
node bench/sitting.mjs 1 --session dbc-sitting1 --setup my-setup.json
node bench/sitting.mjs 2 --session dbc-sitting2 --answers answers.txt
node bench/sitting.mjs 3 --session dbc-sitting3
```

Every script runs against `devsim` first, with `--devsim`, from start to finish in a few minutes: that is how the
scripts are tested. Steps for a person, the scope or a cable are passed over there, and say so.

A sitting taken up again runs only some of its steps: `--from 1.5`, `--to 1.8`, or both (`--from 1.1 --to 1.1` for one).
A step that needs a card an earlier step fitted asks for it when it comes first. Prove the range on devsim first too.

```sh
node bench/sitting.mjs 1 --devsim --from 1.5 --to 1.6
node bench/sitting.mjs 1 --session dbc-sitting1 --from 1.5 --fitted --scope 192.168.0.124 --scope-archive DIR --answers answers.txt
```

- `--fitted`: the cards the steps ask for are on the Backplane already, so no power-off is asked for to fit one.
- `--answers FILE`: each question's answer is the next line added to FILE (`y`, `n` or `s`, then a note), for a sitting
  run in the background while someone relays what the person at the bench says. `--say` speaks each question and
  instruction aloud.
- `--scope HOST`: the DS1054Z on the network, read by `scope.py` (run with `~/.venvs/scope/bin/python`, which has numpy).
  Steps 1.2 to 1.4 then measure rather than ask: one capture of `dev-scope` running, 12 ms of the bus at 4 ns, gives
  PHI2's periods, each external cycle's address and RWB set-up and hold, the written byte's, and the 65C22's, the video
  chip's and the sound chip's reads against the moment the byte is taken; 1.4 then asks for CH3 on RESB and a
  power-off, and keeps RESB against PHI2 from the power coming back to RESB's release. 1.9 times the PC while RDY is
  held, and 1.10 measures PHI2 at each slow clock. Probes go on J7 only: with the VCS Output Board on its ribbon in J7,
  there are none, so the scope's steps come before it. The captures are bulk, so they are kept off the repository, on
  the owner's Mac: `--scope-archive DIR`, which `--scope` needs, names the folder. `scope.py analyze bus FILE` reads
  one again.
- On the guarded release (`devboard_guard`), each step is watched by its guard: a reset or a watchdog warning during a
  step fails it; late batches, slow seconds and moved cycles are noted.

## What to have out

- The DEV Board, with its Teensy 4.1 (PSRAM fitted), the SD card and the coin cell. The SD card is FAT32, with
  BIOS 1.8 as `ROMs/BIOS.bin` and the folders `Carts`, `Programs` and `Snapshots`
- A USB cable from the Teensy to this Mac: the board's power, and its three serial ports
- A COB Backplane, beside the DEV Board on the plate
- The GPIO Card, a VGA Card, a Sound Card (an amplified speaker on its `AUDIO` jack; it has no amplifier) and the COB Memory Card, with BIOS 1.8 on its EEPROM
- A VGA monitor for the VGA Card
- A USB keyboard and a joystick for the DEV's USB host port
- The scope (DS1054Z), with its probes; a wire to pull RDY low
- An Ethernet cable to the network, and this Mac on the same network
- A good `Storage.bin`: 256 MB at the SD card's root. A shorter one fails `selftest`; delete it and the DEV
  makes a new one at power-on, which takes about half a minute

## Sitting 1: the Teensy, then the bus with real cards

1. The DEV Board alone on USB, the Backplane off. `selftest`, then PHI2, the margins and the turn-rounds on the scope.
2. The Backplane on, and one card at a time, in this order, the script saying when:
   **the GPIO Card at IO 6** (the stand-in is switched off for it), **the VGA Card at IO 8**, **the Sound Card at
   IO 7**, **the Memory Card** (RAM, then ROM, then both switched to the bus).
3. RDY pulled low by hand on a loop of reads and writes; the slow clocks, 500 kHz to 1 Hz.
4. Every card fitted, the stand-ins and RAM and ROM back inside, the BIOS at its prompt for an hour (`--minutes`).

## Sitting 2: Ethernet, and the page

The Ethernet cable in; no card is needed. The person at the bench is needed twice, both near the start (the
owner, 2026-12-08: hand actions few and short, never halfway through a long run): the cable out for 2.1's first
pass of speeds, and one pull of ten seconds a few seconds into 2.2. The script sees each on the agent port
(`network`), so there is nothing to answer.

1. **The CPU check:** `dev-scope` running (its video and sound reads go out on the bus, a card there or not), and a
   second at every clock speed, with the cable out, in, and with four clients sending commands as fast as the board
   answers. Each second is timed by the board's `counts` at its start and end: selftest's own measures, PHI2's phase
   among them, but read at once, as `selftest` holds every port while it measures and the commands would wait out
   the very second measured. The same at every speed in all three: the cycles, nothing moved or late, PHI2 on its
   schedule. The CPU's share at 1 MHz is reported for each.
2. **The stability check:** 100,000 `read` commands (`--commands`), each answer checked against the ROM, with the
   page open in two headless browsers and loaded again a second after each load; the cable pulled once, 3,000
   commands in. A command not answered is sent again until it is.
3. A command a second for a few minutes (`--hours`, 0.1; there is no day's soak), the page open, the network
   switched off and on halfway by the script; then a DHCP renewal forced (`network renew`), sent and answered, and
   the board at the same address after it. Both stability checks end with the machine running and the heap
   (`info`'s `heap`) no more than 4 KB up.
4. `6502.local` answers, at the board's address, with `_http._tcp` on port 80 (`dns-sd`).
5. **The page's CPU check:** 1 again, cable in, with and without the page loading over and over in two browsers.

The commands go to the address the board gives on its agent port (`--address` sets another), so the checks measure
the board rather than name lookups.

## Sitting 3: the bench test

The release build, the DEV Board with the VCS Output Board on J5 (or a Backplane with a VGA Card and a Sound Card),
BIOS 1.8, and a new coin cell in BT1. It tests what sittings 1 and 2 hadn't shown (the owner, 2026-12-08), and asks
for a hand four times, all in its first few minutes and its third step:

1. A USB keyboard (`PRINT 6*7` typed on it, 42 seen on the console through the BIOS's serial mirror), then an Xbox
   One or Xbox 360 controller in its place, every direction and button seen by `JOY(1)` and nothing a stick can't give.
2. WizardsLab and BankedDemo-512K (from AC6502-ASM, or `--banked-cart FILE`) from the SD card, each measured by the
   board's `counts` while it plays (its speed against the clock, moved and late cycles), and looked at and listened to.
3. The clock kept across a reset; then one power-off, with a file saved, the RAM Card's stand-in switched to the bus
   and the clock read before it: after it, the clock moved as the Mac's did, the switch is kept and the file runs.
4. The 512 KB cart sent to the SD card twice, whole, with nobody at the bench.

## The test programs

`programs/`, built by the script with cc65 into `build/` (ignored by git), sent to the SD card and run with `SYS`:

| Program | What it does |
|---|---|
| `dev-via.asm` | the 65C22 at IO 6: five registers, every value, 80 passes (102,400 writes each); timer 1 read twice, 8 cycles apart, 256 times |
| `dev-vdp.asm` | the video card at IO 8: 16 KB of VRAM written and read back, then 120 frames counted, which the script times |
| `dev-sid.asm` | the sound card at IO 7: OSC3 moving, read 256 times; then a scale, C to C, 0.4 s a note with 0.1 s between, to listen to |
| `dev-scope.asm` | for the scope (1.2 to 1.4): two writes to the 65C22 and nine reads, the 65C22's, the video chip's and the sound chip's, each card read over a held 0 and a held 1, for ever |
| `dev-memtest.asm` | the Memory Card's RAM with the DEV's switched to the bus (1.8): $2000-$7EFF written and read back, a pattern then inverted; POKEd in through BASIC at $1E00, as `load program` writes only the DEV's own RAM |

The RAM Card's test is `test/devsim/programs/ramcard.s`, all 512 KB.
