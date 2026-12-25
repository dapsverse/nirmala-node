#!/usr/bin/env python3
"""Build the kiosk firmware for over-the-air updates and write what a kiosk's updater reads, WITHOUT publishing it.

    python3 tools/build_ota.py                       # builds the production kiosk -> dist/ota/firmware.bin + dist/ota/manifest.json
    python3 tools/build_ota.py --min-version 1.8.0   # the same, manifest also holds min_version (the oldest firmware allowed to update straight to this one)
    python3 tools/build_ota.py --publish --yes-i-am-sure
                                                     # builds nothing: checks dist/ota again and COPIES it to ota-dashboard/public/fw/

The kiosk polls https://nirmala-node-flasher.vercel.app/fw/manifest.json (the address the flasher fills in) and takes firmware.bin from the same folder.
ota-dashboard/public/fw/ is intentionally EMPTY until a release is approved: copying into it is what publishes, and the site is then deployed by hand
(Vercel CLI, flasher project). dist/ is not committed.

Checks before it says OK: the build is the production one (no demo text in the binary), the manifest's sha256 and size are those of the written file,
the version is newer than the firmware the flasher currently installs (ota-dashboard/public/flasher/build.json) and the image looks like an ESP32 app image.
manifest.json: {"version", "sha256", "size", "min_version" (only with --min-version), "built", "repo"}. The kiosk reads version, sha256, size, min_version.
Never name the address .../ota/manifest.json: the kiosk takes that for the fleet server (heartbeats).
"""
import argparse
import datetime
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_flasher as bf    # the same version / repository / demo-text helpers as the flasher build

ROOT = bf.ROOT
OUT = ROOT / "dist" / "ota"
PUBLIC = ROOT / "ota-dashboard" / "public" / "fw"
FLASHER_BUILD = ROOT / "ota-dashboard" / "public" / "flasher" / "build.json"
ENV = bf.KIOSKS["esp32"][0]                      # production kiosk (the demo one never updates itself)
IMAGE = ROOT / "esp32-kiosk" / ".pio" / "build" / ENV / "firmware.bin"
MIN_BYTES = 100000                               # the kiosk refuses a smaller 'size' (ota_policy.h OTA_MIN_IMAGE_BYTES)
FILES = ["firmware.bin", "manifest.json"]


def find_pio():
    for candidate in (shutil.which("pio"), Path.home() / ".pio-venv/bin/pio", Path.home() / ".platformio/penv/bin/pio"):
        if candidate and Path(candidate).exists():
            return str(candidate)
    sys.exit("PlatformIO not found: put `pio` on PATH or install it in ~/.pio-venv")


def version_tuple(text):
    match = re.fullmatch(r"v?(\d+)\.(\d+)(?:\.(\d+))?", text.strip())
    return tuple(int(part or 0) for part in match.groups()) if match else None


