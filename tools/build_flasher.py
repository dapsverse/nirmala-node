#!/usr/bin/env python3
"""Build the firmware that the site's flasher page (/flasher/) writes, and check that it is up to date.

    python3 tools/build_flasher.py            # builds the firmwares with PlatformIO into ota-dashboard/public/flasher/ (kiosk production + demo, relay driver)
    python3 tools/build_flasher.py --check    # builds nothing: exits 1 if those files no longer match the firmware sources (CI runs this)

The page itself (index.html, app.js, ...) is in the same folder and is served by the Vercel site. Vercel has no PlatformIO,
so the built files (esp32/, esp32-demo/, promini/, build.json) are committed: rebuild and commit them after every firmware change.
The installer script and the fonts are not built here: ota-dashboard/scripts/prepare-flasher.mjs copies them from node_modules.
"""
import argparse
import datetime
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SITE = ROOT / "ota-dashboard" / "public" / "flasher"
# The two kiosk firmwares the page offers: its folder in the site folder -> (PlatformIO environment, name the installer shows).
# They are one source tree: the demo one is built with -DKIOSK_DEMO=1 (esp32-kiosk/src/variant.h).
KIOSKS = {"esp32": ("esp32-3248s035", "Nirmala kiosk"), "esp32-demo": ("esp32-3248s035-demo", "Nirmala kiosk (demo)")}
KIOSK_FILES = ["manifest.json", "bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin"]
# Texts that only the demo firmware has on its screen. The production binary must hold none of them (that is the proof it has no demo code),
# and the demo binary must hold all of them (that is the proof the flag took effect).
DEMO_ONLY = ["Demo: anggap sudah dibayar", "Demo: lompat ke selesai", "Kamu member\nNirmala?", "WASHABLE DEMO - FAKE QR", "Mode demo"]
DRIVER_BUILDS = {"8mhz": "promini_8mhz", "16mhz": "promini_16mhz"}    # by crystal; the page picks the file
KIOSK_VERSION = "esp32-kiosk/src/version.h"
DRIVER_VERSION = "promini-relay/src/main.cpp"
GENERATED = ["build.json", *KIOSKS, "promini"]                         # what this script owns inside the site folder
# Everything that ends up in the binaries: a change in any of these makes the committed files stale.
SOURCES = {"esp32-kiosk": ["platformio.ini", "src", "include", "lib"], "promini-relay": ["platformio.ini", "src"], "shared": ["."]}
SKIP = {".pio", "__pycache__", ".DS_Store"}
NEEDED = [*(f"{folder}/{name}" for folder in KIOSKS for name in KIOSK_FILES), *(f"promini/relay-{clock}.hex" for clock in DRIVER_BUILDS)]


def output(*command):
    return subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()


def find_pio():
    pio = shutil.which("pio") or Path.home() / ".platformio/penv/bin/pio"
    if not Path(pio).exists():
        sys.exit("PlatformIO not found: install it, or put `pio` on PATH.")
    return str(pio)


def firmware_version(source):
    match = re.search(r'#define\s+FW_VERSION\s+"([^"]+)"', (ROOT / source).read_text(encoding="utf-8"))
    if not match:
        sys.exit(f"No FW_VERSION in {source}")
    return match.group(1)


def repo_name():
    """owner/name of the GitHub repository, for the page's link to the source ('' if unknown)."""
    name = os.environ.get("GITHUB_REPOSITORY", "")
    if not name:
        try:
            match = re.search(r"github\.com[:/]([^/]+/[^/]+?)(?:\.git)?$", output("git", "remote", "get-url", "origin"))
        except (OSError, subprocess.CalledProcessError):
            return ""
        name = match.group(1) if match else ""
    return name


def source_hash():
    """One checksum over every firmware source file, the same on every computer (line endings do not count)."""
    files = {}
    for folder, entries in SOURCES.items():
        base = ROOT / folder
        for entry in entries:
            path = base / entry
            found = [path] if path.is_file() else (path.rglob("*") if path.is_dir() else [])
            for file in found:
                if file.is_file() and not SKIP & set(file.relative_to(base).parts):
                    files[file.relative_to(ROOT).as_posix()] = file
    digest = hashlib.sha256()
    for name in sorted(files):
        data = files[name].read_bytes().replace(b"\r\n", b"\n")
        digest.update(f"{name}\0{len(data)}\0".encode())
        digest.update(data)
    return digest.hexdigest()


