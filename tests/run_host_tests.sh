#!/usr/bin/env bash
# Host tests (no hardware needed): run from anywhere.
#   1. relay controller protocol core:  promini-relay/test/test_controller.py
#   2. ESP32 link code <-> controller core, in memory, with fault injection:  tests/integration/link_test.cpp
#   3. production guard: the kiosk and relay firmware hold no demo mode, sample data or membership (removed in kiosk 1.5.0)
set -euo pipefail
cd "$(dirname "$0")/.."
python3 promini-relay/test/test_controller.py | tail -3
bin="$(mktemp -t link_test.XXXXXX)"
trap 'rm -f "$bin"' EXIT
c++ -std=c++14 -Wall -Wextra \
    -I tests/integration -I shared/relay_proto -I promini-relay/src -I esp32-kiosk/src \
    tests/integration/link_test.cpp esp32-kiosk/src/relay_link.cpp -include vector -o "$bin"
"$bin" | tail -4

# 3. The firmware must stay free of demo code. (The dashboard's own demo mode, in ota-dashboard/, is a different thing and stays.)
firmware=$(find esp32-kiosk/src promini-relay/src shared/relay_proto -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.c' -o -name '*.ino' \) -not -path '*/fonts/*')
# shellcheck disable=SC2086
if grep -niE '\bdemo\b|\bmember(s|ship)?\b' $firmware; then
  echo "FAIL: demo or membership text in the firmware sources (see above)"
  exit 1
fi
echo "production guard: no demo or membership text in $(echo "$firmware" | wc -l) firmware files"
