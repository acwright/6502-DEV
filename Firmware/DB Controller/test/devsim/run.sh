#!/usr/bin/env bash
# devsim boots the released BIOS 1.8 and does what a builder would: the
# emulator's two TMS9918A goldens replayed (the BIOS to its prompt, and a flat
# cart), a file saved and loaded on the Storage Card and again after a
# power-off, a program run, a banked cart through all its banks, all 512 KB of
# the RAM Card, and the USB keyboard.
#
# Three times: with the cards called directly; through the pin code and the
# model of the DEV Board (--pins), which stops devsim at any rule broken; and
# through the pins late where the Teensy can be (--late). The goldens are left
# out of the last: a moved cycle is a PHI2 period the TMS9918A counts and the
# core doesn't, so its frames fall on other cycles.
#
# Reads, from beside this repository unless set:
#   EMULATOR  AC6502-EMULATOR: BIOS 1.8, Wizards Lab and the goldens
#   ASM       AC6502-ASM: BankedDemo's source
# and needs cc65 (ca65, ld65) and python3.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
HERE="$(pwd)"
BUILD="$HERE/build"
rm -rf "$BUILD"
mkdir -p "$BUILD"

EMULATOR="$(cd "${EMULATOR:-../../../../../../NodeJS/AC6502-EMULATOR}" && pwd)"
ASM="$(cd "${ASM:-../../../../../../Assembly/AC6502-ASM}" && pwd)"
GOLDENS="$EMULATOR/src/tests/goldens/tms9918a"
BIOS="$EMULATOR/src/renderer/public/roms/BIOS.bin"
BIOS_1_8=03dc44223ffc1138faeb57e9df5c531a9dffb1ae   # shasum of AC6502-BIOS's v1.8 BIOS.bin

if [[ ! -f "$GOLDENS/bios/ok.vram.bin" || ! -f "$ASM/BankedDemo/BankedDemo.asm" ]]; then
  echo "AC6502-EMULATOR or AC6502-ASM is not where it was looked for, so devsim was NOT tested. Set EMULATOR and ASM."
  exit 1
fi
if [[ "$(shasum "$BIOS" | cut -d' ' -f1)" != "$BIOS_1_8" ]]; then
  echo "$BIOS is not BIOS 1.8."
  exit 1
fi

../../devsim/build.sh
DEVSIM_BIN=../../devsim/build/devsim
CLOCK=1767225600                     # 2026-01-01 00:00:00 UTC, the goldens' clock
MODE=()
devsim() { "$DEVSIM_BIN" "${MODE[@]+"${MODE[@]}"}" "$@"; }

# A fresh SD card, as a builder sets one up
sd() {
  rm -rf "$BUILD/$1"
  mkdir -p "$BUILD/$1/ROMs" "$BUILD/$1/Carts" "$BUILD/$1/Programs"
  cp "$BIOS" "$BUILD/$1/ROMs/BIOS.bin"
  echo "$BUILD/$1"
}

# The programs and the banked cart, built here
for p in hello ramcard; do
  ca65 -o "$BUILD/$p.o" "programs/$p.s"
  ld65 -C programs/program.cfg -o "$BUILD/$p.bin" "$BUILD/$p.o"
done
(cd "$ASM/BankedDemo" && ca65 -D FLASH -o "$BUILD/BankedDemo.o" BankedDemo.asm && \
 ld65 -C ../6502-512K.cfg -o "$BUILD/BankedDemo-512K.crt" "$BUILD/BankedDemo.o")

