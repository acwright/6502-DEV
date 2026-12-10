#!/usr/bin/env bash
# devsim's TMS9918A against AC6502-EMULATOR's TMS9918A goldens, read from GOLDENS,
# by default AC6502-EMULATOR's src/tests/goldens beside this repository.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

GOLDENS="${GOLDENS:-../../../../../../NodeJS/AC6502-EMULATOR/src/tests/goldens}"
if [[ ! -f "$GOLDENS/tms9918a/bios/ok.idx.bin" ]]; then
  echo "The TMS9918A goldens are not in $GOLDENS, so they were NOT checked. Set GOLDENS."
  exit 1
fi

c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror goldens.cpp ../../devsim/cards/TMS9918A.cpp -o build/goldens
./build/goldens "$GOLDENS"

# The sprites, against references drawn by the emulator's model (no goldens needed)
c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror sprites.cpp ../../devsim/cards/TMS9918A.cpp -o build/sprites
./build/sprites
