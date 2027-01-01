#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Development USB installer for one XTEINK X4 Classic layout. Never select a port automatically."""
import argparse
import contextlib
import hashlib
import importlib.metadata
import json
import os
from pathlib import Path
import re
import stat
import shutil
import subprocess
import struct
import sys
import zlib

FLASH = 0x1000000
START, LIMIT = 0x10000, 0x7F0000
SLOT = LIMIT - START
SECTOR = 4096
# The esptool stub pads uncompressed transfers to its block size. Preserve the full tail.
BLOCK = 16384
TABLE = "601dfe32ceb78f9bf441fdec3047291a65bce575f41396d8555ca446f173ebef"
VERSION = b"1.5.5-public-dev"
HEX = re.compile("[0-9a-f]{64}")


class Stop(Exception):
    pass


def require(ok, reason):
    if not ok:
        raise Stop(reason)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def valid_size(data):
    require(len(data) == FLASH, "Expected a full 16 MiB read.")
    return data


def load(path, limit):
    require(stat.S_ISREG(path.lstat().st_mode), "Use regular files only.")
    flags = os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_BINARY", 0)
    with os.fdopen(os.open(path, flags | getattr(os, "O_NONBLOCK", 0)), "rb") as f:
        details = os.fstat(f.fileno())
        require(stat.S_ISREG(details.st_mode) and 0 < details.st_size <= limit, "Invalid file type or length.")
        data = f.read(limit + 1)
        require(len(data) == details.st_size, "File changed during read.")
        return data


