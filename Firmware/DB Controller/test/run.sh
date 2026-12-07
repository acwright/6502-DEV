#!/usr/bin/env bash
# Every test of the DB Controller, on this computer. No Teensy, no PlatformIO.
#
#   ./run.sh         everything
#   ./run.sh quick   only the tests that need nothing from another repository:
#                    not the third-party CPU suites, the emulator's goldens or
#                    devsim's boot test (see each folder's run.sh for what it reads)
#
# The network's stability check takes minutes, and runs on its own:
# net/run.sh stability.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"

if [[ "${1:-}" == "quick" ]]; then
  cpu/run.sh own
  machine/run.sh
  storage/run.sh
  cart/run.sh
  bus/run.sh
  control/run.sh
  net/run.sh
  echo "The DB Controller's own tests passed (quick: the suites from other repositories were not run)."
  exit 0
fi

cpu/run.sh
machine/run.sh
storage/run.sh
cart/run.sh
bus/run.sh full
control/run.sh full
net/run.sh full
video/run.sh
devsim/run.sh
echo "All the DB Controller's tests passed."
