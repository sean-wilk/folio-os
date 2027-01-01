"""Build the two standalone Classic applications, never an upload target."""

import argparse
import hashlib
import io
import json
import os
import shutil
import struct
import subprocess as sp
import tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
OUT = ROOT / "out/core"
PROJECT = OUT / "project"
SDK = PROJECT / "sdk"
PIN = "4aee76c9d865acfadceb27cd3d44c725b46d9f57"
PROFILES = ("paper", "daily")
URL = "https://github.com/Free-Ink/freeink-sdk.git"
VERSION = "1.5.2-public-dev"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def install_sdk():
    if (
        (PROJECT / "sdk.pin").is_file()
        and (PROJECT / "sdk.pin").read_text().strip() == PIN
        and SDK.is_dir()
    ):
        return
    src = Path(os.environ["FREEINK_SDK"]) if "FREEINK_SDK" in os.environ else None
    if not src:
        src = OUT / "upstream"
        if not (src / ".git").exists():
            sp.run(["git", "init", "-q", src], check=True)
        sp.run(["git", "-C", src, "fetch", "--depth=1", URL, PIN], check=True)
    blob = sp.check_output(["git", "-C", src, "archive", PIN])
    SDK.mkdir()
    with tarfile.open(fileobj=io.BytesIO(blob)) as archive:
        archive.extractall(SDK, filter="data")
    (PROJECT / "sdk.pin").write_text(PIN + "\n")


def copy(src, dst):
    if not dst.exists() or dst.read_bytes() != src.read_bytes():
        shutil.copyfile(src, dst)


def write(dst, content):
    if not dst.exists() or dst.read_text() != content:
        dst.write_text(content)


def prepare():
    (OUT / "logs").mkdir(parents=True, exist_ok=True)
    dst = PROJECT / "src"
    dst.mkdir(parents=True, exist_ok=True)
    install_sdk()
    copy(HERE / "platformio.ini", PROJECT / "platformio.ini")
    copy(ROOT / "firmware/partitions.csv", PROJECT / "classic.csv")
    for f in (HERE / "src").iterdir():
        if f.is_file():
            copy(f, dst / f.name)
    for name in ["Folio.h", "FolioApps.h"]:
        copy(ROOT / "firmware" / name, dst / name)
    # One pixel grid supplies the firmware, the desktop preview and the phone mockup.
    logo = json.loads((ROOT / "src/mark.json").read_text())
    if len(logo) != 24 or any(len(row) != 24 or set(row) - {".", "#"} for row in logo):
        raise ValueError("Expected a 24 × 24 monochrome mark")
    rows = [int(row.replace(".", "0").replace("#", "1"), 2) for row in logo]
    write(
        dst / "Mark.generated.h",
        "#pragma once\n#include <cstdint>\nnamespace core {\n"
        "inline constexpr uint32_t MarkRows[24] = {"
        + ",".join(f"0x{row:06x}" for row in rows)
        + "};\n}\n",
    )
    sp.run(["node", HERE / "sleep.mjs", dst / "SleepArt.generated.h"], check=True)
    sp.run(["node", HERE / "companion-qr.mjs", dst / "CompanionQr.generated.h"], check=True)
    # Reuse the verified alternating records without linking JSON into Paper.
    files = (ROOT / "firmware/FolioFiles.h").read_text()
    split = files.index("// The two alternating records")
    records = files[split:].replace("/Folio/state", "/Folio/core")
    write(
        dst / "Records.h",
        "#pragma once\n#include <HalStorage.h>\n#include <cstddef>\n"
        "#include <type_traits>\nnamespace folio {\n" + records,
    )
    write(dst / "FolioFiles.h", files[:split] + '}\n#include "Records.h"\n')
    sp.run(
        ["node", ROOT / "firmware/scenes.mjs", OUT / "FolioScenes.generated.h"],
        check=True,
    )
    for name in ["FolioScenes.generated.h", "FolioBuiltins.generated.h"]:
        copy(OUT / name, dst / name)
    copy(
        SDK / "libs/book/FreeInkBook/test/fixtures/fonts/DejaVuSans.ttf",
        PROJECT / "folio.ttf",
    )
    notices = OUT / "notices"
    notices.mkdir(exist_ok=True)
    copy(HERE / "assets/brief.ttf", PROJECT / "brief.ttf")
    copy(HERE / "assets/OFL.txt", notices / "NotoSerif-OFL.txt")
    for n in ["LICENSE", "NOTICE"]:
        copy(SDK / n, notices / ("FreeInk-" + n))
    copy(
        SDK / "libs/book/FreeInkBook/test/fixtures/fonts/DEJAVU-LICENSE",
        notices / "DejaVu-LICENSE",
    )
    write(dst / "Build.h", f'#pragma once\n#define FOLIO_VERSION "{VERSION}"\n')


