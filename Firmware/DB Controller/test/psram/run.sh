#!/usr/bin/env bash
# psram.cpp's decisions (psram_plan.h), on this computer, for every way a
# Teensy 4.1's two footprints can be filled, and the DB Emulator's copies of the
# three files checked byte for byte against these.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

for f in psram.cpp psram.h psram_plan.h; do
  cmp "../../lib/hal/teensy/$f" "../../../DB Emulator/src/$f" \
    || { echo "the DB Emulator's src/$f differs from lib/hal/teensy/$f"; exit 1; }
done

c++ -std=c++17 -O1 -Wall -Wextra -Wpedantic -Werror psram.cpp -o build/test_psram
./build/test_psram
