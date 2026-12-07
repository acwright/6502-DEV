#!/usr/bin/env bash
# The network: its request parser on its own, then the server through the
# Mac's own sockets, with the machine running behind it, then the faults put in
# on purpose (faults.py); then, with `full`, every agent command over the
# network against devsim, and with `stability`, the desk's stability check
# (100,000 commands, clients that misbehave, and the page open in two
# browsers), about a quarter of an hour.
#
#   ./run.sh              the parser, the server and the faults (needs nothing from another repository)
#   ./run.sh full         and agent.mjs over the network (as test/control's), and
#                         the page in headless Chrome (page.mjs)
#   ./run.sh stability [COMMANDS]   the stability check, 100,000 commands unless given
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

../../html/build.py --check

SANITIZE=(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
cc -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror "${SANITIZE[@]}" http_test.c ../../lib/net/http.c -o build/http
./build/http

LIB=../../lib
SOURCES=(
  server.cpp ../../devsim/board/DevBoard.cpp
  "$LIB/net/NetServer.cpp"
  "$LIB/control/Agent.cpp" "$LIB/control/Commands.cpp" "$LIB/control/Control.cpp" "$LIB/control/Firmware.cpp"
  "$LIB/control/Menu.cpp" "$LIB/control/Settings.cpp" "$LIB/control/Xmodem.cpp"
  "$LIB/bus/BusPins.cpp" "$LIB/bus/BusRunner.cpp" "$LIB/bus/mac/bus_hw_mac.cpp"
  "$LIB/machine/machine.cpp" "$LIB/machine/cart/Cart.cpp"
  "$LIB/machine/cards/GPIOCard.cpp" "$LIB/machine/cards/RAMCard.cpp" "$LIB/machine/cards/RTCCard.cpp"
  "$LIB/machine/cards/SerialCard.cpp" "$LIB/machine/cards/StorageCard.cpp"
  "$LIB/machine/cards/gpio/GPIOJoystickAttachment.cpp" "$LIB/machine/cards/gpio/GPIOKeyboardEncoderAttachment.cpp"
  "$LIB/machine/cards/gpio/GPIOKeyboardMatrixAttachment.cpp"
)
cc -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror "${SANITIZE[@]}" -c "$LIB/w65c02/w65c02.c" -o build/w65c02.o
cc -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror "${SANITIZE[@]}" -c "$LIB/hal/mac/hal_mac.c" -o build/hal_mac.o
cc -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror "${SANITIZE[@]}" -c "$LIB/net/http.c" -o build/http.o
cc -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror "${SANITIZE[@]}" -c "$LIB/net/page.c" -o build/page.o
c++ -std=c++17 -O1 -Wall -Wextra -Wpedantic -Werror "${SANITIZE[@]}" -DDBC_NET -I "$LIB/machine/cards" -I "$LIB/machine/cards/gpio" \
    "${SOURCES[@]}" build/w65c02.o build/hal_mac.o build/http.o build/page.o -o build/server
./build/server
./faults.py

case "${1:-}" in
  full) node ../control/agent.mjs --net && node page.mjs ;;
  stability) node stability.mjs "${2:-100000}" --browsers 2 ;;
esac