def check(profile):
    build = PROJECT / ".pio/build" / profile
    from elftools.elf.elffile import ELFFile

    # The pinned Arduino framework includes a weak default that would mark
    # pending images valid at startup. Both profiles must defer that step.
    with (build / "firmware.elf").open("rb") as f:
        symbols = ELFFile(f).get_section_by_name(".symtab")
        hook = symbols.get_symbol_by_name("verifyRollbackLater")
        assert hook and len(hook) == 1 and hook[0]["st_info"]["bind"] == "STB_GLOBAL"
        for symbol in ("esp_ota_begin", "esp_ota_write", "esp_ota_write_with_offset",
                       "esp_ota_set_boot_partition", "esp_https_ota", "esp_https_ota_begin"):
            assert not symbols.get_symbol_by_name(symbol), symbol
    data = (build / "firmware.bin").read_bytes()
    assert data[0] == 0xE9 and data[12:14] == bytes([9, 0]) and data[23] == 1
    assert hashlib.sha256(data[:-32]).digest() == data[-32:] and len(data) <= 0x7E0000
    assert data.count(b"FolioCore/") == 1
    assert f"FolioCore/{VERSION}/x4c/{profile}\0".encode() in data
    assert ((PROJECT / "brief.ttf").read_bytes() in data) == (profile == "daily")
    for marker in [
        b"folio.shelf/1",
        b"today.day.json",
        b"/v1/reader/next",
        b"/v1/reader/backup/",
        b"/v1/reader/reading",
        b"/v1/reader/progress",
        b"/v1/reader/articles",
        b"relay-books",
        b"X-Folio-Delivery: ",
        b"X-Folio-After: ",
        b"d8a8cb0b-f116-42b6-bc9b-cf1c946ce13a",
        b"/Folio/relay.json",
        b"Bird walk",
        b"Pair phone",
        b"d8a8cb0a-f116-42b6-bc9b-cf1c946ce13a",
        b"BLE t=%u event=%s value=%d",
        b"display_requested",
    ]:
        assert (marker in data) == (profile == "daily"), marker
    table = (build / "partitions.bin").read_bytes()
    assert len(table) >= 224 and table[192:194] == b"\xeb\xeb"
    for i, (addr, length, name) in enumerate(
        [
            (0x9000, 0x5000, "nvs"),
            (0xE000, 0x2000, "otadata"),
            (0x10000, 0x7E0000, "app0"),
            (0x7F0000, 0x7E0000, "app1"),
            (0xFD0000, 0x14000, "spiffs"),
            (0xFE4000, 0x1C000, "coredump"),
        ]
    ):
        assert struct.unpack_from("<II16s", table, 32 * i + 4) == (
            addr,
            length,
            name.encode().ljust(16, b"\0"),
        )
    file = OUT / f"Folio-Core-{VERSION}-X4C-{profile}.bin"
    file.write_bytes(data)
    file.with_suffix(".sha256").write_text(f"{sha(data)}  {file.name}\n")
    print(file.name, len(data), sha(data))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "target", choices=["prepare", "all", *PROFILES], nargs="?", default="all"
    )
    args = parser.parse_args()
    if not __debug__:
        raise SystemExit("Enable Python verification checks")
    prepare()
    if args.target != "prepare":
        for profile in PROFILES if args.target == "all" else [args.target]:
            log = OUT / "logs" / (profile + ".log")
            print(f"Building {profile}, see {log}", flush=True)
            with log.open("w") as f:
                sp.run(
                    ["pio", "run", "-e", profile, "-j", "6"],
                    cwd=PROJECT,
                    stdout=f,
                    stderr=sp.STDOUT,
                    check=True,
                )
            check(profile)
