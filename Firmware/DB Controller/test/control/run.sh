#!/usr/bin/env bash
# The command layer, the settings, XMODEM, the menu and the agent port, on this
# computer; then, with `full`, every agent command and the menu's upload against
# devsim serving its ports, through Tools/bench's own client (agent.mjs).
#
#   ./run.sh         the unit tests (needs nothing from another repository)
#   ./run.sh full    and agent.mjs, which reads BIOS 1.8 from AC6502-EMULATOR
#                    (EMULATOR, as test/devsim) and needs Node 22
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

LIB=../../lib
SOURCES=(
  control.cpp ../../devsim/board/DevBoard.cpp
  "$LIB/control/Agent.cpp" "$LIB/control/Commands.cpp" "$LIB/control/Control.cpp" "$LIB/control/Firmware.cpp"
  "$LIB/control/Menu.cpp" "$LIB/control/Settings.cpp" "$LIB/control/Xmodem.cpp"
  "$LIB/bus/BusPins.cpp" "$LIB/bus/BusRunner.cpp" "$LIB/bus/mac/bus_hw_mac.cpp"
  "$LIB/machine/machine.cpp" "$LIB/machine/cart/Cart.cpp"
  "$LIB/machine/cards/GPIOCard.cpp" "$LIB/machine/cards/RAMCard.cpp" "$LIB/machine/cards/RTCCard.cpp"
  "$LIB/machine/cards/SerialCard.cpp" "$LIB/machine/cards/StorageCard.cpp"
  "$LIB/machine/cards/gpio/GPIOJoystickAttachment.cpp" "$LIB/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp"
  "$LIB/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp"
)

cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/w65c02/w65c02.c" -o build/w65c02.o
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/hal/mac/hal_mac.c" -o build/hal_mac.o
c++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -I "$LIB/machine/cards" -I "$LIB/machine/cards/gpio" \
    "${SOURCES[@]}" build/w65c02.o build/hal_mac.o -o build/control
./build/control

if [[ "${1:-}" == "full" ]]; then
  node agent.mjs
fi
