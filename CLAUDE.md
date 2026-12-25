# nirmala-node

ESP32 kiosk (`esp32-kiosk/`), relay controller (`promini-relay/`), web flasher (`web-flasher/`), dashboard and static OTA files (`ota-dashboard/`), OTA server (`ota-server/`).

## State (2026-12-25)

- OTA 1.8.5 -> 1.8.6 proven on a real kiosk from `https://fw.backend-nirmalah.web.id/fw/manifest.json` (Cloudflare CNAME, DNS only, to the Vercel flasher project).
- Bug found: `nirmala-node-flasher.vercel.app` fails TLS on the kiosk, because `GlobalSign Root CA` is missing from `esp32-kiosk/data/cert/x509_crt_bundle.bin`.
- Fixed: the flasher now fills in the custom domain by default. The flasher project still has to be deployed by hand for it to take effect.
- Kiosk 1.9.0 + relay 0.5.0: washer cycle ends when the A2 sensor (>= 0.3 V = running) was on and then stays off for 10 s. Published for OTA; the Pro Mini must be flashed over USB; not yet tried on a real machine.
- Kiosk 1.10.0 (not published for OTA): the web form (Settings > "Isi kode (scan QR)", same Wi-Fi) also takes outlet ID, set code and both device secrets; validated like USB, never shown back. Not yet tried on a device.
- The relay board on the test machine is an 8 MHz Pro Mini: flash `promini_8mhz` (the 16 MHz build uploads fine but answers at 28800 baud, so the kiosk shows state "error").
- Kiosk 1.10.1 + relay 0.5.1: button relays fixed (power = 1 washer / 2 dryer, play = 3 / 4); heartbeat reply carries A2 in mV. A2 verified on the machine (running = 1, off = 0). Add a 10k pull-down on A2.
- Kiosk 1.11.0: pause/resume of a running cycle (button on the run page, admin PIN, not asked again for 5 min; or PAUSE/RESUME from the dashboard). Clock and A2 end detection are frozen while paused. Not yet tried on the machine.
- Kiosk 1.11.1: a washer cycle ends only on the A2 sensor, no longer on the timer (dryer unchanged). A dead sensor leaves the cycle running until it is reset.
- Kiosk 1.11.2: the washer has no duration anywhere (no countdown, no minutes); dashboard and backend have no washer cap or duration fields.
- Kiosk 1.11.3: the washer counts as finished only after A2 is off for 90 s (it can go dark briefly mid-wash), and no power press follows.
- Relays (kiosk 1.11.6): washer power=1, play=3; dryer power=4, play=2.
- Kiosk 1.11.7: stopping a dryer cycle (dashboard reset or kiosk) presses pause then power; a washer stop presses nothing. Dryer duration is per program, max 45 min; the timer end presses pause then power.
- Open: the CA bundle is unchanged. Kiosks already set to the `vercel.app` URL must have it changed (web form or "Send settings only").

## Tests

- `node --test web-flasher/test/*.test.mjs`
- `tests/run_host_tests.sh`
