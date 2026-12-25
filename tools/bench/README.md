# tools/bench: watching and talking to a real kiosk over USB

These need Python 3 and `pip install pyserial`. They work on Windows, macOS and Linux. The kiosk's USB chip is a CH340 (VID 1A86); Windows and macOS usually have its driver, Linux needs the `ch341` module.

| Tool | What it does |
|---|---|
| `serial_log.py` | writes everything the kiosk prints to a file, with times. Finds the port by itself. `python3 tools/bench/serial_log.py --echo` |
| `kiosk_serial.py` | `hello` (firmware, whether a PIN is needed, Wi-Fi), `provision` (send the settings from environment variables), `monitor` |

Things to know:
- **Opening the port restarts the kiosk** (the board's reset line). Open it once and keep it open: the log tool does.
- **The relay controller's wire on IO3 shares this cable's receive line.** Reading the log works with it plugged in; flashing and `kiosk_serial.py provision` need it unplugged (esptool says "chip stopped responding" otherwise). Plug it back afterwards, or the machines will not start.
- **Flashing:** this board's DTR does not reach IO0, so hold BOOT, tap RST, release BOOT when the flasher asks. The usual way is the web flasher at `/flasher` of the site.
- The kiosk never prints the Set Code, the Outlet ID, the secrets or the Wi-Fi password. Do not put them in a file or a commit anyway.
