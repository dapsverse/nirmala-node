# Nirmala - ESP32 kiosk firmware

> Part of the [washable monorepo](../README.md) (this folder = `esp32-kiosk/`; the relay controller is in [`../promini-relay/`](../promini-relay/)).

Touch-screen kiosk firmware for the **ESP32-3248S035** (3.5" 320x480 ST7796 display, GT911 capacitive touch, on-board RGB LED).
Customers pick a wash or dry program, pay with **QRIS**, and watch an animated progress screen while the machine runs.
Owners configure the kiosk from the touch screen or from a PC browser, and the firmware updates itself over the internet (OTA).

The UI is in Indonesian (English selectable) and follows the Nirmala design (navy `#0A2E3E`, aqua `#5CE0D4`, warm `#FFC857`, ok green `#3BDB7F`, Fredoka + Nunito fonts), in portrait. The first page is an animated opening (a drop falls, blooms into the logo, "nirmala" is written on, then the Cuci > Bayar > Beres steps loop; the opening plays once each time the page is entered, then the page only breathes), and page changes are instant. Both live in `src/nirmala_ui.h`; the logo bitmaps and wordmark data in `src/brand.c` are generated from the logo by `python3 tools/brand/gen_brand.py` (do not edit by hand).

## The board

[CYD ESP32-3248S035](https://www.espboards.dev/esp32/cyd-esp32-3248s035/) ("Cheap Yellow Display", Sunton): ESP32-WROOM-32 (4 MB flash), 3.5" 320x480 ST7796 display, GT911 capacitive touch, on-board RGB LED, micro-SD, speaker, Micro-USB + USB-C.
Full pinout and datasheet: [espboards.dev](https://www.espboards.dev/esp32/cyd-esp32-3248s035/).

![CYD ESP32-3248S035 connectors (image: espboards.dev)](https://cdn.espboards.net/boards/cyd-esp32-3248s035/pinout-1356.png)

The kiosk uses the **P1 serial connector** (4P 1.25 mm: VIN, IO1/TX, IO3/RX, GND) to talk to the relay controller, see [Wiring](#wiring-to-the-relay-controller).

## Screenshots

Every page of the kiosk (320x480 portrait). They are rendered on a PC from the **real UI code** of `src/main.cpp` with LVGL (`tools/sim/screenshots.sh`), with sample data, so they match what the board draws; regenerate them after any UI change.

<table>
<tr><td align="center"><img src="../docs/img/screens/idle.png" width="150"><br><sub>Idle</sub></td><td align="center"><img src="../docs/img/screens/idle-running.png" width="150"><br><sub>Idle, machines running</sub></td><td align="center"><img src="../docs/img/screens/service.png" width="150"><br><sub>Choose service</sub></td><td align="center"><img src="../docs/img/screens/service-busy.png" width="150"><br><sub>Service, machines in use</sub></td><td align="center"><img src="../docs/img/screens/cycle-wash.png" width="150"><br><sub>Wash programs</sub></td></tr>
<tr><td align="center"><img src="../docs/img/screens/cycle-dry.png" width="150"><br><sub>Dry programs</sub></td><td align="center"><img src="../docs/img/screens/cycle-not-ready.png" width="150"><br><sub>Controller offline</sub></td><td align="center"><img src="../docs/img/screens/cycle-no-payment.png" width="150"><br><sub>Payment not available</sub></td><td align="center"><img src="../docs/img/screens/pay.png" width="150"><br><sub>QRIS payment</sub></td><td align="center"><img src="../docs/img/screens/success.png" width="150"><br><sub>Payment success</sub></td></tr>
<tr><td align="center"><img src="../docs/img/screens/run-wash.png" width="150"><br><sub>Washing</sub></td><td align="center"><img src="../docs/img/screens/run-dry.png" width="150"><br><sub>Drying</sub></td><td align="center"><img src="../docs/img/screens/done.png" width="150"><br><sub>Cycle done</sub></td><td align="center"><img src="../docs/img/screens/pin.png" width="150"><br><sub>Admin PIN</sub></td><td align="center"><img src="../docs/img/screens/settings.png" width="150"><br><sub>Settings</sub></td></tr>
<tr><td align="center"><img src="../docs/img/screens/wifi.png" width="150"><br><sub>Wi-Fi</sub></td><td align="center"><img src="../docs/img/screens/web.png" width="150"><br><sub>Form web (QR + address)</sub></td><td align="center"><img src="../docs/img/screens/health-ok.png" width="150"><br><sub>Relay health: healthy</sub></td><td align="center"><img src="../docs/img/screens/health-warn.png" width="150"><br><sub>Relay health: attention</sub></td><td align="center"><img src="../docs/img/screens/info.png" width="150"><br><sub>Device info (top)</sub></td></tr>
<tr><td align="center"><img src="../docs/img/screens/info-3.png" width="150"><br><sub>Device info (controller, cycles)</sub></td><td align="center"><img src="../docs/img/screens/ota.png" width="150"><br><sub>Firmware update</sub></td></tr>
</table>

### English

The same pages in English (the **EN** button on the first page):

<table>
<tr><td align="center"><img src="../docs/img/screens-en/idle.png" width="150"><br><sub>Idle</sub></td><td align="center"><img src="../docs/img/screens-en/service.png" width="150"><br><sub>Choose service</sub></td><td align="center"><img src="../docs/img/screens-en/cycle-wash.png" width="150"><br><sub>Wash programs</sub></td><td align="center"><img src="../docs/img/screens-en/pay.png" width="150"><br><sub>QRIS payment</sub></td><td align="center"><img src="../docs/img/screens-en/run-wash.png" width="150"><br><sub>Washing</sub></td></tr>
<tr><td align="center"><img src="../docs/img/screens-en/cycle-no-payment.png" width="150"><br><sub>Payment not available</sub></td><td align="center"><img src="../docs/img/screens-en/settings.png" width="150"><br><sub>Settings</sub></td><td align="center"><img src="../docs/img/screens-en/info.png" width="150"><br><sub>Device info</sub></td><td align="center"><img src="../docs/img/screens-en/health-ok.png" width="150"><br><sub>Relay health</sub></td></tr>
</table>

## Features

- **First page**: only the "Sentuh untuk mulai" button continues (touching elsewhere does nothing). The top right holds the **Wi-Fi sign** and the settings gear. The first page follows the light and dark theme like every other page.
- **Wi-Fi sign** (firmware 1.7.0): at the top right of every page, four bars for the signal strength (RSSI: -55 dBm or better 4 bars, -65 3, -75 2, weaker 1) and dim bars with a red slash when there is no connection. It updates every second.
- **Kiosk label** (1.7.0): the name at the top right of the pages is the kiosk's name from the backend (`machine.label` up to its first " - ": "Kiosk1 - Mesin Cuci" shows "Kiosk1"), kept in flash so it shows at once after a restart; "Mesin <id>" until the backend has answered once.
- **Updates over the internet** (1.8.1): the install gate no longer waits for 80 KB of free heap (the Machine API connection keeps the heap near 70 KB); when the kiosk is idle and untouched for 5 minutes it asks that connection to close, waits for 72 KB free and a 24 KB block (1.8.5; it was a 60 KB block before, see "OTA memory"), installs, and the connection comes back. The kiosk still needs an OTA URL (the flasher's "more" section) that points to a reachable `.../ota/manifest.json`.
- **Never stuck** (1.8.0): nothing animated can hang a page change any more (instant swap, no flag that must be cleared). LVGL has its own fixed 24 KB memory pool (the network cannot starve the pages and the pages cannot starve the network; the serial log prints `MEM ...` every 30 s with the heap and the pool's peak) and its failing asserts no longer halt the CPU, so an out-of-memory error reboots the kiosk in a second instead of freezing it. No network for a minute makes the kiosk begin the Wi-Fi connection again, every minute; no free heap for 20 s, or a single network call of the backend task that does not return for a minute, restarts the kiosk; the task watchdog on the main loop (20 s) was already there. A running cycle resumes after any restart.
- **Progress page** (1.7.0) names the process under the countdown: "Mencuci" / "Mengeringkan" ("Washing" / "Drying").
- **Two languages**: an **ID | EN** toggle on the first page switches the whole kiosk (all pages, the PC web form and update messages) between Indonesian and English; the choice is saved and survives updates. All texts are in one table (`src/i18n.cpp`, `tr("indonesian text")` returns the English text); to add a language, add a column there.
- **Customer flow**: Idle -> choose service (Cuci / Keringkan) -> choose program -> pay with QRIS -> payment success -> washing / drying -> cycle done. Every customer is a guest: there is no membership and nothing to sign in to (the demo firmware asks the member question).
- **Wash and dry programs** with price and duration (Hemat / Reguler / Intensif, Hangat / Standar / Kering total). The lists are runtime data (`svcOpts`, up to 4 per machine, set with `optsSet`), so the backend `GET /config` `programs` can replace the built-in defaults; the page lays out any count from 1 to 4. Tapping a program goes straight to the QRIS payment.
- **Both machines at once**: the service page shows a countdown badge on every machine that is running (or "Selesai · ambil"), the other machine can be ordered while the first one runs, and the progress page has a back arrow to the service page.
- **QRIS payment page**: the QR of the order, drawn as crisp vector modules from the QRIS payload the payment backend returns (up to 512 characters), with a 5-minute timer. The production firmware has no built-in QR and no "paid" button (the demo firmware has a sample one): the page asks the Nirmala backend for an order (`POST /payments`), shows the `qr_string` it returns, follows the order until it is paid, expired or cancelled, and leaving the page cancels it. Until the kiosk is connected to the backend (`payReady()` in `src/main.cpp`: credentials set and the program lists received), the program list says "Pembayaran belum tersedia" and a package cannot be chosen.
- **Light animations** (1.8.0): the first page has a short opening and then stands still; the progress page has one slow wave and tumbling clothes. Bubbles, foam, heat bars, sparks, confetti and the page-change "flood" were removed because they redrew the screen all the time and a kiosk that is busy drawing is slow to answer touch and the backend.
- **Admin settings** behind a 6-digit PIN: Wi-Fi, PIN, brightness, device info, factory reset, restart.
- **Settings rows** (each opens its own page): Wi-Fi, **Form web** (QR code and address), PIN, **Kesehatan relay**, relay test, brightness, factory reset, restart, **Info perangkat**.
- **PC web form** (`http://nirmala-<id>.local`) for owner, owner ID, machine ID, API URL, API key and OTA URL.
- **Automatic OTA updates** from GitHub Releases, with SHA-256 check and rollback.
- **RGB status LED** (see colour code).
- **Relay controller link** to an Arduino Pro Mini over serial JSON (4 relays: 2 wash, 2 dry, and two power meters), with an installer **Tes relay** page. See [Relay controller](#relay-controller-arduino-pro-mini).
- **Settings survive updates**: stored in NVS plus a checksummed mirror in flash.

## Process flow

```mermaid
flowchart TD
  I([Idle]) -- touch --> S[Choose service<br/>Cuci / Keringkan]
  S -- machine already running --> R
  S --> C[Choose program<br/>price, minutes]
  C -- tap a program --> Q[Pay with QRIS<br/>5 min timer]
  Q -- timeout --> I
  Q -- paid --> OK[Payment success]
  OK -- after 5 s --> J[[Start cycle job]]
  J --> R[Progress screen<br/>Mencuci / Membilas / Memeras]
  R -- timer ends --> D[Cycle done]
  D -- Lanjut keringkan --> C
  D -- Selesai --> I
  I -. gear .-> PIN[Admin PIN] --> ST[Settings<br/>Wi-Fi, PIN, brightness, info, relay test]
```

### Wash and dry run in parallel with the kiosk

A paid cycle is a **background job** (one for the wash machine, one for the dryer), independent of whatever page is on screen:

```mermaid
flowchart LR
  subgraph Engine[Job engine - 100 ms tick, runs before any UI logic]
    direction TB
    F([free]) -- payment confirmed --> RUN([running<br/>relays ON])
    RUN -- duration elapsed --> DN([finished<br/>relays OFF, LED flash])
    DN -- clothes collected or 30 min --> F
  end
  subgraph UI[Kiosk UI]
    direction TB
    U1[Idle: pill per machine<br/>'Cuci 12:30' / 'Kering selesai'] 
    U2[Service: badge on a busy card]
    U3[Progress screen = a view of the job]
  end
  RUN -.-> U1
  RUN -.-> U2
  U1 & U2 -- tap --> U3
  RUN -. blocks .-> OTA[Firmware update]
```

- While the wash runs, a customer can pay for and start drying, or the owner can open settings. Leaving the progress screen never stops a cycle.
- Tapping a busy machine's card (or its pill on the first page) opens its progress; a finished one opens "Cucian sudah bersih".
- The LED stays yellow while any job runs. OTA installs are refused while a job runs.

Pages change instantly (`showScreen()` only notes the wish; `loop()` builds the page once LVGL's callbacks are over, the old page is deleted first so two pages are never in memory together), and each screen is built on entry and deleted on exit so only the visible page animates.

## RGB status LED colour code

The LED shows what the machine is doing. Higher rows win over lower ones.

| Situation | LED |
|---|---|
| Firmware update downloading | **blue**, pulsing |
| Error (payment timeout, wrong PIN, update failed) | **red**, 3 or 2 quick flashes |
| Payment received | **green**, 3 quick flashes |
| Cycle finished | **green**, 5 quick flashes |
| Wash / dry running, Wi-Fi connected | **yellow**, solid |
| Wash / dry running, Wi-Fi lost | **yellow / red** alternating |
| Waiting for QRIS payment | **yellow**, slow blink (yellow / red alternating if Wi-Fi lost) |
| Admin pages (PIN, settings, Wi-Fi, editor) | **purple**, solid |
| Wi-Fi connecting (first 20 s after boot or after changing Wi-Fi) | **blue**, blinking |
| Wi-Fi connected and ready to process | **green**, solid |
| Wi-Fi lost and nothing running | **red**, solid |

At boot the LED shows red, green, blue once as a self-test. The LED is assumed to be on **GPIO 4 (red), 16 (green), 17 (blue), active-low**;
change `LED_R_PIN`, `LED_G_PIN`, `LED_B_PIN`, `LED_ACTIVE_LOW` and `LED_LEVEL` (brightness) at the top of the LED section in `src/main.cpp` if your board differs.

## Admin and configuration

- **Settings**: tap the gear on the first page and enter the admin PIN. The default PIN is **`123456`** (exactly 6 digits). Change it right away.
- **Wi-Fi**: scan, pick a network, type the password on the on-screen keyboard; "Lupakan" forgets the network.
- **PC web form**: while an admin page is open the kiosk serves a form on your network. Settings shows the addresses (`http://nirmala-<id>.local` and the IP).
  Login is user `admin` and the admin PIN as password; it locks for 60 s after 5 wrong logins. Fields: Pemilik, ID pemilik, ID mesin, Server API (URL), Kunci API (never shown again; empty keeps the stored key), URL manifest OTA.
  It is plain HTTP, so use it on a trusted network.
- **Info perangkat** (a row in Settings) opens its own scrolling page with cards for owner and machine (owner, owner ID, machine ID, API URL and key), network (Wi-Fi, status and signal, IP, MAC, web form address), firmware (version, update status, **date and time of the last OTA update** in WIB, build time, running partition, OTA URL), the relay controller (link, last restart reason, frame counters, relay mask), the two cycles (remaining time) and the system (uptime, free RAM, brightness). The API URL and key stay hidden until you tap "Tampilkan data sensitif" and enter the PIN (visible for 30 s).
- **Dashboard credentials** (firmware 1.4.0): the outlet ID, set code and one device secret each for the washer and the dryer, as the Nirmala dashboard hands them out (Machine API, `X-Outlet-Id`, `X-Set-Code`, and the key each machine's requests are signed with). They can only be set from the [web flasher](../web-flasher/README.md#kiosk-settings), with keys `outlet`, `setcode`, `secw`, `secd`, and the kiosk checks their shape. The secrets are never shown, printed or sent back: over USB the kiosk only says *which* of the four it holds. They are kept in NVS and in the flash mirror, are wiped by *Reset pabrik*, and nothing in this firmware signs a request with them yet.
- **Real durations only**: a program's minutes are real minutes (60 s each). The production firmware has no demo or test mode, no sample data and no hidden buttons. (The separate [demo firmware](#production-and-demo-firmware) has them, and is never put on a customer's kiosk.)
- **Brightness**, **Reset pabrik** (double-tap to confirm) and **Mulai ulang** are in Settings too.
- Idle timeouts: customer pages return to the first page after 60 s, admin pages after 3 min.

## Over-the-air updates

- The kiosk polls `manifest.json` from a GitHub release over **HTTPS** (certificate bundle embedded in `data/cert/`), about 2 minutes after boot and then every 6 hours, with back-off on failures.
- An update is installed **only** when the kiosk is on the first page, untouched for 5 minutes, with no cycle running and with enough free memory, **at any hour** (1.8.4; kiosks on 1.8.3 and older only installed between 01:00 and 05:00 WIB). An update only ever reaches a kiosk an admin assigned it to. Relays are switched off first.
- It downloads `firmware.bin` (same folder as the manifest), checks size and **SHA-256**, writes the other OTA slot and reboots.
- A new image that fails to start 3 times is **rolled back** to the previous one.
- Settings (NVS) are never touched by OTA; before each update they are written, read back and verified, and a checksummed copy lives in the SPIFFS partition (`/cfg.bak`) and is restored automatically if NVS is ever empty.
- The repository must be **public** (or the device needs a token) for the kiosks to download releases. Set the manifest URL in the web form:
  `https://github.com/<owner>/<repo>/releases/latest/download/manifest.json` (or set `OTA_DEFAULT_URL` in `src/ota.h`). Empty = updates off.
  Alternatively use the self-hosted server in [`../ota-server`](../ota-server/README.md) (with its dashboard in [`../ota-dashboard`](../ota-dashboard/README.md)): the URL is then `https://<your-tunnel-host>/ota/manifest.json`.
  **Fleet mode:** when the URL ends in `/ota/manifest.json` (the self-hosted server), the kiosk also sends `X-Device-Id` (factory MAC), `X-Machine-Id` and `X-FW-Version` headers with every OTA request and a **heartbeat** (`POST .../ota/heartbeat`, every 5 minutes, about 300 bytes of JSON: firmware, uptime, free heap, Wi-Fi RSSI, reset reason, controller link, running cycles, current screen, OTA state). The server then offers firmware only to the nodes an admin picked, and the dashboard shows each node's health. No headers or heartbeats are sent to GitHub or any other URL. Needs firmware 1.3.0+; kiosks on older firmware must be flashed once over USB to join the fleet.
- Not implemented yet: **firmware signing**. Add an ECDSA signature check before using this on machines in the field.

### OTA memory (1.8.5): what a check and a download need

**Estimate from field figures, not proved on a kiosk.** Figures: about 108 KB free before Wi-Fi; with Wi-Fi and the Machine API connection open free 58-61 KB, lowest 44.8 KB, largest block 24.5 KB; LVGL pool 32 KB (inside that heap).
A TLS 1.2 session in mbedTLS needs one block of about 17 KB for the incoming record (16 KB + header), a smaller one for the outgoing record (4-17 KB, depending on the library's build), the session and certificate-chain structures (about 8-10 KB in many small pieces) and a handshake peak of some 10-15 KB on top; the update task also gets a 12 KB stack (one 12 KB block). The download itself streams through a 1.4 KB buffer into flash, so 1.8 MB costs no memory, only time.

- Assumption 1: the Machine API connection holds about 25-30 KB (record buffers + session), as the difference between 108 KB and the 58-61 KB seen with it open suggests. Closed (`mapiSuspend` after `otaMakeRoom`), free should rise to roughly 85-90 KB and the largest block at least stays at 24.5 KB (the freed 17 KB buffer may join it).
- Needed for a session: 12 KB stack + about 30 KB session and buffers + about 12 KB handshake peak, i.e. about 55 KB free, one 17 KB block. Margin after the API connection has closed: 85-90 KB against about 55 KB: it should fit. With the API connection open (58-61 KB) it should not (2 sessions), which is why the gate must wait for it to let go.
- The old gate asked for a 60 KB largest block. That is more than what the heap offers even when quiet (it is 108 KB total before Wi-Fi with LVGL's 32 KB pool inside), so the update probably never started: it kept logging `OTA: waiting for memory`.
- 1.8.5 gate (`ota_policy.h`): free >= 72 KB **and** largest block >= 24 KB. 72 KB is above everything seen with the API connection open (61 KB), so the gate cannot open while it still holds its memory, and below the estimate for after it has let go. 24 KB is the block the API connection itself already got on the same heap (its own gate is 20 KB), above the 17 KB a TLS record needs. The check, the fleet heartbeat and the install use the same rule.
- If the real numbers differ (free stays under 72 KB after the connection closed): the log says `OTA: install waits for memory (free N, largest block M; needs ...)` every 30 s and the Info page shows `tersedia vX, menunggu memori`; lower `OTA_MIN_FREE` only with the measured figures from that line. Nothing is installed in a state that was not seen to work.
- Serial lines now: `OTA: check: start (heap free, min, blk)`, `OTA: manifest version=... -> newer, update available`, `OTA: available vX, firmware at URL`, `OTA: download: start / connected (heap ...)`, `OTA: downloaded N of N bytes`, `OTA: SHA-256 verified` or `SHA-256 MISMATCH: expected ..., got ...`, `OTA: FAILED: <reason> (heap ...)`, `OTA: <what> failed: HTTP -1 (connection refused), TLS: ...`. The `OTA: state=...` line of 1.8.4 stays.
- The update page now says what it is doing: "Menghubungkan ke server..." (0 %, before the first byte), "Mengunduh firmware...", "Memverifikasi firmware...", then the restart; on a failure the reason in red for 6 s and back to the first page.

### Static release without a server

`python3 tools/build_ota.py` writes `dist/ota/firmware.bin` + `manifest.json` (version, sha256, size, optional `min_version`, built, repo) for a plain HTTPS host; `--publish --yes-i-am-sure` copies them into `ota-dashboard/public/fw/`, which is **empty on purpose until a release is approved**. See [docs/ota-runbook.md](../docs/ota-runbook.md#static-release-vercel-no-server).

### Publishing a release

```bash
git tag v1.2.0 && git push origin v1.2.0
```

The workflow `.github/workflows/esp32-release.yml` (tags `v*`) builds this folder and attaches `firmware.bin` and `manifest.json` to the release.
Locally, from the repo root: `python3 tools/release.py 1.2.0 --min-version 1.1.0` writes both files to `dist/`.
Only `v*` tags are kiosk releases: other firmware (e.g. `relay-v*`) must never become the repository's *latest* release, or the kiosks' OTA URL would point at it (the relay controller workflow publishes with `--latest=false`).
`src/version.h` holds `FW_VERSION` (the release script and CI rewrite it).

## Production and demo firmware

The same sources build two firmwares. Which one a kiosk runs is decided when it is flashed: the [flasher page](https://nirmala-node.vercel.app/flasher) offers both under *Firmware*, and Production is ticked when the page opens.

| | Production (the default) | Demo |
|---|---|---|
| For | kiosks that customers use | showing the kiosk without a payment backend (a presentation, the bench) |
| PlatformIO environment | `esp32-3248s035`, what `pio run` builds | `esp32-3248s035-demo` (`-DKIOSK_DEMO=1`) |
| Payment page | the QR of the order from the Nirmala backend; "Pembayaran belum tersedia" while the kiosk is not connected to it | a sample QRIS that no payment app can pay, with a "Demo: anggap sudah dibayar" button |
| Program minutes | real, 60 s each | 1 second each (the "Mode demo" switch in Settings goes back to real time) |
| Progress page | no extra buttons | a "Demo: lompat ke selesai" button |
| Member question | none: every customer is a guest | "Kamu member Nirmala?", a sample phone check and the sample code `123456` |
| Relay controller | needed: nothing is sold without it ("Mesin belum siap") | optional while demo mode is on: the cycle runs on its own clock |
| Updates over the air | yes | never: an update would turn it into a production kiosk, and its heartbeat would show up in the fleet |
| Shown as | `v1.5.0` | `v1.5.0 demo` (the information page and *Info perangkat*) |
| Flash used (of 1,966,080 bytes) | 90.6 % | 93.3 % |
| Released | yes: `v*` tags, `tools/release.py` | no, only flashed from the flasher page |

How it is built: `src/variant.h` defines `KIOSK_DEMO` (0 unless the environment sets it). Everything that only the demo firmware has sits between `#if KIOSK_DEMO` and `#endif` in `main.cpp`, `i18n.cpp` and `provision.h` (the member question is a file of its own, `src/demo_membership.inc`), and the production build compiles none of it. Nothing hides behind a switch: the production binary does not hold the demo texts at all, and three checks keep it so.

- `tests/production_guard.py` (part of `tests/run_host_tests.sh`) cuts the `#if KIOSK_DEMO` parts out and fails if the rest of the firmware sources has the word demo or member.
- `python3 tools/build_flasher.py --check` (CI) looks for the demo texts inside the committed `firmware.bin` files: the production one must hold none of them, the demo one all of them.
- `bash tools/sim/screenshots.sh test` (production) and `SIM_DEMO=1 bash tools/sim/screenshots.sh test` (demo) run the logic checks of each build in the simulator. The production run also checks that no page shows demo or member text, in both languages.

To change something only the demo firmware has, edit it between the `#if KIOSK_DEMO` lines and test both builds; to add something for both, write it outside them. Test the flag only as `#if KIOSK_DEMO` or `#if !KIOSK_DEMO` (with `#else`): the guard rejects other forms.

## Build and flash

**From the browser:** the [firmware flasher](https://nirmala-node.vercel.app/flasher) installs the kiosk firmware over USB from Chrome or Edge. Unplug the controller's wire from IO3 (RX0) first, and leave *Erase device* unticked to keep the saved settings. The same page has a form for the kiosk's settings (the dashboard's outlet ID, set code and two device secrets, Wi-Fi, PIN, and under *More options* the OTA URL) and sends them over that cable after installing, so nothing has to be typed on the screen ([details](../web-flasher/README.md#kiosk-settings)). The page offers two firmwares under *Firmware*: **Production**, which is ticked when the page opens, and **Demo** ([what differs](#production-and-demo-firmware)).

**With [PlatformIO](https://platformio.org/):** run these in `esp32-kiosk/` (or use `pio run -d esp32-kiosk` from the repo root). The platform is pinned (`espressif32@6.12.0`) so every OTA build uses the same core.

```bash
pio run                        # build the production firmware
pio run -t upload              # flash it over USB
pio run -e esp32-3248s035-demo # build the demo firmware (add -t upload to flash it)
pio device monitor             # serial log, 57600 baud
```

- The partition table (`min_spiffs.csv`: two 1.9 MB OTA slots + 128 KB SPIFFS) is required for OTA. Changing from another table needs **one USB flash**; do **not** erase flash if you want to keep the saved settings.
- If upload fails at 921600 baud, the config already uses 460800.
- If the screen shows noise, lower `SPI_FREQUENCY` from 80 MHz to 40 MHz in `platformio.ini`; if colours are inverted try `TFT_INVERSION_ON`.
- If touches land in the wrong place, adjust `TOUCH_SWAP_XY`, `TOUCH_INVERT_X`, `TOUCH_INVERT_Y` in `src/main.cpp`.

## Hardware pins

| Function | Pins |
|---|---|
| Display (ST7796, SPI) | MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, backlight 27 (PWM, used for brightness and the start-up fade) |
| Touch (GT911, I2C 0x5D) | SDA 33, SCL 32, INT 21, RST 25 |
| RGB LED | R 4, G 16, B 17 (active-low) |
| Relay controller (Pro Mini serial link) | GPIO1 (TX0) -> Pro Mini D0 (RXI), GPIO3 (RX0) <- Pro Mini D1 (TXO), GND; 57600 8N1 (shared with the USB console, see below) |
| Direct relay pins (legacy) | `RELAY_WASH_PIN` / `RELAY_DRY_PIN` in `src/main.cpp`, disabled (-1); GPIO 21/25/32/33 belong to touch |

## Relay controller (Arduino Pro Mini)

The ESP32 sends JSON lines (`{...}*CRC16`) over UART0 (GPIO1/GPIO3) to an **Arduino Pro Mini** ([ATmega328P](../promini-relay/README.md), hardware UART on D0/D1) that switches 4 relays
(1-2 wash machine, 3-4 dryer) and reads two PZEM power meters over RS485. The ESP32 decides what to switch and when; the controller enforces safety (all off at boot, every `on` has a time limit,
all off if the heartbeat stops for 3 s). Full protocol: [docs/relay-protocol.md](../docs/relay-protocol.md).

### Wiring to the relay controller

![System wiring](../docs/img/wiring.svg)

| ESP32-3248S035 (P1 connector) | Arduino Pro Mini | Note |
|---|---|---|
| IO1 / TX0 | D0 (RXI) | 3.3 V, 57600 8N1 |
| IO3 / RX0 | D1 (TXO) | 3.3 V; a 5 V Pro Mini needs a [divider](../promini-relay/README.md#the-board) |
| GND | GND | common ground, required |
| VIN (5 V) | RAW | one shared 5 V supply |

GPIO1/3 are the USB console too: log text on the wire is ignored by the controller, and while uploading ESP32 firmware over USB disconnect the TX wire (or use a 1 k series resistor).
The Pro Mini pin-to-relay mapping is in the [controller README](../promini-relay/README.md). The link runs at 57600 baud (an 8 MHz AVR cannot make 115200 accurately), so the ESP32 serial monitor also uses 57600.

### Communication

```mermaid
sequenceDiagram
  participant K as ESP32 kiosk
  participant S as Pro Mini controller
  Note over S: boot: all relays OFF, silent until it hears a frame
  K->>S: cmd hello (fw, machine id)
  S-->>K: ack (fw, relays=4)
  loop every 1 s
    K->>S: hb (seq)
    S-->>K: hb (seq, relay mask, uptime)
  end
  K->>S: cmd relay on=[1,2] off=[3,4] ttl=10
  S-->>K: ack (new relay mask)
  Note over S: ttl runs out: relay switches OFF by itself, evt relay why=ttl
  K--xS: link lost (no frame for 3 s)
  Note over S: failsafe: ALL relays OFF, evt failsafe sent when the link returns
```

Frame format: `{json}*CRC16\n` (CRC-16/CCITT-FALSE), for example `{"v":1,"t":"hb","seq":42}*9ADA`. Details and error codes: [docs/relay-protocol.md](../docs/relay-protocol.md).

- **Health check**: Settings -> *Kesehatan relay* runs a check in both directions (10 pings ESP32 -> controller with round-trip time, then the controller pings the ESP32 10 times, then the controller reports its counters and last restart reason) and shows one verdict (SEHAT / PERHATIAN / GANGGUAN) plus a checklist. Protocol: [docs/relay-protocol.md](../docs/relay-protocol.md#health-check-both-directions). `tools/relay_sim.py` answers it too.
- **Status**: Settings -> *Tes relay* (6th row) shows the link state and lets the installer switch each of the 4 relays (20 s safety timer; everything off when you leave the page). It also shows voltage, current, power and energy of the washer and dryer [meters](../promini-relay/README.md#power-meters), and sets a meter's address. The Info card shows "Kontroler relay: terhubung (fw ...)".
- **Cycles press the machines' buttons** (1.8.0): every machine has a power button and a play/pause button, wired to relays that are only ever closed for one second. The kiosk alone decides which relay channel is which button (`BTN_POWER_CH` / `BTN_PLAY_CH` in `main.cpp`: washer power = relay 1 (A0), washer play/pause = relay 3 (D7), dryer power = relay 2 (A1), dryer play/pause = relay 4 (D6)), and the timing (`PULSE_S`, `POWER_TO_PLAY_MS`); the relay controller only closes the channels it is told to, for the seconds it is told. A cycle is: press power, wait 5 s, press play (the cycle clock starts here), run for the program's minutes, then (1.8.4) press play/pause, wait 3 s and press power (`PAUSE_TO_POWER_MS`); a program of 43 minutes or more (`PAUSE_BELOW_MS`; the machines' own program is 45 minutes and may already have stopped by itself, so a play/pause press could start it again) ends with the power press only. Each press is a relay `on` with `ttl` 1 s, so the controller opens the relay by itself (a hung kiosk cannot hold a button down). The start waits for the controller; the finishing presses are saved first (`offStage`, NVS keys `o0`/`o1`) and repeated until the controller takes them, never pressed twice. A running cycle survives a restart without pressing anything again, and the program list is dimmed ("Mesin belum siap") while the controller is offline. see [docs/production-readiness.md](../docs/production-readiness.md).
- **Controller firmware**: [`promini-relay/`](../promini-relay/) (PlatformIO, atmelavr, Arduino Pro Mini at 8 or 16 MHz). Relay 1-4 = `A0`, `A1`, `D7`, `D6`; what each relay is for is decided by the kiosk, closed when HIGH; RS485 on `D8`/`D9`. Build `cd promini-relay && pio run`, upload through a USB-serial adapter with `pio run -t upload` (16 MHz; `-e promini_8mhz` for an 8 MHz board). Kiosk 1.2.0 needs controller 0.3.0 or newer: flash both.
- **Tests without hardware**: `tests/run_host_tests.sh` from the repo root (controller logic, and this firmware's link code against the controller core), and `tools/relay_sim.py` (pretends to be the controller over the ESP32 USB cable).

## Power telemetry (PZEM)

While a cycle runs (job state running, step "run") the kiosk reads that machine's power meter (PZEM-014/016 behind the relay controller) and keeps running aggregates only (no per-sample arrays): samples, average W, peak W, last W/mA, Wh used. This never changes when a cycle ends (unless the optional flag below is set). Code: `src/pzem_cycle.h` (portable, tested by `tests/pzem_test.cpp`), settings: `src/pzem_config.h`.

- **Polling:** one meter question per second while a cycle runs (alternating when both machines run), one per 5 s when idle (so `cycle_started` has a recent reading; `PZEM_IDLE_POLL_MS 0` turns idle polling off). It is one short serial write; the answer is read in the normal link code. Not done while the installer's *Tes relay* or health pages are open.
- **Freshness rule:** a reading counts only if the meter answered (`live`), the kiosk received it at most `PZEM_STALE_MS` (5 s) ago, and it is at most 25 kW. Otherwise it is ignored: nothing is recorded, no decision uses it, and the event simply has no power fields. For the instant reading in `cycle_started` up to `PZEM_START_STALE_MS` (15 s) is accepted.
- **Machine API events** (`data` object, the backend stores it as jsonb):
  - `cycle_started`: `{"program_id":"quick","minutes":45,"w":2.3,"ma":18,"wh":1204}` (instant reading; `w`, `ma`, `wh` absent when no recent reading)
  - `cycle_done`: `{"minutes":45,"avg_w":412.7,"peak_w":2100.4,"end_w":3.1,"wh_used":309,"samples":2650,"run_s":2700}` (power fields absent when no sample was taken)
  - `cycle_aborted`: same fields as `cycle_done`. The firmware has no code path that aborts a cycle today, so it is never sent yet; the formatter is ready.
  - After a power cut the cycle resumes with fresh aggregates: `samples`, `wh_used`, `run_s` then cover only the time since the restart.
  - `wh_used` is the difference of the meter's own counter (whole Wh), so short cycles are coarse.
- **Serial log** (57600 baud), every 30 s per running machine:
  `PWR wash w=123.4 ma=567 avg=110.2 peak=300.0 wh=12` = current power (W), current (mA), average and peak power since the start of the cycle (W), energy used so far (Wh, whole numbers). `PWR wash no-data` = no fresh reading (meter off, link down). `PWR dry ...` for the dryer.

### End-of-cycle detection (PZEM_END_DETECT, default OFF)

Washers have no fixed length; with `-DPZEM_END_DETECT=1` the kiosk ends the washer's cycle when the meter shows the machine stopped by itself: power under `PZEM_IDLE_W` (8.0 W) for `PZEM_IDLE_MIN` (3) minutes in a row, never before `PZEM_MIN_RUN_MIN` (10) minutes of run. It then finishes exactly like the timer (done state, `cycle_done`, relays off, buttons), except that only the power button is pressed (the machine has stopped, a play/pause press could start it again), and logs `PWR wash idle-end`. The program timer stays the hard upper limit; any stale or missing reading restarts the count, so a meter fault falls back to the timer silently. `-DPZEM_END_DETECT_DRYER=1` extends it to the dryer (dryers are timer based; off by default).

**Do not enable it before the real currents are measured** with the `PWR` lines (idle, fill, wash, drain, spin, soak/wait phases). A washer may draw under 8 W for minutes between phases, and ending the cycle then would cut a paid wash short. Add the flags to `build_flags` in `platformio.ini` and adjust `PZEM_IDLE_W`, `PZEM_IDLE_MIN`, `PZEM_MIN_RUN_MIN` from the measurements.

## Serial debug keys (57600 baud)

**Compiled out by default** (add `-DDEBUG_KEYS=1` to `build_flags` for bench work and remove it before a release); the production build ignores them (noise or a device on the UART must never be able to switch relays or skip the OTA gate). Because the serial port is shared with the relay link, a debug key is a **line starting with `#`** (type `#h` and press Enter; send a newline). Plain keys are ignored.

`0`-`9` jump to a screen (0 idle, 1 service, 2 cycle, 3 pay, 4 success, 5 run, 6 done, 7 PIN, 8 settings, 9 Wi-Fi),
`w` / `d` run a wash / dry cycle,
`e` / `p` text / PIN editor, `o` force an OTA check, `O` skip the OTA install gate,
`t` relay test page, `r` toggle relay 1 (10 s), `x` all relays off.
The log also prints refresh rates and LED state changes.

## Project layout

```
esp32-kiosk/
  platformio.ini      board, pinned platform, LVGL / TFT_eSPI flags, partition table
  src/main.cpp        UI, flows, settings, web form, LED
  src/ota.cpp/.h      OTA check, download, verification, rollback guard
  src/relay_link.cpp  serial JSON link to the relay controller
  src/version.h       FW_VERSION (rewritten by tools/release.py / the release workflow)
  src/variant.h       KIOSK_DEMO: 0 = production, 1 = demo firmware (see Production and demo firmware)
  src/demo_membership.inc  the demo firmware's member question; the production build does not include it
  src/fonts/          Fredoka + Nunito (OFL) as LVGL fonts
  data/cert/          CA certificate bundle embedded for HTTPS
../shared/relay_proto/  protocol helpers shared with the controller firmware (added with -I in platformio.ini)
../docs/relay-protocol.md  the protocol
../tools/release.py    builds firmware.bin + manifest.json
../tools/relay_sim.py   pretends to be the relay controller on a serial port (for testing)
```

Libraries: LVGL 8.3, TFT_eSPI. Fonts: Fredoka and Nunito (SIL Open Font License).

## Known limitations

- **Machine API client (firmware 1.6.0).** `src/machine_api.cpp` (portable core, tested on the PC against a fake backend by `tests/mapi_test.cpp`) and `src/mapi_esp32.cpp` (the device side: one HTTPS connection with the CA bundle, one task on core 0) cover the signing, `heartbeat`, `config`, `commands` (short poll, 3 s), `ack`, `events` and `payments`. The programs of both machines come from the backend (up to 5 each); a paid order and a cashier start both arrive as a `START` command that the kiosk acknowledges (`started`, then `done`). A command is never run twice (the last ids are kept in flash), a paid one waits for the relay controller instead of being refused, and a refusal says why. Not built yet: `LOCK`/`UNLOCK`/`STOP`/`REBOOT`/`ROTATE_SECRET`, `pin/start`, the door sensor, and the Machine API firmware check (the kiosk keeps using its own OTA server). Leave the *API URL* setting empty: the kiosk then uses the production backend. See [the integration plan](../docs/nirmala-integration-plan.md).
- Still placeholders until the backend sends the real ones: the wash and dry phase tables, the contact on the About page (`CONTACT_*`, or `-D` flags) and the factory admin PIN `123456`.
- OTA images are not signed yet.
- The production firmware uses about 93% of a 1.9 MB OTA slot (1,832,965 of 1,966,080 bytes in 1.6.0, 1,781,741 in 1.5.0 before the client), so keep an eye on size when adding features. The TLS session needs a large block of memory next to the screen's: the kiosk keeps the connection closed while the update check (which also uses TLS) runs, and logs the free heap with every connection.

## Animation performance

Measured on the board (frames per second of the UI, before -> after): idle 16 -> 41, service 23 -> 58, pay 21 -> 44, success 22 -> 40, washing 17 -> 36, drying 22 -> 48, done 25 -> 45.
The display transfer was never the bottleneck (DMA); the CPU time in LVGL's software renderer was. What changed:

- LVGL's hot drawing code runs from **IRAM** (`LV_ATTRIBUTE_FAST_MEM=IRAM_ATTR`) and the flash runs in **QIO** mode (`platformio.ini`).
- The display flush keeps the SPI transaction open and overlaps the DMA transfer with rendering of the next strip.
- **Waves** are drawn by one custom draw callback (a two-harmonic sine surface, only a thin crest band is redrawn) instead of a row of moving circles.
- Bubbles, foam and heat bars skip updates when their integer position did not change and change their opacity in 16 steps instead of every frame, because every style change or move invalidates areas and costs a full object-tree walk.
- Render strips are 40 lines (DMA heap) instead of 24.

The log prints `frames/s`, render time per frame (`handler`) and the DMA wait every 2 s. `tools/sim/screenshots.sh bench` renders the same screens on a PC (relative profiling with `sample`/`perf`).
Layout check: `tools/sim/screenshots.sh` renders every page in **both languages** (`docs/img/screens/` and `docs/img/screens-en/`) and runs a **layout linter** over each (in English it also flags leftover Indonesian words) (text crossing a card edge, text beyond the screen, truncated or overlapping text, text covered by another object) and prints `LINT total: 0` when clean.

## Info page hang (kiosk froze when opening "Info perangkat", task watchdog reset)

Serial symptom: `nvs_get_str ... lastver NOT_FOUND` twice, then ~20 s of silence, then `task_wdt ... loopTask`. Most likely cause (**a deduction from the code and the simulator, not proved on a device**): LVGL's memory pool (`LV_MEM_SIZE`, 24 KB) was already almost used up by the Info page at 1.8.4, and the three "Koneksi BE" rows pushed it over. LVGL is built without malloc/NULL asserts, so a failed allocation is silent and the next write misbehaves. Measured with `-DMEMPROBE` (tools/sim/memprobe.h, 64-bit pointers): Info page 31.5 KB at 331fbae, 34.1 KB now (peak 35.0 KB); the device is about 75 % of that. Mutex/PZEM/relay paths were read and are not the cause: the lock is only held for short copies, and the hang is after the BE rows were already written.

Changes (1.8.4 + fix): pool 32 KB; the Info page stops adding rows when the largest free block is below 1 KB and stops updating texts below 384 B (`info_mem.h`, tests/infomem_test.cpp); serial lines `INFO: build start` / `INFO: build done in N ms, R rows (LVGL pool ...)`. If the hang comes back, the last `INFO:` line tells where it stopped. Check `INFO: build done` on a real kiosk: "peak" should stay well below the pool size.


## Robustness of the payment path (kiosk restarted itself while the QR was being made)

Field log (SET-7RJJ, fw 1.8.4): `payment created: pending` -> `a network call (3 ...) has not returned for a minute, restarting` -> `ssl_client (-76)` -> reset reason 3. The backend had answered
`POST /payments` 201 in 2 s and `GET /payments/<id>` 200 in 10 ms; then nothing for ~60 s; after the reboot `POST /payments` gave 409.

What was found, and what is proven:

| # | Finding | Evidence | Status |
|---|---------|----------|--------|
| 1 | The stall guard could fire without any stall. `OpMark` stamped `millis() \| 1` on core 0; `mapiStalledMs()` computed `millis() - stamp` on core 1. When the stamp is one millisecond ahead of the reader's clock the unsigned difference is ~4.29e9 and exceeds the 60 s limit: `restarting`. | mapi_esp32.cpp (old lines 56-60, 168-171); main.cpp guardTick; the receive path stamps a new call every 250 ms slice, so the window is hit regularly while a payment is polled | PROVEN by analysis + host test (`policy_test`: stamp 1 ms ahead). NOT proven to be the single cause of the field restart (see 2) |
| 2 | A truly hung call (60 s, BE silent) is not explained by the code: the socket is non-blocking (ssl_client.cpp:77), `recv` loops are bounded by `waitMs`, `-76` (NET_RECV_FAILED) is turned into `stop()` + `-1` by WiFiClientSecure::available(). | framework 3.20017 sources read | SUSPECTED only: possible causes left are a blocking lwip/mbedtls call under low heap, or the worker preempted. Cannot be reproduced without the hardware, so the firmware now survives it (item 3) instead of preventing it |
| 3 | One hung call restarted the whole kiosk, also mid-payment or mid-cycle. | main.cpp guardTick (old) | PROVEN. Fixed: only the network task is replaced (mapiRestartWorker); full restart needs 5 useless replacements in a row, no cycle, no payment, 10 min uptime (mapi_policy.h) |
| 4 | `MAPI_MIN_FREE_HEAP = 60000`: with Wi-Fi up the idle heap is 58-61 KB, so whenever the kept connection was closed the client answered "low memory" at random and the payment failed. | field MEM lines (free 58-61 KB), mapi_esp32.cpp | PROVEN by the numbers. Now free >= 46 KB and largest block >= 20 KB (a TLS session was seen at a minimum of 44.8 KB free) |
| 5 | A kept-alive TLS connection that died while idle made the first request fail (no retry), reported as "offline" / payment failed. | machine_api.cpp call() | PROVEN by code, reproduced in the host test. Fixed: a failure on a REUSED connection within 3 s is repeated once on a new connection (requests are idempotent: client_ref, event_id) |
| 6 | After a restart the pending payment is lost on the kiosk but stays pending on the backend: `POST /payments` -> 409 MACHINE_RESERVED until it expires (payment_timeout_s, default 300 s). | washable-be-verify src/payment/service.ts:49 (a pending payment of the machine -> MACHINE_RESERVED; the idempotency lookup is by client_ref only) | PROVEN. Fixed on the kiosk: the id of the waiting payment is saved in NVS (mapi/payid) and cancelled at boot, and on 409 the screen offers "Coba lagi". Backend recommendation below |
| 7 | The pay page froze visually while the QR was made and failed after 3.5 s with a text and no way to retry. | main.cpp payTick | PROVEN. Spinner + "Membuat kode QR...", failure "Gagal, coba lagi" + "Coba lagi" button, page waits 45 s |

Changes: `mapi_policy.h` (pure decisions, host tested), `mapi_esp32.cpp` (signed stall time, worker replacement, heap decision, NVS strings), `machine_api.cpp` (retry on fresh connection, timeouts 8 s connect / 10 s reply,
409 recovery, stale payment cancel at boot, payment step logs), `main.cpp` (guardTick, pay page), `sys_reason.h` (restart reason in NVS, namespaces created at boot), `ota.cpp` / `relay_link.cpp` (log spam).

### Serial log lines added

`BOOT: previous restart reason=<text> (esp reset N: name)`, `PAY: POST /machine/v1/payments -> 201 in 2070 ms (heap free .., blk ..)`, `PAY: create finished: HTTP .. after .. ms`, `PAY: QR drawn in .. ms (heap ..)`,
`API: connected to .. in .. ms (heap ..)`, `API: not opening TLS: low memory (free .., largest block ..)`, `API: network task replaced (n in a row)`, `PAY: payment .. left behind by a restart: cancel answered HTTP ..`.

### Audit of the rest of the firmware (read-only findings are marked)

| Area | Finding | Status / action |
|------|---------|-----------------|
| `mp::lock` uses `portMAX_DELAY` (mapi_esp32.cpp) | Every critical section is a few copies; the worker never holds it across a network call (checked all `Lock` scopes in machine_api.cpp). The replacement code refuses to delete the task if it is the mutex holder. | OK, no change |
| `delay()` in loop path | main.cpp:476 LED self-test (setup only), 996-1000 pulse (10-60 ms), loop() `delay(<=5)`. No unbounded wait. | OK |
| `while` loops | ota.cpp:202 download loop (own task, bounded by the HTTP timeout), relay_link.cpp:235 drains the UART (bounded by the 1 KB buffer). | OK |
| loopTask watchdog | `esp_task_wdt_reset()` every loop(); lv_timer_handler of the Info page was fixed in 55a3303. No path longer than WDT_SECONDS (20 s) found. | OK (DUGAAN for untested long LVGL redraws) |
| Restarts | every call site of `ESP.restart`; all now go through `sysRestart(reason)`. Memory guard no longer restarts within 200 s during a cycle/payment. | Fixed |
| NVS spam | `Preferences nvs_open failed: NOT_FOUND` (read-only open of a namespace never written) and `nvs_get_str len fail: lastver NOT_FOUND` once per second on the Info page. | PROVEN, fixed: namespaces created at boot, keys tested with `isKey` first |
| Relay `nack crc` + `hello` | The hello is repeated every 2 s while the Pro Mini boots, one log line each. | Log throttled to once per 10 s; the cause (slow Pro Mini start) is not a kiosk bug, DUGAAN that the first frames collide with the controller's boot noise |
| Arduino `String` | Used on web-page / config / NVS paths (main.cpp 251-292, 656, 720, 803), not in the payment or polling path. Heap churn is limited to the settings web page. | Left (risk low); DUGAAN for fragmentation from the settings page |
| Large stack | workerTask stack 12 KB (JSON, 6 KB reply buffer and token array are static). loopTask default 8 KB; no big local arrays found in guardTick/payTick. | OK |
| Heap | The LVGL pool (32 KB, static) costs 8 KB of heap compared to 24 KB. Measured peak is 10 KB on normal pages, the Info page is the big one (see the Info section). | Kept at 32 KB; reducing the Info page and going back to 24 KB would free 8 KB, to be decided after measuring `INFO: build done` on the device |
| QR render | `lv_qrcode_update` takes its work memory from LVGL's pool (not the heap) and runs in the UI task; it does not touch the TLS heap. | OK; timing is now logged (`PAY: QR drawn in .. ms`) |

### To test on hardware (nothing here was run on a kiosk)

1. A payment on a kiosk with Wi-Fi: watch `PAY:` lines, heap free/blk before and after the connection.
2. Pull the router's WAN while the QR shows: the page keeps counting, no restart; reconnect: it is seen as paid.
3. Make the POST fail (block the BE): spinner, then "Gagal, coba lagi", the button creates a new order.
4. Reboot (reset button) while the QR is shown: boot log shows `BOOT: previous restart reason=none recorded`, then `PAY: ... cancelling it`, and a new payment works at once.
5. Cut idle Wi-Fi for > 5 min then pay (stale kept connection): `the kept connection was dead` then success.
6. Soak for hours: look for `network task replaced` (each one is a hang that used to restart the kiosk) and the heap lines.

### Backend recommendation for the 409 (not changed here)

`createPayment` throws 409 MACHINE_RESERVED when ANY pending payment exists for the machine, even one this same kiosk created before it restarted (new client_ref). Options, best first:
(a) when the machine already has a pending payment, replace it: cancel the old one and create the new one in the same transaction (the kiosk is one customer at a time); (b) return the existing pending payment (with its qr_string) when program_id matches;
(c) add `GET /machine/v1/payments/current` so the kiosk can cancel by itself after a restart (this firmware keeps the id itself, so (c) is only needed for kiosks that lost their NVS). The 409 body already carries `error.code`; the kiosk reads it.
