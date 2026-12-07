#!/usr/bin/env bash
# Builds devsim into devsim/build/devsim. No Teensy, no PlatformIO.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

LIB=../lib
SOURCES=(
  main.cpp DevsimBus.cpp png.cpp cards/TMS9918A.cpp cards/SID.cpp board/DevBoard.cpp
  "$LIB/bus/BusPins.cpp" "$LIB/bus/BusRunner.cpp" "$LIB/bus/mac/bus_hw_mac.cpp"
  "$LIB/control/Agent.cpp" "$LIB/control/Commands.cpp" "$LIB/control/Control.cpp" "$LIB/control/Firmware.cpp"
  "$LIB/control/Menu.cpp" "$LIB/control/Settings.cpp" "$LIB/control/Xmodem.cpp"
  "$LIB/machine/machine.cpp" "$LIB/machine/cart/Cart.cpp"
  "$LIB/machine/cards/GPIOCard.cpp" "$LIB/machine/cards/RAMCard.cpp" "$LIB/machine/cards/RTCCard.cpp"
  "$LIB/machine/cards/SerialCard.cpp" "$LIB/machine/cards/StorageCard.cpp"
  "$LIB/machine/cards/gpio/GPIOJoystickAttachment.cpp" "$LIB/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp"
  "$LIB/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp"
  "$LIB/net/NetServer.cpp"
)

cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/w65c02/w65c02.c" -o build/w65c02.o
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/hal/mac/hal_mac.c" -o build/hal_mac.o
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/net/http.c" -o build/http.o
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/net/page.c" -o build/page.o
c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -DDBC_NET -I "$LIB/machine/cards" -I "$LIB/machine/cards/gpio" \
    "${SOURCES[@]}" build/w65c02.o build/hal_mac.o build/http.o build/page.o -lz -o build/devsim
