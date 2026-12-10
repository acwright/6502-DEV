#!/usr/bin/env bash
# Builds and runs the pin code's tests against the model of the DEV Board, on
# this computer. No Teensy, no PlatformIO.
#
#   ./run.sh           the tests, then the faults put in on purpose (faults.py)
#   ./run.sh tests     the tests only
#   ./run.sh full      both, and the first 4 million cycles of Klaus Dormann's
#                      functional test with RAM off, from CPU_SUITES (as
#                      test/cpu reads it)
#   ./run.sh whole     the tests, and Klaus's test to its end (about 20 s)
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

LIB=../../lib
BUS=$LIB/bus
OUT=build/bus
SUITES="${CPU_SUITES:-../../../../../../NodeJS/AC6502-EMULATOR/test-suites}"
SOURCES=(
  bus.cpp ../../devsim/board/DevBoard.cpp ../../devsim/cards/SID.cpp
  "$BUS/BusPins.cpp" "$BUS/BusRunner.cpp" "$BUS/mac/bus_hw_mac.cpp"
  "$LIB/machine/machine.cpp" "$LIB/machine/cart/Cart.cpp"
  "$LIB/machine/cards/GPIOCard.cpp" "$LIB/machine/cards/RAMCard.cpp" "$LIB/machine/cards/RTCCard.cpp"
  "$LIB/machine/cards/SerialCard.cpp" "$LIB/machine/cards/StorageCard.cpp"
  "$LIB/machine/cards/gpio/GPIOJoystickAttachment.cpp" "$LIB/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp"
  "$LIB/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp"
)

cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/w65c02/w65c02.c" -o build/w65c02.o
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/hal/mac/hal_mac.c" -o build/hal_mac.o
c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -I "$LIB/machine/cards" -I "$LIB/machine/cards/gpio" \
    "${SOURCES[@]}" build/w65c02.o build/hal_mac.o -o "$OUT"
ARGS=()
if [[ "${1:-}" == "full" || "${1:-}" == "whole" ]]; then
  if [[ ! -f "$SUITES/klaus/6502_functional_test.bin" ]]; then
    echo "Klaus Dormann's functional test is not in $SUITES, so it was NOT run (see test/cpu/README.md)."
    exit 1
  fi
  ARGS=("$SUITES")
  [[ "${1:-}" == "whole" ]] && ARGS+=(whole)
fi
"$OUT" "${ARGS[@]+"${ARGS[@]}"}"

if [[ "${1:-}" != "tests" && "${1:-}" != "whole" ]]; then
  ./faults.py
fi
