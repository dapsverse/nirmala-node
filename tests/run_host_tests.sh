#!/usr/bin/env bash
# Host tests (no hardware needed): run from anywhere.
#   1. relay controller protocol core:  promini-relay/test/test_controller.py
#   2. ESP32 link code <-> controller core, in memory, with fault injection:  tests/integration/link_test.cpp
#   3. production guard: the production kiosk and the relay firmware hold no demo mode, sample data or membership (tests/production_guard.py;
#      the demo firmware is built from the same kiosk sources, its parts sit between #if KIOSK_DEMO and #endif)
#   4. the kiosk's Machine API client (signing, JSON, HTTP, payments, commands, events) against a fake Nirmala backend that checks every signature,
#      timestamp and nonce: tests/mapi_test.cpp with tools/sim/mapi_fake.h
set -euo pipefail
cd "$(dirname "$0")/.."
python3 promini-relay/test/test_controller.py | tail -3
bin="$(mktemp -t link_test.XXXXXX)"
mbin="$(mktemp -t mapi_test.XXXXXX)"
trap 'rm -f "$bin" "$mbin"' EXIT
c++ -std=c++14 -Wall -Wextra \
    -I tests/integration -I shared/relay_proto -I promini-relay/src -I esp32-kiosk/src \
    tests/integration/link_test.cpp esp32-kiosk/src/relay_link.cpp -include vector -o "$bin"
"$bin" | tail -4

# 4. The Machine API client against the fake backend (about 200 checks)
c++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -DMAPI_TEST=1 -I esp32-kiosk/src tests/mapi_test.cpp -o "$mbin"
"$mbin" | tail -3

# 5. The power-meter figures of a cycle and the optional end-of-cycle decision (esp32-kiosk/src/pzem_cycle.h)
pbin="$(mktemp -t pzem_test.XXXXXX)"
trap 'rm -f "$bin" "$mbin" "$pbin"' EXIT
c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/pzem_test.cpp -o "$pbin"
"$pbin" | tail -2

# 6. The Info page's guard against a full LVGL pool (esp32-kiosk/src/info_mem.h)
ibin="$(mktemp -t infomem_test.XXXXXX)"
trap 'rm -f "$bin" "$mbin" "$pbin" "$ibin"' EXIT
c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/infomem_test.cpp -o "$ibin"
"$ibin" | tail -2

# 7. The network task's decisions: heap, stall, restart escalation, retry, 409 (esp32-kiosk/src/mapi_policy.h)
qbin="$(mktemp -t policy_test.XXXXXX)"
trap 'rm -f "$bin" "$mbin" "$pbin" "$ibin" "$qbin"' EXIT
c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/policy_test.cpp -o "$qbin"
"$qbin" | tail -2

# 8. Ending a cycle early (button / STOP command): planning, idempotence, an ended cycle is never resumed (esp32-kiosk/src/cycle_abort.h)
abin="$(mktemp -t cycle_abort_test.XXXXXX)"
trap 'rm -f "$bin" "$mbin" "$pbin" "$ibin" "$qbin" "$abin"' EXIT
c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/cycle_abort_test.cpp -o "$abin"
"$abin" | tail -2

# 9. The updater's decisions: version comparison, manifest fields, install verdict, TLS heap gate (esp32-kiosk/src/ota_policy.h)
obin="$(mktemp -t ota_policy_test.XXXXXX)"
trap 'rm -f "$bin" "$mbin" "$pbin" "$ibin" "$qbin" "$abin" "$obin"' EXIT
c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/ota_policy_test.cpp -o "$obin"
"$obin" | tail -2

# 3. The production firmware must stay free of demo code. (The dashboard's own demo mode, in ota-dashboard/, is a different thing and stays.)
python3 tests/production_guard.py

# washer door lock: end of cycle (esp32-kiosk/src/cycle_lock.h)
lbin="$(mktemp -t lock_test.XXXXXX)"
c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/lock_test.cpp -o "$lbin"
"$lbin"
rm -f "$lbin"

c++ -std=c++17 -Wall -o /tmp/pause_test tests/pause_test.cpp && /tmp/pause_test
