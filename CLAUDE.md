# nirmala-node

ESP32 kiosk (`esp32-kiosk/`), relay controller (`promini-relay/`), web flasher (`web-flasher/`), dashboard and static OTA files (`ota-dashboard/`), OTA server (`ota-server/`).

## State (2026-12-25)

- OTA 1.8.5 -> 1.8.6 proven on a real kiosk from `https://fw.backend-nirmalah.web.id/fw/manifest.json` (Cloudflare CNAME, DNS only, to the Vercel flasher project).
- Bug found: `nirmala-node-flasher.vercel.app` fails TLS on the kiosk, because `GlobalSign Root CA` is missing from `esp32-kiosk/data/cert/x509_crt_bundle.bin`.
- Fixed: the flasher now fills in the custom domain by default. The flasher project still has to be deployed by hand for it to take effect.
- Open: the CA bundle is unchanged. Kiosks already set to the `vercel.app` URL must have it changed (web form or "Send settings only").

## Tests

- `node --test web-flasher/test/*.test.mjs`
- `tests/run_host_tests.sh`