def add_kiosk(site, pio, version, folder_name):
    env, name = KIOSKS[folder_name]
    extra = json.loads(output(pio, "project", "metadata", "-d", "esp32-kiosk", "-e", env, "--json-output"))[env]["extra"]
    images = [(int(image["offset"], 16), Path(image["path"])) for image in extra["flash_images"]]    # bootloader, partitions, boot_app0
    images.append((int(extra["application_offset"], 16), ROOT / "esp32-kiosk/.pio/build" / env / "firmware.bin"))
    folder = site / folder_name
    folder.mkdir()
    for _, source in images:
        shutil.copy(source, folder / source.name)
    manifest = {
        "name": name,
        "version": version,
        "new_install_prompt_erase": True,     # without this the installer erases the chip: Wi-Fi, PIN and settings
        "new_install_improv_wait_time": 0,    # the kiosk has no Improv support, so do not wait for it
        "builds": [{"chipFamily": "ESP32", "parts": [{"path": source.name, "offset": offset} for offset, source in images]}],
    }
    (folder / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def add_driver(site):
    folder = site / "promini"
    folder.mkdir()
    for clock, env in DRIVER_BUILDS.items():
        shutil.copy(ROOT / "promini-relay/.pio/build" / env / "firmware.hex", folder / f"relay-{clock}.hex")


def variant_problems(site):
    """Production holds no demo text and demo holds all of it, looked for in the binaries that are committed."""
    problems = []
    for folder, demo in (("esp32", False), ("esp32-demo", True)):
        image = site / folder / "firmware.bin"
        if not image.is_file():
            continue
        data = image.read_bytes()
        for text in DEMO_ONLY:
            if (text.encode() in data) != demo:
                shown = text.replace("\n", " ")
                problems.append(f"{folder}/firmware.bin is missing the demo text '{shown}' (was it built with -DKIOSK_DEMO=1?)" if demo
                                else f"{folder}/firmware.bin holds the demo text '{shown}': the production firmware must have no demo code")
    return problems


def build(site):
    info = {
        "kiosk": firmware_version(KIOSK_VERSION),
        "relay": firmware_version(DRIVER_VERSION),
        "sources": source_hash(),
        "built": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "repo": repo_name(),
    }
    pio = find_pio()
    kiosk_envs = [argument for env, _ in KIOSKS.values() for argument in ("-e", env)]
    subprocess.run([pio, "run", "-d", "esp32-kiosk", *kiosk_envs], cwd=ROOT, check=True)
    envs = [argument for env in DRIVER_BUILDS.values() for argument in ("-e", env)]
    subprocess.run([pio, "run", "-d", "promini-relay", *envs], cwd=ROOT, check=True)

    site.mkdir(parents=True, exist_ok=True)
    for name in GENERATED:
        target = site / name
        if target.is_dir():
            shutil.rmtree(target)
        else:
            target.unlink(missing_ok=True)
    for folder_name in KIOSKS:
        add_kiosk(site, pio, info["kiosk"], folder_name)
    add_driver(site)
    problems = variant_problems(site)
    if problems:
        sys.exit("The built firmwares are not what the page promises:\n  - " + "\n  - ".join(problems))
    (site / "build.json").write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")    # last: a build that stopped half way fails --check
    print(f"\nFlasher files ready in {site}  (kiosk {info['kiosk']} production and demo, relay driver {info['relay']}). Commit them.")
    print("Try it: cd ota-dashboard && npm run dev   then open http://localhost:3000/flasher in Chrome or Edge")


def check(site):
    problems = []
    try:
        info = json.loads((site / "build.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        info = {}
        problems.append("build.json is missing")
    if info:
        for key, source in (("kiosk", KIOSK_VERSION), ("relay", DRIVER_VERSION)):
            if info.get(key) != firmware_version(source):
                problems.append(f"{key} firmware is {firmware_version(source)} in the source but {info.get(key)} in the flasher files")
        if info.get("sources") != source_hash():
            problems.append("the firmware sources changed after the flasher files were built")
    problems += [f"{name} is missing" for name in NEEDED if not (site / name).is_file()]
    for folder in KIOSKS:
        if (site / folder / "manifest.json").is_file():
            manifest = json.loads((site / folder / "manifest.json").read_text(encoding="utf-8"))
            problems += [f"{folder}/{part['path']} is listed in the manifest but missing"
                         for build_ in manifest["builds"] for part in build_["parts"] if not (site / folder / part["path"]).is_file()]
    problems += variant_problems(site)
    if problems:
        print("The flasher's firmware files are out of date:", file=sys.stderr)
        for problem in problems:
            print(f"  - {problem}", file=sys.stderr)
        print("Rebuild them with `python3 tools/build_flasher.py` (needs PlatformIO) and commit ota-dashboard/public/flasher/.", file=sys.stderr)
        sys.exit(1)
    print(f"The flasher's firmware files match the sources (kiosk {info['kiosk']} production and demo, relay driver {info['relay']}).")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="build nothing; fail if the committed files are stale")
    parser.add_argument("--out", type=Path, default=SITE, help="folder to fill (default: ota-dashboard/public/flasher/)")
    args = parser.parse_args()
    site = args.out.resolve()
    check(site) if args.check else build(site)


if __name__ == "__main__":
    main()
