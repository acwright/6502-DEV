#!/usr/bin/env bash
# psram.cpp's decisions (psram_plan.h), on this computer, for every way a
# Teensy 4.1's two footprints can be filled.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

c++ -std=c++17 -O1 -Wall -Wextra -Wpedantic -Werror psram.cpp -o build/test_psram
./build/test_psram
