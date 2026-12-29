# nirmala-node

ESP32 kiosk (`esp32-kiosk/`), relay controller (`promini-relay/`), web flasher (`web-flasher/`), dashboard and static OTA files (`ota-dashboard/`), OTA server (`ota-server/`).

## State (2026-12-29)

Installed on the test set SET-7RJJ: kiosk **1.11.7** (also the published OTA version, `https://fw.backend-nirmalah.web.id/fw/manifest.json`), relay **0.5.1** on an 8 MHz Pro Mini.

Behaviour now:
- Washer: no duration anywhere. The cycle ends only when A2 (>= 0.3 V = running) was on and then stays off for 90 s (the machine can go dark briefly mid-wash). Nothing is pressed afterwards. A dead sensor leaves the cycle running until it is reset.
- Washer stop from the dashboard or kiosk presses nothing.
- Dryer: duration per program, max 45 min (the machine's own program). Timer end below 43 min presses pause, then power; from 43 min only power. A dashboard or kiosk stop presses pause, then power.
- Relays: washer power=1, play=3; dryer power=4, play=2.
- Pause/resume of a running cycle: run page button (the kiosk's admin PIN, then free for 5 min) or PAUSE/RESUME from the dashboard.
- Web form (Settings > "Isi kode (scan QR)", same Wi-Fi) takes outlet ID, set code and both device secrets.

Release and flashing:
- An OTA version must be newer than the flasher's firmware: run `tools/build_ota.py`, then `--publish --yes-i-am-sure`, and only then `tools/build_flasher.py`. The kiosk checks 2 min after boot, then every 6 h, and installs when idle and untouched for 5 min.
- Flashing the kiosk over USB fails while the Pro Mini TX (D1) wire is connected.
- Flash `promini_8mhz`: the 16 MHz build uploads fine but answers at 28800 baud (kiosk state "error").

Not verified on the real machine: pause/resume, dryer stop presses, dryer timer end, a full washer cycle finishing by itself (does the machine switch itself off?).

Open:
- A 10k pull-down on A2 is recommended, not installed.
- The CA bundle lacks GlobalSign Root CA: kiosks must use the custom OTA domain, not `vercel.app`.
- `master` of the fork matches what is installed (PRs #1-#8 merged 2026-12-29). `origin/fix/perf-div-by-zero` is not merged.

## Tests

- `node --test web-flasher/test/*.test.mjs`
- `tests/run_host_tests.sh`
