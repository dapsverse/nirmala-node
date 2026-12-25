# Nirmala node - flasher and relay tester

A static page that writes both boards over USB from the browser, and [tests the relays](#test-the-relays): **<https://nirmala-node.vercel.app/flasher>**.
It needs Chrome or Edge on a computer (Web Serial). There is no server of your own to run and no login, and nothing is uploaded from your computer. It can also put the [kiosk's settings](#kiosk-settings) on the board, so they need not be typed on its screen.
It is the `/flasher` page of the [Nirmala node website](../ota-dashboard/README.md), part of the [monorepo](../README.md). Its files are in [`ota-dashboard/public/flasher/`](../ota-dashboard/public/flasher/); this folder keeps only the page's tests and this README.

| Board | How the page writes it |
|---|---|
| Kiosk, ESP32-3248S035 | [ESP Web Tools](https://esphome.github.io/esp-web-tools/): bootloader, partition table, `boot_app0` and the firmware at `0x1000`, `0x8000`, `0xe000`, `0x10000`. The settings area (`0x9000`-`0xDFFF`) is only touched if *Erase device* is ticked. Two firmwares to choose from: [production or demo](#kiosk-firmware-production-or-demo). |
| Relay controller, Pro Mini (8 or 16 MHz) | `avr-flash.js` talks to the serial bootloader (57600, then 38400 and 115200 baud), checks the chip is an ATmega328P, writes, reads everything back, then asks the firmware for its version. |

## Kiosk firmware: production or demo

The kiosk card asks which firmware to install, under *Firmware*:

- **Production** (ticked when the page opens, and the one for any kiosk that customers use): no demo features and no member question; payments stay unavailable until the kiosk has its connection to the Nirmala backend.
- **Demo**, for showing the kiosk without a backend: a sample QRIS with a "mark as paid" button, 1 second = 1 minute, a "skip to finish" button and the member question with a sample code. It never updates itself over the air. Choosing it shows a warning, the install button says *demo* and the version badge reads *firmware 1.5.0 · demo*.

Both come from the same kiosk sources ([how they differ](../esp32-kiosk/README.md#production-and-demo-firmware)), and each has its own manifest: `esp32/manifest.json` and `esp32-demo/manifest.json`. The page only changes the installer's `manifest` before it opens; the settings form, *Send settings only* and the relay driver are the same for both. The relay driver has one firmware: it never had demo code.

## Kiosk settings

The kiosk card has a short form for what is hard to type on the touch screen, so nobody has to:

- **From the Nirmala dashboard**: the *Set Code*, the *Outlet ID* and the two *device secrets* (washer, "Cuci", and dryer, "Kering") that the dashboard shows when a set is created. They are the kiosk's identity in the [Machine API](https://backend-nirmalah.web.id/api/docs/openapi.json): the set code and outlet go into the `X-Set-Code` and `X-Outlet-Id` headers, and each machine signs its requests with its own secret.
  **Copy the whole credentials box and paste it into any of the four fields**: the page sorts the values out by what they look like and by the words *Cuci* / *Kering*, and says what it filled in. A single value is an ordinary paste.
- **Wi-Fi**: network name and password.
- **Kiosk admin PIN**: 6 digits; a new kiosk uses `123456`. It opens Settings on the kiosk's screen and its PC web form.
- **More options** (closed until opened, or until something in it is wrong): the update (OTA) manifest URL. The page fills it in by itself with the flasher project's static manifest, `https://nirmala-node-flasher.vercel.app/fw/manifest.json` (`DEFAULT_OTA_URL` in `ota-dashboard/scripts/prepare-flasher.mjs`, which writes `public/flasher/defaults.json` at build time, it is not committed; `FLASHER_OTA_URL=<https address>` overrides it, `FLASHER_OTA_URL=none` leaves the field empty). It deliberately does not end in `/ota/manifest.json` (that would make the kiosk a fleet node that sends heartbeats). Nothing is served at `/fw/` until a release is published with `tools/build_ota.py --publish`, so a kiosk flashed here checks, gets "manifest HTTP 404" and stays as it is. Clear the field to leave updates off. How an update then goes: [docs/ota-runbook.md](../docs/ota-runbook.md).

The kiosk still takes more over this cable (owner, API URL and key, language, theme, brightness: see `RULES` in [esp32-kiosk/src/provision.h](../esp32-kiosk/src/provision.h)), but the page does not ask for them: the Machine API replaces the old owner ID and API key, and the rest is quick to set on the kiosk itself.

- Fill it in, press **Install**, and close the installer window when it says *Installation complete*: the page then sends the settings over the same USB cable. **Send settings only** does that without installing (kiosk firmware 1.4.0 or newer; an older kiosk refuses the credentials, so press **Install** first).
- An empty field keeps what the kiosk has. With a Wi-Fi name, the password is always sent (empty for an open network).
- The page tidies what was copied (spaces, line breaks, upper or lower case) and checks each value before anything is installed: a set code like `SET-7KQ2`, an outlet that is a UUID, secrets of 64 hexadecimal characters, and two different secrets. The kiosk checks them again.
- The kiosk is named after its set: with `SET-7KQ2` its machine ID is `7KQ2`, so its screen says *Mesin 7KQ2* and its web form is `nirmala-7kq2.local`. The machine ID also labels the kiosk in the fleet dashboard.
- After saving, the page asks the kiosk once more and reports whether it joined the Wi-Fi, which of the four credentials it holds (it never gives a value back, only a yes or no for each) and whether it still has the factory PIN.
- A kiosk with its own admin PIN takes changes only with that PIN: the field *Current admin PIN* appears when it is needed; 5 wrong tries lock this for a minute. Forgotten PIN: install with *Erase device* ticked.
- The values stay in your browser and go straight to the board. They are not stored, not uploaded and never part of the published firmware. On the kiosk they sit in its flash like the Wi-Fi password, unencrypted (see [production readiness](../docs/production-readiness.md)).
- The kiosk applies all of them together or none, with the same limits as its PC web form.

Protocol: `cfg` frames on the kiosk's serial port ([esp32-kiosk/src/provision.h](../esp32-kiosk/src/provision.h), page side `provision.js`). `test/provision.test.mjs` runs both against each other, with made-up credentials of the right shape.

## Choose the relay driver's board

Before *Flash relay driver* can be pressed, choose the board's **frequency** (marked on its crystal) and **voltage** (usually printed on the back).

- The frequency picks the firmware, `promini/relay-8mhz.hex` or `relay-16mhz.hex`. If it was wrong, the page finds the driver at the other speed, changes the setting and asks you to flash again.
- The voltage changes only what the page tells you to connect: the adapter's voltage, and for a 5 V board the [two resistors](../promini-relay/README.md#the-board) that protect the kiosk.

## Test the relays

The relay driver's card has a tester: press **Connect tester**, then press a relay to close it and again to open it.
It uses the same adapter wires as flashing (kiosk wire off RXI), and the relay board needs its own 5 V supply; if that supply also powers the Pro Mini, leave the adapter's 3V3 wire off.
The relays are real, so keep the machines switched off unless you mean to run them.

The page talks to the firmware the way the kiosk does ([relay protocol](../docs/relay-protocol.md)), so the driver stays in charge:

- a lit tile is what the driver reports, not only what was pressed;
- a relay closed here opens by itself after 60 s;
- **All off** and **Disconnect tester** open everything, and if the page is closed or the cable comes out the driver opens everything within 3 s.

Connecting restarts the board, which also opens all relays. Flashing is blocked while the tester is connected.

## Where it is published

The page is served by the Vercel site (Root Directory `ota-dashboard`) at `/flasher`, from the files in `ota-dashboard/public/flasher/`.
The top bar is the one every page of the site has (the logo, which is the link home, then Flasher, Admin, a light / dark button and an ID / EN switch), and the dashboard's Device tab links back here.
The page is in Bahasa Indonesia or English, whichever the visitor chose (the same choice as on the rest of the site, kept in the browser). The USB modules (`avr-flash.js`, `relay-tester.js`, `provision.js`) raise their messages in English, and their tests check those words; `ota-dashboard/public/flasher/messages.js` gives each of them an Indonesian version for the screen, and `test/messages.test.mjs` fails if a new message has none.

Vercel has no PlatformIO, so the firmware the page writes is **built on your computer and committed**:

```bash
python3 tools/build_flasher.py        # from the repo root, needs PlatformIO: builds the kiosk (production and demo) and the relay driver into ota-dashboard/public/flasher/
git add ota-dashboard/public/flasher && git commit
```

Do this after every change under `esp32-kiosk/`, `promini-relay/` or `shared/`; pushing to `master` then redeploys the site.
CI runs `python3 tools/build_flasher.py --check`, which builds nothing and fails when the committed files are older than the sources (it compares a checksum of the sources and the firmware versions), so a stale flasher cannot be merged. It also looks inside the two kiosk binaries: the demo texts must be in the demo one and in none of the production one.
The page shows both firmware versions and a short build id, which is the start of that checksum.
The page is public, so anyone with the link can download the firmware; do not build secrets into it.

The old GitHub Pages address (`https://dviviantoro.github.io/nirmala-node/`) is only a redirect to `/flasher` now: `.github/pages-redirect/`, published by `.github/workflows/pages-redirect.yml`.

## Try it on your computer

```bash
cd ota-dashboard && npm install && npm run dev    # then open http://localhost:3000/flasher in Chrome or Edge
```

`localhost` counts as a secure context, so Web Serial works there. `npm run dev` also copies ESP Web Tools and the fonts into `public/` (see [Files](#files)).

## Tests

```bash
node --test web-flasher/test/*.test.mjs    # from the repo root, no hardware (the relay tester's tests need a C++ compiler)
```

The uploader is tested against a fake bootloader; the relay tester against the controller's own logic (`promini-relay/src`) compiled for your computer, and the kiosk settings against the kiosk's own protocol code (`esp32-kiosk/src/provision.h`). `test/firmware-choice.test.mjs` ties the Production / Demo choice to the files: both manifests, their images, their names, and the demo texts in the right binary only.

## If flashing fails

| Symptom | Check |
|---|---|
| No serial port in the list | Use a data cable (not charge-only); install the driver of your USB chip (CH340, CP210x or FTDI). Close serial monitors. |
| *No bootloader answered* | TXO to the adapter's RX and RXI to its TX, GND connected, the kiosk wire off RXI. Without a DTR wire, press reset when the page asks. A controller stuck after a [watchdog reset](../promini-relay/README.md#watchdog) needs its power removed first. |
| *This board runs at ... MHz* | The other frequency was chosen. The page has corrected the setting: press Flash again. |
| Written, but *the driver does not answer* | It was silent at both speeds. Unplug the adapter, plug it in again and flash once more; check that nothing else is wired to D0 or D1. |

## Files

```
ota-dashboard/public/flasher/
  index.html, flasher.css   the page, in the kiosk's colours (every link in it is absolute, /flasher/..., because it is served at /flasher)
  app.js                    page logic
  avr-flash.js              Pro Mini uploader (STK500v1 over Web Serial), no page code
  relay-tester.js           switches the relays over the same port, no page code
  provision.js              sends the kiosk settings after installing, no page code
  package.json              only tells Node these are ES modules (the tests import them)
  esp32/, esp32-demo/, promini/, build.json   the firmware (kiosk production, kiosk demo, relay driver), built by tools/build_flasher.py and committed
  vendor/esp-web-tools/     the USB installer, copied from npm at build time, not committed
ota-dashboard/public/fonts/ Fredoka and Nunito, copied from npm at build time, not committed
web-flasher/test/           node --test
tools/build_flasher.py      builds and checks the firmware files
```

ESP Web Tools and the fonts are npm packages pinned in `ota-dashboard/package.json` and `package-lock.json` (npm checks their checksums).
`ota-dashboard/scripts/prepare-flasher.mjs` copies them into `public/` every time Next starts (`npm run dev`, `npm run build`, Vercel's build), so nothing of them is committed or goes stale.
To update one, change its version in `package.json` and run `npm install`.
