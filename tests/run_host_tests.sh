#!/usr/bin/env bash
# Host tests (no hardware needed): run from anywhere.
#   1. relay controller protocol core:  promini-relay/test/test_controller.py
#   2. ESP32 link code <-> controller core, in memory, with fault injection:  tests/integration/link_test.cpp
#   3. production guard: the production kiosk and the relay firmware hold no demo mode, sample data or membership (tests/production_guard.py;
#      the demo firmware is built from the same kiosk sources, its parts sit between #if KIOSK_DEMO and #endif)
set -euo pipefail
cd "$(dirname "$0")/.."
python3 promini-relay/test/test_controller.py | tail -3
bin="$(mktemp -t link_test.XXXXXX)"
trap 'rm -f "$bin"' EXIT
c++ -std=c++14 -Wall -Wextra \
    -I tests/integration -I shared/relay_proto -I promini-relay/src -I esp32-kiosk/src \
    tests/integration/link_test.cpp esp32-kiosk/src/relay_link.cpp -include vector -o "$bin"
"$bin" | tail -4

# 3. The production firmware must stay free of demo code. (The dashboard's own demo mode, in ota-dashboard/, is a different thing and stays.)
python3 tests/production_guard.py
