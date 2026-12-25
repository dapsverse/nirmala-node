#!/usr/bin/env python3
"""Writes what the kiosk prints on its USB cable (CH340, 57600 baud) to a file, with the time of each line.
Works on Windows, macOS and Linux:  pip install pyserial

  python3 tools/bench/serial_log.py                       finds the kiosk's port by itself, writes kiosk.log, runs 3 hours
  python3 tools/bench/serial_log.py --port COM3 --out my.log --hours 8 --echo

Opening the port restarts the kiosk once (that is the board's reset line); the log then starts from its boot. Close nothing else that uses the port.
If the cable is pulled or the board is flashed, the tool waits and opens the port again by itself (a second "port opened" line).
Kept out of the log: the relay link's keep-alive frames and the drawing statistics. The kiosk never prints credentials.
"""
import argparse, sys, time

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial is missing: pip install pyserial")

USB_IDS = {(0x1A86, 0x7523): "CH340", (0x1A86, 0x55D4): "CH9102", (0x10C4, 0xEA60): "CP210x", (0x0403, 0x6001): "FTDI"}


def find_port():
    found = [p for p in list_ports.comports() if (p.vid, p.pid) in USB_IDS]
    if len(found) == 1:
        return found[0].device
    names = ", ".join(f"{p.device} ({p.description})" for p in list_ports.comports()) or "none"
    sys.exit(f"{'No' if not found else 'More than one'} USB serial adapter of the kiosk's kind found. Ports: {names}. Use --port.")


def keep(line):
    if line.startswith('{"v":1') and '"t":"hb"' in line:
        return False                                              # the kiosk's own keep-alives to the relay controller
    if line.startswith('{"v":1') and '"t":"cmd"' in line and '"op":"hello"' in line:
        return False
    return not (line.startswith("scr=") or line.startswith("   flush"))   # drawing statistics


def open_port(name):
    p = serial.Serial()
    p.port, p.baudrate, p.timeout = name, 57600, 0.2
    p.dtr = p.rts = False                                         # (opening still resets most boards once)
    p.open()
    return p


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="COM3, /dev/ttyUSB0, /dev/cu.usbserial-... (default: the one USB adapter of the kiosk's kind)")
    ap.add_argument("--out", default="kiosk.log")
    ap.add_argument("--hours", type=float, default=3)
    ap.add_argument("--echo", action="store_true", help="also print every line on the screen")
    args = ap.parse_args()
    name = args.port or find_port()
    out = open(args.out, "a", buffering=1, encoding="utf-8")

    def say(text):
        line = f"{time.strftime('%H:%M:%S')} {text}"
        print(line, file=out)
        if args.echo:
            print(line, flush=True)

    end = time.time() + args.hours * 3600
    port, buf, lost = None, b"", False
    while time.time() < end:
        if port is None:
            try:
                port = open_port(name)
                say(f"port opened: {name} (the kiosk restarted)" if not lost else f"port opened again: {name}")
                buf = b""
            except (serial.SerialException, OSError):
                time.sleep(1)
                continue
        try:
            buf += port.read(1024)
        except (serial.SerialException, OSError):
            say("port lost (cable pulled or board flashed): waiting")
            lost = True
            try:
                port.close()
            except Exception:
                pass
            port = None
            continue
        while b"\n" in buf:
            raw, _, buf = buf.partition(b"\n")
            line = raw.decode("utf-8", "replace").rstrip("\r")
            if line.strip() and keep(line):
                say(line[:240])
    say("log ended (time is up)")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
