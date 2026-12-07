#!/usr/bin/env bash
# Builds and runs the machine's tests on this computer. No Teensy, no PlatformIO.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

LIB=../../lib
SOURCES=(
  "$LIB/machine/machine.cpp" "$LIB/machine/cart/Cart.cpp"
  "$LIB/machine/cards/GPIOCard.cpp" "$LIB/machine/cards/RAMCard.cpp" "$LIB/machine/cards/RTCCard.cpp"
  "$LIB/machine/cards/SerialCard.cpp" "$LIB/machine/cards/StorageCard.cpp"
  "$LIB/machine/cards/gpio/GPIOJoystickAttachment.cpp" "$LIB/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp"
  "$LIB/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp"
)

cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/w65c02/w65c02.c" -o build/w65c02.o
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/hal/mac/hal_mac.c" -o build/hal_mac.o
CXX=(c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -I "$LIB/machine/cards" -I "$LIB/machine/cards/gpio")
for test in routes rtc; do
  "${CXX[@]}" "$test.cpp" "${SOURCES[@]}" build/w65c02.o build/hal_mac.o -o "build/$test"
  "./build/$test"
done