def sha256_of(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def problems_in(folder):
    """Everything that must hold for the files in folder; the list is empty when they are fit to be published."""
    problems = []
    manifest_path, image = folder / "manifest.json", folder / "firmware.bin"
    if not manifest_path.is_file() or not image.is_file():
        return [f"{folder} must hold manifest.json and firmware.bin"]
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    data = image.read_bytes()
    source = bf.firmware_version(bf.KIOSK_VERSION)
    if manifest.get("version") != source:
        problems.append(f"manifest version {manifest.get('version')} is not the source's FW_VERSION {source}: build again")
    if manifest.get("sha256") != hashlib.sha256(data).hexdigest():
        problems.append("manifest sha256 does not match firmware.bin")
    if manifest.get("size") != len(data):
        problems.append(f"manifest size {manifest.get('size')} does not match firmware.bin ({len(data)} bytes)")
    if len(data) < MIN_BYTES:
        problems.append(f"firmware.bin is {len(data)} bytes: the kiosk refuses anything under {MIN_BYTES}")
    if data[:1] != b"\xe9":
        problems.append("firmware.bin does not start with the ESP32 image magic 0xE9 (is it an app image?)")
    if not re.fullmatch(r"[0-9a-f]{64}", str(manifest.get("sha256", ""))):
        problems.append("manifest sha256 is not 64 hex digits")
    for text in bf.DEMO_ONLY:
        if text.encode() in data:
            problems.append("firmware.bin holds demo text '%s': production only" % text.replace("\n", " "))
    if manifest.get("min_version") and (not version_tuple(manifest["min_version"]) or version_tuple(manifest["min_version"]) > version_tuple(manifest.get("version", "0.0"))):
        problems.append("min_version must be a version and not newer than version")
    if FLASHER_BUILD.is_file():
        installed = json.loads(FLASHER_BUILD.read_text(encoding="utf-8")).get("kiosk", "")
        if version_tuple(installed) and not (version_tuple(manifest.get("version", "0")) or (0,)) > version_tuple(installed):
            problems.append(f"version {manifest.get('version')} is not newer than {installed}, the firmware the flasher installs: a kiosk would never take it")
    return problems


def build(min_version):
    version = bf.firmware_version(bf.KIOSK_VERSION)
    if not version_tuple(version):
        sys.exit(f"FW_VERSION {version!r} is not a version")
    if min_version and not version_tuple(min_version):
        sys.exit(f"--min-version {min_version!r} is not a version")
    pio = find_pio()
    subprocess.run([pio, "run", "-d", "esp32-kiosk", "-e", ENV], cwd=ROOT, check=True)      # production: no -DKIOSK_DEMO
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    shutil.copy(IMAGE, OUT / "firmware.bin")
    data = (OUT / "firmware.bin").read_bytes()
    manifest = {"version": version, "sha256": hashlib.sha256(data).hexdigest(), "size": len(data)}
    if min_version:
        manifest["min_version"] = min_version
    manifest["built"] = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    manifest["repo"] = bf.repo_name()
    (OUT / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    problems = problems_in(OUT)
    if problems:
        sys.exit("NOT fit to publish:\n  - " + "\n  - ".join(problems))
    summary(manifest)
    print(f"\nWritten to {OUT} (NOT published: ota-dashboard/public/fw/ is untouched).")
    print("To publish after approval:  python3 tools/build_ota.py --publish --yes-i-am-sure   then deploy the flasher project by hand.")


def summary(manifest):
    print("\n=== OTA files OK ===")
    print(f"version : {manifest['version']}" + (f"   (min_version {manifest['min_version']})" if manifest.get("min_version") else ""))
    print(f"sha256  : {manifest['sha256']}")
    print(f"size    : {manifest['size']} bytes")
    print(f"built   : {manifest.get('built', '?')}   repo: {manifest.get('repo') or '?'}")
    print("check   : sha256 and size match firmware.bin, production build (no demo text), version newer than the flasher's firmware")


def publish():
    problems = problems_in(OUT)
    if problems:
        sys.exit("Refusing to publish:\n  - " + "\n  - ".join(problems))
    PUBLIC.mkdir(parents=True, exist_ok=True)
    for name in FILES:
        shutil.copy(OUT / name, PUBLIC / name)
    summary(json.loads((PUBLIC / "manifest.json").read_text(encoding="utf-8")))
    print(f"\nCopied to {PUBLIC}. Nothing is live until the flasher project is deployed (Vercel CLI). The URL will be https://nirmala-node-flasher.vercel.app/fw/manifest.json")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--min-version", default="", help="oldest firmware allowed to update straight to this one (manifest min_version)")
    parser.add_argument("--publish", action="store_true", help="builds nothing: copy dist/ota/* into ota-dashboard/public/fw/ (needs --yes-i-am-sure)")
    parser.add_argument("--yes-i-am-sure", action="store_true", help="required by --publish")
    args = parser.parse_args()
    if args.publish:
        if not args.yes_i_am_sure:
            sys.exit("--publish makes the release available to every kiosk that polls the address: add --yes-i-am-sure only after approval.")
        publish()
    else:
        if args.yes_i_am_sure:
            sys.exit("--yes-i-am-sure only goes with --publish")
        build(args.min_version)


if __name__ == "__main__":
    main()
