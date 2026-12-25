# Updating a kiosk over the internet: step by step

What you need: the OTA server running on the PC (`washable-ota` service and the Cloudflare tunnel, see [ota-server](../ota-server/README.md)), and the dashboard (`/login`, then `/dashboard`).
The kiosk must be on firmware 1.8.1 or newer (older ones cannot make room in memory for the download).

## 1. Tell the kiosk where the update server is (once per kiosk)

The address is `https://<your tunnel host>/ota/manifest.json` and never changes. Three ways to put it on a kiosk:

1. **The web flasher.** It fills the field "Update (OTA) manifest URL" (under *More options*) by itself with `https://fw.backend-nirmalah.web.id/fw/manifest.json` (static files of the flasher's Vercel project, see [Static release](#static-release-vercel-no-server) below), so a kiosk flashed from the site has it at once. The value is `DEFAULT_OTA_URL` in `ota-dashboard/scripts/prepare-flasher.mjs` (`public/flasher/defaults.json`, not committed). Clear the field to leave a kiosk without updates.
2. **The kiosk's web form.** Settings, "Form web (buka dari PC)", open the address on a phone or PC on the same Wi-Fi, fill "URL manifest OTA (HTTPS)", press *Simpan*.
3. **USB**: the flasher's *Send settings only*.

## 2. Check that the server sees the kiosk

Within about 5 minutes (first report 30 s after the kiosk starts) the kiosk appears in the dashboard, tab **Nodes**, with its firmware, Wi-Fi and uptime. It is *offline* after 12 minutes without a report.

## 3. Publish a release

1. Build it: `python3 tools/build_flasher.py` (see the README of `web-flasher`); the update file is `ota-dashboard/public/flasher/esp32/firmware.bin`. (After the change is on master, the same file is at `/flasher/esp32/firmware.bin` on the site.)
2. Dashboard, tab **Releases**, upload that file. The server refuses a file that is not a kiosk image, is damaged, or has no OTA client inside. The version is read from the file.
3. The version must be higher than the one on the kiosk. Kiosks never go down.

## 4. Give it to one kiosk

Tab **Nodes**: tick the kiosk, choose the release, assign. Nothing is ever sent to all kiosks at once.

## 5. The kiosk installs it by itself

It asks the server every 6 hours (first time 2 minutes after it starts). It installs only when all of these are true (kiosks on firmware older than 1.8.4 also wait for the night, 01:00 to 05:00 Western Indonesia Time):

- nobody touched the screen for 5 minutes,
- no washer or dryer cycle is running,
- there is enough free memory (it lets go of the backend connection to make room).

The screen shows "Memperbarui firmware" with a bar, then the kiosk restarts itself. If the new firmware does not report healthy within a minute, the kiosk goes back to the old one.

### Testing now, with the kiosk on a USB cable

From firmware 1.8.4 an update does not wait for the night, so a test can be done at any hour:

1. After assigning the release, restart the kiosk (Settings, restart) or power it off and on: it asks the server 2 minutes after it starts.
2. Leave the kiosk alone on its first page for 5 minutes. No cycle may be running.
3. Watch the log: `python3 tools/bench/serial_log.py --echo` (see [tools/bench](../tools/bench/README.md); it needs `pip install pyserial`, and the relay controller's wire off IO3 does not matter for reading). The lines to look for are `OTA: state=...` (1 idle, 3 update available, 4 downloading, 5 verifying), then a restart and `FW <new version> running`, then `OTA: new image marked good`.

The serial keys `o` (ask now) and `O` (skip the 5 minutes) exist only in a firmware built for the bench with `-DDEBUG_KEYS=1`; a release never has them.

## 6. Check and roll back

- Dashboard **Nodes**: the kiosk shows the new firmware version; **Activity** shows the download and the restart.
- To go back, build the old code with a **higher** version number and publish that.

## What can go wrong

| What you see | Why | What to do |
|---|---|---|
| The kiosk never appears in Nodes | No OTA URL on the kiosk, or the URL does not end in `/ota/manifest.json` (then it also sends no device ID) | Step 1; look at the kiosk's Info page |
| Appears, but "update pending" never finishes | Someone touched the screen in the last 5 minutes, a cycle is running, or (firmware older than 1.8.4) it is outside 01:00-05:00 | Wait, or restart the kiosk so it asks again |
| `OTA: waiting for memory` in the log | The backend connection holds the memory | It lets go within a minute; if it never does, report the log |
| Upload refused | Wrong file (merged image instead of the app image), or the version in the file is not higher | Use `esp32/firmware.bin` |


## Static release (Vercel, no server)

An alternative to the self-hosted server: two static files in the flasher's Vercel project, `/fw/manifest.json` and `/fw/firmware.bin`. The kiosk polls
`https://fw.backend-nirmalah.web.id/fw/manifest.json` (HTTPS, `firmware.bin` is always taken from the same folder, the address must NOT end in `/ota/manifest.json`). Keep it on the custom domain: `*.vercel.app` chains to `GlobalSign Root CA`, which is not in the firmware's CA bundle, so the kiosk refuses the certificate. The DNS record must be "DNS only" in Cloudflare.
There is no per-kiosk targeting: every kiosk that polls and is idle takes a newer version. So the files are published **by hand, after approval**.

1. `python3 tools/build_ota.py` (optionally `--min-version 1.8.0`) builds the production kiosk into `dist/ota/` (not public) and prints version, sha256 and size. It checks that the manifest matches the file, that the binary has no demo code and that the version is newer than what the flasher installs.
2. Bench-test the files on one kiosk (flash the flasher's firmware first; point the kiosk at a copy of the files, see the desk-test steps in the release notes).
3. After approval: `python3 tools/build_ota.py --publish --yes-i-am-sure` copies `dist/ota/*` to `ota-dashboard/public/fw/` (that folder is empty on purpose until now), then deploy the flasher project with the Vercel CLI.
4. To withdraw: remove `public/fw/manifest.json` and deploy again (kiosks then see 404 and keep what they run). Kiosks that already installed stay on the new version; there is no downgrade (publish a newer fix instead).

Serial log of a check (115200... see `esp32-kiosk/README.md`, "OTA memory"): lines start with `OTA:` and name the state, the latest version, the heap before the check and before the download, the SHA result and the reason of any failure.
