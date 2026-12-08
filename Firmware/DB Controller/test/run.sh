#!/usr/bin/env bash
# Every test of the DB Controller, on this computer. No Teensy, no PlatformIO.
#
#   ./run.sh         everything
#   ./run.sh quick   only the tests that need nothing from another repository:
#                    not the third-party CPU suites, the emulator's goldens or
#                    devsim's boot test (see each folder's run.sh for what it reads)
#
# The network's stability check takes a quarter of an hour, and runs on its own:
# net/run.sh stability. So do the three sittings' scripts against devsim, about
# half an hour in all: ./run.sh sittings.
#
# The full run also builds the firmware for the Teensy, both ways, with
# PlatformIO (~/.platformio/penv/bin/pio, or PIO), and fails on any warning
# from the firmware's own files, and if the page built into it is out of date.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"

if [[ "${1:-}" == "quick" ]]; then
  cpu/run.sh own
  machine/run.sh
  storage/run.sh
  cart/run.sh
  bus/run.sh
  control/run.sh
  net/run.sh
  psram/run.sh
  echo "The DB Controller's own tests passed (quick: the suites from other repositories were not run)."
  exit 0
fi

if [[ "${1:-}" == "sittings" ]]; then
  for n in 1 2 3; do node ../bench/sitting.mjs $n --devsim; done
  echo "The three sittings' scripts ran from start to finish against devsim."
  exit 0
fi

cpu/run.sh
machine/run.sh
storage/run.sh
cart/run.sh
bus/run.sh full
control/run.sh full
net/run.sh full
psram/run.sh
video/run.sh
devsim/run.sh

# The Teensy's builds
PIO="${PIO:-$HOME/.platformio/penv/bin/pio}"
if [[ -x "$PIO" ]]; then
  for env in devboard devboard_nonet; do
    log=$(mktemp)
    (cd .. && "$PIO" run -e "$env" > "$log" 2>&1) || { cat "$log"; echo "the $env build failed"; exit 1; }
    if grep -E "^(src|lib)/[^ ]*:[0-9]+:[0-9]+: warning" "$log"; then echo "warnings from the firmware's own files in $env"; exit 1; fi
    grep "teensy_size:   FLASH\|teensy_size:    RAM1" "$log" | sed "s/^/  $env: /"
    rm -f "$log"
  done
else
  echo "PlatformIO isn't at $PIO, so the Teensy builds were NOT checked. Set PIO."
  exit 1
fi
echo "All the DB Controller's tests passed."
