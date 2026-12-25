#!/usr/bin/env python3
"""Bench tool for the real kiosk over USB (CH340, 57600 baud, UART0 shared with the relay link).

  kiosk_serial.py hello                       what the kiosk answers (firmware, PIN needed, Wi-Fi state, which credentials it holds)
  kiosk_serial.py provision                   send the settings from the environment (below) and commit them
  kiosk_serial.py monitor [seconds] [--frames] [--out FILE]
                                              print what the kiosk writes (the relay-link frames only with --frames)

Settings come from environment variables, never from arguments or files, and nothing here writes them anywhere:
  KIOSK_SSID, KIOSK_PASS, NM_OUTLET, NM_SET, NM_SECRET_W, NM_SECRET_D
  optional: KIOSK_PIN_NOW (the PIN the kiosk has now, default 123456), KIOSK_PIN_NEW (6 digits), KIOSK_APIURL ("" resets it to the default server)
The port is KIOSK_PORT (default /dev/ttyUSB0).
"""
import json, os, sys, time

import serial

BAUD = 57600


def crc16(data: bytes) -> int:                          # CRC-16/CCITT-FALSE, as relay_proto.h
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def frame(obj: dict) -> bytes:
    body = json.dumps(obj, separators=(",", ":")).encode()
    return body + b"*%04X\n" % crc16(body)


def parse(line: bytes):
    line = line.strip()
    if b"*" not in line or not line.startswith(b"{"):
        return None
    body, _, crc = line.rpartition(b"*")
    try:
        if int(crc, 16) != crc16(body):
            return None
        return json.loads(body)
    except ValueError:
        return None


class Kiosk:
    def __init__(self):
        self.port = serial.Serial(os.environ.get("KIOSK_PORT", "/dev/ttyUSB0"), BAUD, timeout=0.05)
        self.buf = b""
        self.last = int(time.time()) % 100000

    def lines(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            chunk = self.port.read(512)
            if chunk:
                self.buf += chunk
                while b"\n" in self.buf:
                    line, _, self.buf = self.buf.partition(b"\n")
                    yield line.rstrip(b"\r")

    def ask(self, msg: dict, tries=5, wait=1.2):
        self.last += 1
        msg = {"v": 1, "t": "cfg", "id": self.last, **msg}
        for _ in range(tries):
            self.port.write(frame(msg))
            for line in self.lines(wait):
                r = parse(line)
                if r and r.get("t") == "cfgr" and r.get("id") == self.last:
                    return r
        return None


def need(name):
    v = os.environ.get(name, "")
    if not v:
        sys.exit(f"missing environment variable {name}")
    return v


def hexof(text: str) -> str:
    return text.encode().hex()


def cmd_hello(k: Kiosk):
    r = k.ask({"op": "hello"})
    print("no answer from the kiosk" if r is None else {x: r[x] for x in ("fw", "pin", "wifi", "cred") if x in r})
    return 0 if r else 1


def cmd_provision(k: Kiosk):
    values = [("ssid", need("KIOSK_SSID")), ("pass", os.environ.get("KIOSK_PASS", "")),
              ("setcode", need("NM_SET")), ("outlet", need("NM_OUTLET")),
              ("secw", need("NM_SECRET_W")), ("secd", need("NM_SECRET_D"))]
    if "KIOSK_APIURL" in os.environ:
        values.append(("apiurl", os.environ["KIOSK_APIURL"]))
    if os.environ.get("KIOSK_PIN_NEW"):
        values.append(("pin", os.environ["KIOSK_PIN_NEW"]))
    values.append(("mid", os.environ["NM_SET"][4:11]))
    h = k.ask({"op": "hello"})
    if h is None:
        print("no answer from the kiosk (old firmware, wrong port, or the relay wire is on IO3)")
        return 1
    print("kiosk:", {x: h[x] for x in ("fw", "pin", "wifi", "cred") if x in h})
    r = k.ask({"op": "begin", "pin": os.environ.get("KIOSK_PIN_NOW", "123456")})
    if not r or not r.get("ok"):
        print("begin refused:", r)
        return 1
    for key, value in values:
        r = k.ask({"op": "set", "k": key, "x": hexof(value)})
        print(f"  set {key:8s} ->", "ok" if r and r.get("ok") else r)
        if not r or not r.get("ok"):
            return 1
    r = k.ask({"op": "commit", "n": len(values)}, tries=6, wait=2.0)
    print("commit ->", r)
    return 0 if r and r.get("ok") else 1


def cmd_monitor(k: Kiosk, seconds: float, frames: bool, out):
    start = time.time()
    for line in k.lines(seconds):
        is_frame = line.startswith(b'{"v":1') and b"*" in line
        if is_frame and not frames:
            continue
        text = f"[{time.time() - start:8.1f}] " + line.decode("utf-8", "replace")
        print(text, flush=True)
        if out:
            out.write(text + "\n")
            out.flush()
    return 0


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    k = Kiosk()
    what = argv[1]
    if what == "hello":
        return cmd_hello(k)
    if what == "provision":
        return cmd_provision(k)
    if what == "monitor":
        seconds = float(next((a for a in argv[2:] if a.replace(".", "").isdigit()), 60))
        out = open(argv[argv.index("--out") + 1], "a") if "--out" in argv else None
        return cmd_monitor(k, seconds, "--frames" in argv, out)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