scenarios() {
  SD=$(sd goldens)
  cp "$EMULATOR/src/tests/fixtures/WizardsLab.crt" "$SD/Carts/"
  if [[ "$GOLDENS_TOO" == yes ]]; then
    echo "1. the emulator's TMS9918A goldens, replayed"
    devsim --sd "$SD" --clock $CLOCK \
      --run 7000000 --vram "$BUILD/ok.vram" \
      --type 'FOR I=1 TO 15:PRINT "LINE";I:NEXT\r' --run 3000000 --vram "$BUILD/screenful.vram" \
      --type 'PRINT "SCROLLED"\r' --run 3000000 --vram "$BUILD/scroll.vram"
    devsim --sd "$SD" --clock $CLOCK --cart /Carts/WizardsLab.crt --reset \
      --run 1000000 --vram "$BUILD/frame-60.vram" --run 2000000 --vram "$BUILD/frame-180.vram" \
      --run 2000000 --vram "$BUILD/frame-300.vram" --run 5000000 --vram "$BUILD/frame-600.vram"
    for golden in bios/ok bios/screenful bios/scroll wizardslab/frame-60 wizardslab/frame-180 wizardslab/frame-300 wizardslab/frame-600; do
      cmp -s "$BUILD/$(basename $golden).vram" "$GOLDENS/$golden.vram.bin" || { echo "  FAIL  $golden: the VRAM differs from the golden's"; exit 1; }
    done
    echo "   7 checkpoints, every byte of VRAM the golden's"
  fi

  echo "2. the screen and a picture"
  devsim --sd "$SD" --clock $CLOCK --until OK --screen --picture "$BUILD/prompt.png" > "$BUILD/prompt.txt"
  grep -q "30718 BYTES FREE" "$BUILD/prompt.txt" || { echo "  FAIL  the screen isn't the prompt"; exit 1; }
  [[ "$(head -c 8 "$BUILD/prompt.png" | xxd -p)" == "89504e470d0a1a0a" ]] || { echo "  FAIL  the picture isn't a PNG"; exit 1; }
  echo "   the prompt, as text and as a PNG"

  echo "3. a file saved and loaded on the Storage Card, and again after a power-off"
  SD=$(sd storage)
  devsim --sd "$SD" --clock $CLOCK --until OK \
    --type '10 PRINT "SAVED AND LOADED"\r' --type 'SAVE "TEST"\r' --run 2000000 \
    --type 'NEW\r' --type 'LOAD "TEST"\r' --run 2000000 --type 'RUN\r' --until "SAVED AND LOADED" > /dev/null
  devsim --sd "$SD" --clock $CLOCK --until OK --type 'DIR\r' --until "TEST" \
    --type 'LOAD "TEST"\r' --run 2000000 --type 'RUN\r' --until "SAVED AND LOADED" > /dev/null
  echo "   saved, loaded, listed and loaded again"

  echo "4. a program"
  SD=$(sd program)
  cp "$BUILD/hello.bin" "$SD/Programs/HELLO.BIN"
  devsim --sd "$SD" --clock $CLOCK --until OK --program /Programs/HELLO.BIN --type 'SYS 2048\r' --until "PROGRAM RAN" > /dev/null
  echo "   loaded at \$0800 and run"

  echo "5. a banked cart, all eight banks and back to the first"
  SD=$(sd banked)
  cp "$BUILD/BankedDemo-512K.crt" "$SD/Carts/"
  steps=(--cart /Carts/BankedDemo-512K.crt --reset --run 3000000 --vram "$BUILD/bank0.vram")
  dumps=("$BUILD/bank0.vram")
  for k in 1 2 3 4 5 6 7 8; do
    steps+=(--type A --run 1500000 --vram "$BUILD/bank$k.vram")
    dumps+=("$BUILD/bank$k.vram")
  done
  devsim --sd "$SD" --clock $CLOCK "${steps[@]}"
  python3 check-banks.py "$BUILD/BankedDemo-512K.crt" "${dumps[@]}"

  echo "6. all 512 KB of the RAM Card, and the test failing with no PSRAM"
  SD=$(sd ramcard)
  cp "$BUILD/ramcard.bin" "$SD/Programs/RAMCARD.BIN"
  devsim --sd "$SD" --clock $CLOCK --until OK --program /Programs/RAMCARD.BIN --type 'SYS 2048\r' \
    --limit 80000000 --until "RAMCARD OK" > /dev/null
  devsim --sd "$SD" --clock $CLOCK --psram 0 --until OK --program /Programs/RAMCARD.BIN --type 'SYS 2048\r' \
    --limit 80000000 --until "RAMCARD BAD" > /dev/null
  echo "   512 KB written and read back; with no PSRAM the banks alias and it says so"

  echo "7. the USB keyboard"
  SD=$(sd keyboard)
  devsim --sd "$SD" --clock $CLOCK --until OK --key 'PRINT 6*7;"KEYS";CHR$(34)\r' --until '42KEYS"' > /dev/null
  echo "   typed into BASIC, shifted symbols included"
}

echo "With the cards called directly:"
MODE=(); GOLDENS_TOO=yes; scenarios
echo "Through the pins and the model of the board:"
MODE=(--pins); GOLDENS_TOO=yes; scenarios
echo "Through the pins, late where the Teensy can be:"
MODE=(--pins --late 1); GOLDENS_TOO=no; scenarios
echo "devsim: all passed"
