"""Read opt-in Folio arcade timings via USB. Never reset the reader or modify the log."""

import argparse
import csv
import math
import os
import re
import statistics
import struct
import sys
import time

GAMES = ("Cold Orbit", "Breakwater", "Starboard")
KEYS = ("", "Select", "Left", "Right", "Side up", "Side down")
FIELDS = ("game", "key", "boot_ms", "wait_ms", "draw_ms", "panel_ms", "total_ms",
          "refresh", "queue_overflows", "first_in_run")


def ask(port, request, pattern):
    # Retry a single read-only request if the reader's nonblocking USB TX
    # buffer was full. Ignore unrelated live messages without retaining them.
    # The first exchange may coincide with Wi-Fi startup on a cold wake.
    for _ in range(4 if request else 13):
        packet = b"\nFOLIO GAME?" + request + b"\n"
        if port.write(packet) != len(packet):
            raise RuntimeError("USB disconnected. Reconnect and retry.")
        until = time.monotonic() + 1.2
        while time.monotonic() < until:
            line = port.readline(160).strip()
            if line == b"FOLIO GAME OFF":
                raise RuntimeError("Game timings are off. Choose Settings → Developer tools → Turn on.")
            if line in (b"FOLIO GAME CHANGED", b"FOLIO GAME RANGE"):
                raise RuntimeError("The log changed. Pause the game and run again.")
            match = re.fullmatch(pattern, line)
            if match:
                return match.groups()
    raise RuntimeError("No complete reply. Check USB, wake the Classic and check its firmware.")


def collect(port):
    sig, size = ask(port, b"", rb"FOLIO GAME V1 ([a-f0-9]{8}) ([0-9]{1,3})")
    if int(size) > 512:
        raise RuntimeError("Unexpected log length.")
    rows = []
    checksum = 2166136261
    for index in range(int(size)):
        cursor = b" " + sig + b" " + str(index).encode()
        fields = ask(port, cursor, b"FOLIO GAME ROW" + cursor + rb" ([0-2]) ([1-5])" +
                     rb" ([0-9]{1,10})" * 4 + rb" ([01]) ([0-9]{1,10}) ([01])")
        game, key, at, wait, draw, panel, half, overflow, first = map(int, fields)
        if max(at, wait, draw, panel, overflow) > 0xFFFFFFFF:
            raise RuntimeError("Invalid timing record.")
        for byte in struct.pack("<5I4B", at, wait, draw, panel, overflow, game, key, half, first):
            checksum = ((checksum ^ byte) * 16777619) & 0xFFFFFFFF
        rows.append((GAMES[game], KEYS[key], at, wait, draw, panel, wait + draw + panel,
                     "half" if half else "fast", overflow, first))
    if int(sig, 16) != checksum:
        raise RuntimeError("Incomplete or changed log. Reconnect and retry.")
    return rows


def summary(rows):
    if not rows:
        return "No arcade presses recorded yet. Play a game, then exit or sleep."
    lines = []
    for title in GAMES:
        group = [row for row in rows if row[0] == title]
        n = len(group)
        if not n:
            continue
        totals = sorted(row[6] for row in group)
        medians = [statistics.median(row[i] for row in group) for i in (3, 4, 5)]
        lines.append(f"{title} · {n} presses · median {statistics.median(totals):g} ms · "
                     f"p95 {totals[math.ceil(.95 * n) - 1]} ms · slowest {totals[-1]} ms\n"
                     f"  Medians in ms   wait {medians[0]:g}   draw {medians[1]:g}   panel {medians[2]:g}\n"
                     f"  Queue overflows {sum(row[8] for row in group)}   "
                     f"half refreshes {sum(row[7] == 'half' for row in group)}")
    return "\n".join(lines)


def main():
    import serial
    from serial.tools.list_ports import comports

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="USB port if multiple readers are attached")
    parser.add_argument("--csv", help="Optional new file for the verified records")
    args = parser.parse_args()
    ports = [p.device for p in comports() if (p.vid, p.pid) == (0x303A, 0x1001)
             and (sys.platform != "darwin" or p.device.startswith("/dev/cu."))
             and (not args.port or p.device == args.port)]
    if len(ports) != 1:
        raise RuntimeError("Connect and wake one Classic or specify its USB port with --port.")
    with serial.Serial(port=None, baudrate=115200, timeout=.2, write_timeout=2, exclusive=True) as port:
        port.port = ports[0]
        port.dtr = port.rts = False
        port.open()
        rows = collect(port)
    print(summary(rows))
    if args.csv:
        with os.fdopen(os.open(args.csv, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600),
                       "w", encoding="utf-8", newline="") as output:
            writer = csv.writer(output)
            writer.writerow(FIELDS)
            writer.writerows(rows)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(str(error))
