#!/usr/bin/env bash
# Builds and runs the cart's tests on this computer. No Teensy, no PlatformIO.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

LIB=../../lib
cc -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -c "$LIB/hal/mac/hal_mac.c" -o build/hal_mac.o
c++ -std=c++17 -O1 -Wall -Wextra -Wpedantic -Werror \
    test_cart.cpp "$LIB/machine/cart/Cart.cpp" build/hal_mac.o -o build/test_cart
./build/test_cart
