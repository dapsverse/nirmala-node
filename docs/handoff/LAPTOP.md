# Handoff: testing the kiosk's update over the internet from a laptop with USB

The first Claude session ran on a PC that could no longer reach the kiosk's USB cable. This file lets a **new Claude Code session on the laptop** (the one the kiosk is plugged into) watch the kiosk's log and run the test. A session cannot be moved; this repo and this file are the handoff.

## What the user does once, on the laptop

1. `git clone https://github.com/dviviantoro/nirmala-node.git` (sign in with the same GitHub account if it asks), `cd nirmala-node`, open Claude Code there.
2. `pip install pyserial`. For the update file in step 5 also `pip install platformio` (the first build downloads about 1 GB).
3. Plug the kiosk's USB cable in. Chrome or Edge is needed for the web flasher.
4. Paste the prompt below into the new session.

## Prompt for the laptop session

> You continue work from another Claude session. This is the repo of Nirmala node: an ESP32 laundry kiosk (firmware in `esp32-kiosk/`), an Arduino Pro Mini relay controller (`promini-relay/`), a web flasher and OTA dashboard (`ota-dashboard/`) and an OTA server (`ota-server/`). Read `docs/handoff/LAPTOP.md`, the newest bullets ("Kiosk 1.8.x") of `docs/handoff/HANDOFF.md`, and `docs/ota-runbook.md` first.
>
> The user's kiosk is plugged into this laptop by USB. Your job: watch its log with `python3 tools/bench/serial_log.py --echo --out kiosk.log` (run it in the background, only ONE program may hold the port) and help the user test, step by step, **updating the kiosk over the internet**, and the new end of a cycle (pause, then power).
>
> Rules (the user set them): ask every decision with the AskUserQuestion tool; never commit, push or merge without asking first; the user writes non-native English, so keep messages short and plain; never write a password, secret, Set Code, Outlet ID or Wi-Fi password into any file, commit or log, and never ask the user to paste the dashboard admin password (they log in themselves in the browser); stop only programs you started.
>
> Facts: the kiosk now runs 1.8.3 or 1.8.4 (see the first lines of the log: `FW <version> running`). From 1.8.4 on, updates install at any hour; 1.8.3 and older install only between 01:00 and 05:00 Jakarta time, and there is no way to force them (the serial keys exist only in bench builds). So the kiosk must be flashed with 1.8.4 or newer first. Update address: `https://washable-fleet-server.qistinovasi.com/ota/manifest.json` (the web flasher at `/flasher` of the site now fills it in by itself). Opening the serial port restarts the kiosk once; the relay controller's wire on IO3 must be unplugged only while flashing and plugged back after (see `tools/bench/README.md`).
>
> Steps:
> 1. Start the log and say which firmware the kiosk runs. If it is older than 1.8.4, have the user flash 1.8.4 from the website (stop the log first: the flasher needs the port; BOOT held, RST tapped, BOOT released), keep the Update address field filled, then restart the log.
> 2. Check in the log: `API: connected`, the relay controller `fw 0.4.1`, and `OTA: state=1` (idle) with the update address. Ask the user to open the dashboard (`/dashboard`, tab Nodes) and confirm the kiosk appears.
> 3. Make the update file with a HIGHER version: bump `FW_VERSION` in `esp32-kiosk/src/version.h` (1.8.5), `cd esp32-kiosk && pio run -e esp32-3248s035`; the file is `.pio/build/esp32-3248s035/firmware.bin`. Do not commit it; revert the version change afterwards (`git checkout esp32-kiosk/src/version.h`).
> 4. The user uploads that file in the dashboard (Releases) and assigns it to the kiosk (Nodes). Restart the kiosk so it asks again, and leave its first page alone for 5 minutes with no cycle running.
> 5. Watch: `OTA: state=3` (available), `4` (downloading), `5` (verifying), a restart, `FW 1.8.5 running`, `OTA: new image marked good`. Report plainly what happened, with the log lines. If it fails, report the exact `msg=` and do not retry in a loop.
> 6. Ask the user to run one short washer or dryer cycle (under 43 minutes) and check the log: `RELAY press` lines for power then play at the start, and at the end `JOB ... finished`, `JOB ... paused` (play/pause press), 3 seconds later `JOB ... powered off`.

## Where things are

- Update steps, what can go wrong: `docs/ota-runbook.md`.
- Log tool and USB facts: `tools/bench/README.md`.
- The log lines of the update: `OTA: state=N latest=... msg=...` (0 off, 1 idle, 2 checking, 3 available, 4 downloading, 5 verifying, 6 error), `OTA: new image marked good`, `OTA: rolling back to the previous image`.
