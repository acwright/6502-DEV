# The DB Controller at the bench

Three sittings, each a script that does every step the tools can and asks for the rest. Each run is logged in
6502-DEV's `Bench/LOG.md`, as every bench run is (`Tools/bench/README.md`, *A session*).

```sh
cd "Firmware/DB Controller"
pio run -e devboard -t upload                   # the DB Controller on the DEV Board's Teensy
node bench/sitting.mjs 1 --session dbc-sitting1 --setup my-setup.json
node bench/sitting.mjs 2 --session dbc-sitting2 --address 6502.local
node bench/sitting.mjs 3 --session dbc-sitting3
```

Every script runs against `devsim` first, with `--devsim`, from start to finish in a few minutes: that is how the
scripts are tested. Steps for a person, the scope or a cable are passed over there, and say so.

## What to have out

- The DEV Board, with its Teensy 4.1 (PSRAM fitted), the SD card and the coin cell. The SD card is FAT32, with
  BIOS 1.8 as `ROMs/BIOS.bin` and the folders `Carts`, `Programs` and `Snapshots`
- A USB cable from the Teensy to this Mac: the board's power, and its three serial ports
- A COB Backplane, in the DEV Output Board's place on the plate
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

The Ethernet cable in, the cards from sitting 1 fitted. The script asks for the cable to be pulled and put back.
`--commands` (100,000) and `--hours` (24) set the two stability checks; the page is open in two headless browsers
throughout. `--address` is the board's address: `6502.local` unless given.

## Sitting 3: the bench test

The release build, the DEV Board with the Backplane, the VGA Card and the Sound Card, the stock BIOS, a USB
keyboard and a joystick. The script asks for two power-offs (a file and the time kept across them, and a switch)
and for the eyes and ears on the screen and the amplified speaker. A banked cart is built from 6502-ASM's BankedDemo when
that repository is beside this one, or given with `--banked-cart FILE`.

## The test programs

`programs/`, built by the script with cc65 into `build/` (ignored by git), sent to the SD card and run with `SYS`:

| Program | What it does |
|---|---|
| `dev-via.asm` | the 65C22 at IO 6: five registers, every value, 80 passes (102,400 writes each); timer 1 read twice, 8 cycles apart, 256 times |
| `dev-vdp.asm` | the video card at IO 8: 16 KB of VRAM written and read back, then 120 frames counted, which the script times |
| `dev-sid.asm` | the sound card at IO 7: OSC3 moving, read 256 times; then a scale, C to C, to listen to |

The RAM Card's test is `test/devsim/programs/ramcard.s`, all 512 KB.
