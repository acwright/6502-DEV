#!/usr/bin/env bash
# Every test of the DB Controller, on this computer. No Teensy, no PlatformIO.
#
#   ./run.sh         everything
#   ./run.sh quick   everything but the third-party CPU suites, which need
#                    6502-EMULATOR's test-suites/ (see cpu/README.md)
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"

if [[ "${1:-}" == "quick" ]]; then
  cpu/run.sh own
else
  cpu/run.sh
fi
machine/run.sh
storage/run.sh
cart/run.sh
echo "All the DB Controller's tests passed."