def save(path, data):
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0)
    with os.fdopen(os.open(path, flags, 0o600), "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    if os.name == "posix":
        fd = os.open(path.parent, os.O_RDONLY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)
    require(load(path, len(data)) == data, "The saved file did not verify.")


def save_json(path, value):
    save(path, (json.dumps(value, sort_keys=True) + "\n").encode())


def get_json(path):
    obj = json.loads(load(path, 2048))
    require(isinstance(obj, dict), "Invalid recovery record.")
    return obj


def app_size(data):
    require(32 <= len(data) <= SLOT and data[0] == 0xE9 and 0 < data[1] <= 16
            and data[12:14] == b"\x09\0" and data[23] == 1, "Unsupported ESP32-S3 application header.")
    i, checksum = 24, 0xEF
    for index in range(data[1]):
        require(i + 8 <= len(data), "Missing image segment.")
        size = struct.unpack_from("<I", data, i + 4)[0]
        i += 8
        require(size % 4 == 0 and i + size <= len(data), "Invalid image segment.")
        if not index:
            require(size >= 256 and data[i:i+4] == b"\x32\x54\xcd\xab", "Missing ESP application descriptor.")
        for byte in data[i:i+size]:
            checksum ^= byte
        i += size
    end = (i | 15) + 1
    require(end + 32 <= len(data) and not any(data[i:end-1]) and data[end-1] == checksum,
            "Invalid image checksum.")
    require(hashlib.sha256(data[:end]).digest() == data[end:end+32], "Invalid embedded image digest.")
    return end + 32


def profile(data, expected):
    require(HEX.fullmatch(expected) and sha(data) == expected, "Image SHA-256 mismatch.")
    require(app_size(data) == len(data) and data.count(b"FolioCore/") == 1, "Expected one app-only Folio image.")
    for name in ("daily", "paper"):
        if b"FolioCore/" + VERSION + b"/x4c/" + name.encode() + b"\0" in data[32:]:
            return name
    raise Stop("Expected a matching X4 Classic public development build.")


def layout(data):
    valid_size(data)
    require(data[0] == 0xE9 and data[12:14] == b"\x09\0", "Unknown bootloader.")
    require(sha(data[0x8000:0x8C00]) == TABLE, "Different partition table.")
    require(data[LIMIT:LIMIT+4] == b"XTSF", "The expected XTSF factory resource is absent.")
    seqs = []
    for offset in (0xE000, 0xF000):
        sector = data[offset:offset + SECTOR]
        if sector == b"\xff" * SECTOR:
            continue
        seq, state, crc = struct.unpack_from("<I20xII", sector)
        require(0 < seq < 0xFFFFFFFF and state in (2, 0xFFFFFFFF)
                and crc == zlib.crc32(sector[:4], 0xFFFFFFFF), "Unrecognised or unsafe OTA record.")
        seqs.append(seq)
    # No factory app in this exact table. Empty OTA sectors default to app0.
    require(not seqs or (max(seqs) - 1) % 2 == 0, "This reader selects a different boot slot.")


def read_backup(directory):
    require(stat.S_ISDIR(directory.lstat().st_mode), "Use a private local directory.")
    meta = get_json(directory / "manifest.json")
    data = valid_size(load(directory / "flash.bin", FLASH))
    require(meta.get("format") == "folio.usb/1" and meta.get("sha256") == sha(data)
            and HEX.fullmatch(str(meta.get("device", ""))), "Backup manifest mismatch.")
    layout(data)
    app_size(data[START:LIMIT])
    return meta, data


def check_port(port):
    require(re.fullmatch(r"(?:/dev/(?:cu\.|tty\.)usb(?:modem|serial)[\w.-]+|/dev/tty(?:USB|ACM)\d+|COM[1-9]\d*)", port),
            "Specify one local USB serial port, for example /dev/cu.usbmodem101, /dev/ttyACM0 or COM3.")


def chip(rom):
    require(rom.CHIP_NAME == "ESP32-S3" and not rom.secure_download_mode, "Wrong chip or protected download mode.")
    info = rom.get_security_info(cache=False)
    require(info["chip_id"] == 9 and info["flags"] & 0x3F == 0 and info["flash_crypt_cnt"] == 0
            and not rom.get_secure_boot_enabled() and not rom.get_flash_encryption_enabled(),
            "Unsupported security settings.")
    require(rom.get_psram_cap() == 1, "Expected 8 MiB embedded PSRAM.")
    mac = bytes(rom.read_mac())
    require(len(mac) == 6 and mac not in (bytes(6), b"\xff"*6), "Device identity unavailable.")
    return sha(b"folio.usb/1\0" + mac)


@contextlib.contextmanager
def device(port):
    check_port(port)
    require(importlib.metadata.version("esptool") == "5.7.0", "Install esptool==5.7.0 in a fresh virtual environment.")
    import esptool
    with esptool.detect_chip(port=port, baud=115200, connect_mode="no-reset", connect_attempts=2) as rom:
        identity = chip(rom)
        esp = esptool.run_stub(rom)
        require(esp.IS_STUB and esp.FLASH_WRITE_SIZE == BLOCK, "Unexpected USB stub transfer size.")
        # A disconnected port must never be reopened mid-write without another identity check.
        esp.WRITE_FLASH_ATTEMPTS = 1
        esptool.attach_flash(esp)
        require(esptool.detect_flash_size(esp) == "16MB", "Expected 16 MiB flash.")

        def read():
            return valid_size(esptool.read_flash(esp, 0, FLASH, no_progress=True))

        def write(payload):
            require(0 < len(payload) <= SLOT and len(payload) % BLOCK == 0, "Unsafe write size.")
            esptool.write_flash(esp, [(START, payload)], flash_size="keep", flash_mode="keep",
                                 flash_freq="keep", no_compress=True)
        yield identity, read, write


def capture(directory, identity, read):
    directory.mkdir(mode=0o700, exist_ok=False)
    print("Keep the cable still. Reading the full flash twice.")
    data = read()
    require(data == read(), "Reads differ. Do not install. Check USB and take a new backup.")
    save(directory / "flash.bin", data)
    save_json(directory / "manifest.json", {"format": "folio.usb/1", "device": identity, "sha256": sha(data)})
    result = read_backup(directory)
    print("Verified both reads and saved the backup. Keep this folder private.")
    print("Flash SHA-256", sha(data))
    return result


def recovery(directory, meta, original, current):
    plan = get_json(directory / "install.json")
    size = plan.get("bytes")
    require(plan.get("backup") == meta["sha256"] and plan.get("device") == meta["device"]
            and type(size) is int and 0 < size <= SLOT and size % BLOCK == 0
            and HEX.fullmatch(str(plan.get("installed", ""))), "Invalid install record.")
    end = START + size
    require(current[:0x9000] == original[:0x9000] and current[end:0xFD0000] == original[end:0xFD0000],
            "Boot, table, app tail or factory resource differs. Seek board-specific recovery help.")
    require(current[START:end] != original[START:end], "Original application is already present.")
    if sha(current[START:end]) != plan["installed"]:
        try:
            app_size(current[START:LIMIT])
        except Stop:
            print("The application looks interrupted. Restore will replace the recorded app span.")
        else:
            raise Stop("A different valid application is present. Refusing to replace it.")
    return original[START:end]


def change(args):
    directory = args.backup
    fresh = args.action == "install" and args.fresh
    if fresh:
        require(not directory.exists(), "Use a fresh backup directory.")
    else:
        meta, original = read_backup(directory)
    if args.action == "install":
        data = load(args.image, SLOT)
        name = profile(data, args.sha256)
        end = START + ((len(data) + BLOCK - 1) // BLOCK) * BLOCK
        print("Selected X4 Classic", name, VERSION.decode())
    with device(args.port) as (identity, read, write):
        if fresh:
            meta, original = capture(directory, identity, read)
            current = original
        else:
            require(identity == meta["device"], "Backup belongs to another device.")
            current = read()
        layout(current)
        if args.action == "install":
            payload = data + original[START+len(data):end]
            require(payload != original[START:end], "This image is already installed.")
            require(current == original, "Flash differs from backup. Take a new backup in a new directory.")
        else:
            payload = recovery(directory, meta, original, current)
        word = args.action.upper() + " X4 CLASSIC"
        print("Confirm the model from its label. Pro and original X4 are incompatible.")
        print("Replacing app0 can leave the device unable to start. Keep your backup for USB recovery.")
        require(input("Type " + word + " to continue > ") == word, "Cancelled before writing.")
        if args.action == "install":
            save_json(directory / "install.json", {"backup": meta["sha256"], "device": identity,
                      "bytes": len(payload), "installed": sha(payload)})
        expected = current[:START] + payload + current[START+len(payload):]
        print("Writing app0. Keep power and USB connected through full readback.")
        write(payload)
        require(read() == expected, "Verification failed. Stay in download mode and follow USB recovery.")
    print("Full readback verified. Tap Reset once to restart.")


def source(args):
    # Only run inside a trusted extracted source archive. Nothing is installed globally.
    here = Path(__file__).resolve()
    root = here.parent
    require((root / "core/build.py").is_file() and (root / "package-lock.json").is_file(),
            "Run the bundled utility from a fresh, trusted Folio source archive.")
    check_port(args.port)
    directory = args.backup.absolute()
    require(not directory.exists() and directory.parent.is_dir(), "Use a fresh backup directory under an existing parent.")
    require(not directory.resolve().is_relative_to(root), "Keep the backup outside the source tree.")
    require(sys.version_info[:2] == (3, 12), "Use Python 3.12 with venv support.")
    npm = shutil.which("npm")
    require(npm and shutil.which("node") and shutil.which("git"), "Install Git and Node.js 22 including npm.")
    venv = root / ".venv"
    require(not venv.is_symlink() and not (root / "node_modules").is_symlink(), "Extract to a fresh directory.")
    py = venv / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    env = dict(os.environ)
    env["PATH"] = str(py.parent) + os.pathsep + env["PATH"]
    env["VIRTUAL_ENV"] = str(venv)
    env.pop("PYTHONHOME", None)
    env.pop("PYTHONPATH", None)

    def run(*cmd):
        subprocess.run(cmd, cwd=root, env=env, check=True)

    print("Preparing the build tools and downloading dependencies. USB remains closed during the build.", flush=True)
    if not venv.exists():
        run(sys.executable, "-m", "venv", venv)
    require(py.is_file() and (venv / "pyvenv.cfg").is_file(), "Expected a Python virtual environment.")
    run(py, "-m", "pip", "install", "--disable-pip-version-check",
        "pioarduino==6.1.19", "pyelftools==0.33", "esptool==5.7.0")
    run(npm, "ci", "--ignore-scripts", "--no-fund", "--no-audit")
    run(py, "core/build.py", args.profile)
    image = root / "out/core" / f"Folio-Core-{VERSION.decode()}-X4C-{args.profile}.bin"
    digest = load(image.with_suffix(".sha256"), 256).decode().split()[0]
    require(profile(load(image, SLOT), digest) == args.profile, "Wrong build profile.")
    print("Build verified. Keep the Classic in USB download mode.", flush=True)
    run(py, here, "install", "--fresh", "--backup", directory, "--port", args.port,
        "--image", image, "--sha256", digest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    choices = parser.add_subparsers(dest="action", required=True)
    for action in ("source", "backup", "check", "install", "restore"):
        cmd = choices.add_parser(action)
        cmd.add_argument("--backup", type=Path, required=True, help="Private directory, must be new for backup")
        if action != "check":
            cmd.add_argument("--port", required=True, help="USB download port")
        if action == "source":
            cmd.add_argument("--profile", required=True, choices=("daily", "paper"))
        if action == "install":
            cmd.add_argument("--fresh", action="store_true", help="Create a fresh verified backup in the same USB session")
            cmd.add_argument("--image", type=Path, required=True)
            cmd.add_argument("--sha256", required=True, help="Trusted lowercase SHA-256 for that application")
    args = parser.parse_args()
    if args.action == "check":
        meta, _ = read_backup(args.backup)
        print("Backup and layout check passed. Flash SHA-256", meta["sha256"])
    elif args.action == "backup":
        require(not args.backup.exists(), "Use a fresh backup directory.")
        with device(args.port) as (identity, read, _):
            capture(args.backup, identity, read)
    elif args.action == "source":
        source(args)
    else:
        change(args)


if __name__ == "__main__":
    try:
        main()
    except (Exception, KeyboardInterrupt) as problem:
        print("Stopped.", problem or "Interrupted.", file=sys.stderr)
        print("If writing began, keep the backup and follow the USB recovery instructions.", file=sys.stderr)
        sys.exit(1)

