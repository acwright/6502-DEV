#!/usr/bin/env bash
# Builds and runs the CPU core's tests on this computer. No Teensy, no PlatformIO.
#
#   ./run.sh            everything
#   ./run.sh own        only our own tests, which need nothing downloaded
#
# The third-party suites are read from CPU_SUITES, by default AC6502-EMULATOR's
# test-suites/ beside this repository (see README.md).
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build

SUITES="${CPU_SUITES:-../../../../../../NodeJS/AC6502-EMULATOR/test-suites}"
CFLAGS=(-std=c99 -O2 -Wall -Wextra -Wpedantic -Werror -I ../../lib/w65c02)
CORE=../../lib/w65c02/w65c02.c

cc "${CFLAGS[@]}" own.c "$CORE" -o build/own
./build/own

if [[ "${1:-}" == "own" ]]; then
    exit 0
fi

if [[ ! -f "$SUITES/klaus/6502_functional_test.bin" || ! -f "$SUITES/harte/a9.json" ]]; then
    echo "The test suites are not in $SUITES, so they were NOT run."
    echo "Fetch them with 'npm run fetch:conformance' in AC6502-EMULATOR, or set CPU_SUITES."
    exit 1
fi

# Klaus Dormann's interrupt test, from our ca65 translation.
ca65 -g -o build/6502_interrupt_test.o -l build/6502_interrupt_test.lst programs/6502_interrupt_test.ca65
ld65 build/6502_interrupt_test.o -o build/6502_interrupt_test.bin -C programs/klaus.cfg -Ln build/6502_interrupt_test.lbl

cc "${CFLAGS[@]}" programs.c "$CORE" -o build/programs
./build/programs "$SUITES" build

cc "${CFLAGS[@]}" harte.c "$CORE" -o build/harte
./build/harte "$SUITES"
