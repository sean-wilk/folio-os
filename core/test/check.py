"""Compile the actual core and pinned SDK against a private test card."""

import hashlib
import os
import json
import struct
import subprocess as sp
import sys
import tempfile
import zlib
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build import HERE, OUT, PROFILES, PROJECT, SDK, prepare


def png(raw):
    # Export a portrait 1-bit PNG from the SDK's native 800 x 480 framebuffer.
    def chunk(kind, data):
        return (
            struct.pack(">I", len(data))
            + kind
            + data
            + struct.pack(">I", zlib.crc32(kind + data))
        )

    b = raw.read_bytes()
    assert len(b) == 48000
    result = bytearray()
    for y in range(800):
        result.append(0)
        for x in range(0, 480, 8):
            result.append(
                sum(
                    ((b[(479 - x - i) * 100 + y // 8] >> (7 - y % 8)) & 1) << (7 - i)
                    for i in range(8)
                )
            )
    raw.with_suffix(".png").write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", 480, 800, 1, 0, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(bytes(result)))
        + chunk(b"IEND", b"")
    )


def run():
    prepare()
    book = SDK / "libs/book/FreeInkBook"
    font = SDK / "libs/font/FreeInkFont"
    aj = PROJECT / ".pio/libdeps/daily/ArduinoJson/src"
    if not aj.exists():
        sp.run(["pio", "pkg", "install", "-e", "daily"], cwd=PROJECT, check=True)
    host = OUT / "host"
    host.mkdir(exist_ok=True)
    inc = [book / "include", font / "include", font / "third_party/stb"]
    inc.extend(
        book / "third_party" / d
        for d in ["expat", "miniz", "libunibreak", "pngle", "tjpgd", "stb"]
    )
    flags = [
        "-O1",
        "-g",
        "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all",
    ] + ["-I" + str(i) for i in inc]
    objs = []
    sources = list(book.glob("src/**/*.cpp")) + [font / "src/TtfFont.cpp"]
    sources.extend(
        book / "src/vendor" / (n + ".c")
        for n in [
            "miniz_impl",
            "expat_xmlparse",
            "expat_xmlrole",
            "expat_xmltok",
            "unibreak_impl",
            "pngle_impl",
            "tjpgd_impl",
        ]
    )
    for f in sources:
        obj = host / (f.stem + ".o")
        if f.suffix == ".c":
            compiler = ["cc", "-std=c99"]
        else:
            compiler = ["c++", "-std=c++20"]
        sp.run([*compiler, *flags, "-c", f, "-o", obj], check=True)
        objs.append(obj)
    # Exercise the actual portrait renderer and QR quiet zone with a disposable
    # public fingerprint. The ESP-only encoder is replaced by our host encoder.
    with (host / "activation.txt").open("w") as fixture:
        sp.run(
            ["node", "--input-type=module", "-e", """
                import qr from 'qrcode'
                const url = 'https://library.getfolio.org/link#' + 'ab'.repeat(32)
                const { modules } = qr.create(url, {errorCorrectionLevel: 'M'})
                console.log(modules.size, ...modules.data)
                """],
            stdout=fixture,
            cwd=HERE,
            check=True,
        )
    for profile in PROFILES:
        binary = host / profile
        sp.run(
            [
                "c++",
                "-std=c++20",
                "-Wall",
                "-Wextra",
                "-Werror",
                *flags,
                "-I",
                PROJECT / "src",
                "-isystem",
                aj,
                "-DFOLIO_DAILY=" + str(int(profile == "daily")),
                *(["-DFOLIO_AB_LAB=1", "-I" + os.environ["SODIUM_PREFIX"] + "/include"]
                  if profile == "daily" and "--ota-ui" in sys.argv else []),
                HERE / "test/session.cpp",
                *objs,
                "-o",
                binary,
            ],
            check=True,
        )
        if profile == "daily":
            with tempfile.TemporaryDirectory() as tmp:
                story = {
                    "format": "folio.clip/2",
                    "title": "A walk beside the harbour",
                    "author": "Morgan Lee",
                    "at": 1798536600000,
                    "parts": [
                        "The pilot reached the lighthouse just as the ferry passed. "
                        "Seven gulls landed on a buoy and watched it go.\n\n"
                    ] * 60,
                }
                sp.run(
                    [binary, tmp, PROJECT / "folio.ttf", PROJECT / "brief.ttf", "--article-preview"],
                    cwd=host,
                    input=json.dumps(story).encode(),
                    check=True,
                )
            with tempfile.TemporaryDirectory() as tmp:
                file = Path(tmp) / "Low-Water.epub"
                sp.run([sys.executable, HERE / "test/book.py", file, "--cover"], check=True)
                ticket = {
                    "title": "Low Water",
                    "bytes": file.stat().st_size,
                    "url": "https://books.example.org/low-water.epub",
                    "face": 0,
                    "key": "",
                    "sha": hashlib.sha256(file.read_bytes()).hexdigest(),
                }
                sp.run(
                    [
                        binary,
                        tmp,
                        PROJECT / "folio.ttf",
                        PROJECT / "brief.ttf",
                        "--library07",
                    ],
                    cwd=host,
                    input=json.dumps(ticket).encode(),
                    check=True,
                )
            with tempfile.TemporaryDirectory() as tmp:
                sp.run(
                    [
                        sys.executable,
                        HERE / "test/book.py",
                        Path(tmp) / "Low-Water.epub",
                    ],
                    check=True,
                )
                sp.run(
                    [
                        binary,
                        tmp,
                        PROJECT / "folio.ttf",
                        PROJECT / "brief.ttf",
                        "--homes",
                    ],
                    cwd=host,
                    check=True,
                )
            with tempfile.TemporaryDirectory() as tmp:
                sp.run(
                    [binary, tmp, PROJECT / "folio.ttf", PROJECT / "brief.ttf", "--grouped-day"],
                    input=(HERE / "test/sections.fixture.json").read_bytes(),
                    cwd=host,
                    check=True,
                )
            with tempfile.TemporaryDirectory() as tmp:
                sp.run(
                    [binary, tmp, PROJECT / "folio.ttf", PROJECT / "brief.ttf", "--grid-game"],
                    input=(HERE.parent / "apps/game_icepost.app.json").read_bytes(),
                    cwd=host,
                    check=True,
                )
            sp.run(
                [
                    sys.executable,
                    HERE / "test/transfer.py",
                    binary,
                    PROJECT / "folio.ttf",
                    PROJECT / "brief.ttf",
                ],
                check=True,
                timeout=40,
            )
        with tempfile.TemporaryDirectory() as tmp:
            sp.run(
                [sys.executable, HERE / "test/book.py", Path(tmp) / "Low-Water.epub"],
                check=True,
            )
            long = Path(tmp) / "long.xhtml"
            sp.run(
                [sys.executable, book / "test/fixtures/gen_big_chapter.py", long],
                check=True,
            )
            with (
                ZipFile(Path(tmp) / "Low-Water.epub") as src,
                ZipFile(Path(tmp) / "Long.epub", "w", compression=ZIP_DEFLATED) as dst,
            ):
                for item in src.infolist():
                    dst.writestr(
                        item,
                        long.read_bytes()
                        if item.filename == "ch1.xhtml"
                        else src.read(item),
                    )
            sp.run(
                [binary, tmp, PROJECT / "folio.ttf", PROJECT / "brief.ttf"],
                cwd=host,
                check=True,
            )
    for raw in host.glob("*.raw"):
        png(raw)

    # The first 56 logical rows must agree, including a fixed clock and charge.
    # Apps has a large clock in its illustration instead of the centre label.
    def bar(name):
        raw = (host / f"daily-{name}.raw").read_bytes()
        return b"".join(raw[i : i + 7] for i in range(0, len(raw), 100))

    reference = bar("brief")
    for screen in [
        "read",
        "read-article",
        "read-empty",
        "relay-tools",
        "relay-downloads",
        "relay-link",
        "relay-book-sync",
        "relay-book-confirm",
        "relay-book-on",
        "relay-backup-review",
        "relay-backup-check",
        "relay-backup-queue",
        "relay-delivery-only",
        "reading-sync",
        "reading-allow-articles",
        "reading-allow-places",
        "reading-changes",
        "reading-review",
        "relay-suspended",
        "relay-wifi",
        "relay-read",
        "read-delivered",
        "relay-setup",
        "activation-wifi",
        "activation-scan",
        "activation-confirm",
        "activation-linked",
        "activation-error",
        "relay-paused",
        "relay-skip",
        "relay-disconnect",
        "relay-confirm",
        "relay-replace",
        "reader-style",
        "article-home",
        "article-page",
        "article-bulk",
        "games",
        "apps-tab",
        "apps-last",
        "apps-three-tabs",
        "games-tab",
        "games-custom",
        "brief-groups",
        "brief-review",
        "live-arrival",
        "live-page",
        "ice-start",
        "ice-slide",
        "ice-win",
        "customise",
        "customise-books-list",
        "articles",
        "photos",
        "settings",
        "apps",
        "menu",
        "reading",
        "resume",
        "agenda",
        "inbox",
        "library",
        "shelf",
        "shelf-list",
        "shelf-list-last",
        "recipe",
        "recipe2",
        "agents",
        "about",
        "unavailable",
        "error",
    ]:
        assert bar(screen) == reference, screen
    # Today already displays the large clock in the illustration.
    assert bar("live-today") == bar("today")
    assert bar("today-stale") == bar("today")
    launcher = bar("launcher")
    assert (
        launcher[: 160 * 7] == reference[: 160 * 7]
        and launcher[-160 * 7 :] == reference[-160 * 7 :]
    )
    print(
        "PASS · Folio mark, wordmark and battery across homes, brief, library, apps and errors."
    )
    for frame in ["book", "reflow", "text", "sleep"]:
        assert (host / f"paper-{frame}.raw").read_bytes() == (
            host / f"daily-{frame}.raw"
        ).read_bytes()
    a, b = [(host / f"{p}-library.raw").read_bytes() for p in PROFILES]
    # Daily adds a filter strip and differently spaced rows below the shared title.
    differences = [i % 100 for i, (x, y) in enumerate(zip(a, b)) if x != y]
    assert differences and min(differences) >= 18
    assert any(19 <= i < 25 for i in differences) and max(differences) >= 93
    print(
        "PASS · Identical book, reflow, TXT and sleep frames. Shared library header, Daily filters and distinct button hints."
    )


if __name__ == "__main__":
    run()
