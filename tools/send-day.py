"""Send one reduced Folio day to a selected Classic. Never reset or flash it."""

import argparse
import datetime
import json
import re
import sys
import time
from zoneinfo import ZoneInfo


def checksum(payload):
    value = 2166136261
    for byte in payload:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return f"{value:08x}"


def read_day(source, today):
    packet = source.read(32769)
    if not packet or len(packet) > 32768:
        raise ValueError("Missing or oversized day file")
    try:
        doc = json.loads(packet.decode("utf8"))
    except (ValueError, RecursionError):
        raise ValueError("Expected a UTF-8 day file") from None
    fields = {"priority", "weather", "calls", "events", "emails", "agents"}
    if (
        not isinstance(doc, dict)
        or doc.get("format") != "folio.day/1"
        or doc.get("date") != today
        or doc.get("source") not in ("agent", "service", "manual")
        or set(doc) - fields - {"format", "date", "source", "partial"}
        or not any(doc.get(f) for f in fields)
    ):
        raise ValueError("Expected a reduced day for today's London date")
    for key in ("calls", "events", "emails", "agents"):
        values = doc.get(key, [])
        if not isinstance(values, list) or any(
            not isinstance(item, dict) or set(item) - {"name", "time", "detail"}
            for item in values
        ):
            raise ValueError("Unexpected row data in day file")
    return packet


def reply(port, expected, timeout=4):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        line = port.readline(160).strip()
        if line == b"FOLIO DAY " + expected.encode():
            return
        if line.startswith(b"FOLIO DAY ERROR"):
            reason = line.split()[-1].decode("ascii", "ignore")
            if reason not in {
                "card",
                "busy",
                "checksum",
                "invalid",
                "older",
                "timeout",
                "length",
            }:
                reason = "rejected"
            raise RuntimeError("Reader rejected the transfer (" + reason + ")")
    raise RuntimeError(
        "No matching receipt. Check USB, Folio Daily version and home screen."
    )


def send(port, packet):
    digest = checksum(packet)
    port.write(b"\nFOLIO DAY?\n")
    reply(port, "READY")
    port.write(f"FOLIO DAY {len(packet)} {digest}\n".encode())
    for offset in range(0, len(packet), 64):
        reply(port, f"NEXT {offset}")
        block = packet[offset : offset + 64]
        if port.write(block) != len(block):
            raise RuntimeError("USB disconnected during transfer")
    reply(port, "SAVED " + digest, 10)


def main():
    import serial
    from serial.tools.list_ports import comports

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", required=True, help="Classic USB serial number")
    parser.add_argument(
        "file", nargs="?", type=argparse.FileType("rb"), default=sys.stdin.buffer
    )
    args = parser.parse_args()
    today = datetime.datetime.now(ZoneInfo("Europe/London")).date().isoformat()
    packet = read_day(args.file, today)
    if not re.fullmatch(r"(?:[a-fA-F0-9]{2}:){5}[a-fA-F0-9]{2}", args.device):
        raise ValueError("Expected the Classic serial number, including separators")
    matches = [
        p.device
        for p in comports()
        if (p.vid, p.pid) == (0x303A, 0x1001)
        and (p.serial_number or "").lower() == args.device.lower()
        and (sys.platform != "darwin" or p.device.startswith("/dev/cu."))
    ]
    if len(matches) != 1:
        raise RuntimeError("Connect the selected Classic and wake it with Power")
    with serial.Serial(
        port=None, baudrate=115200, timeout=0.25, write_timeout=3, exclusive=True
    ) as port:
        port.port = matches[0]
        port.dtr = port.rts = False
        port.open()
        send(port, packet)
    print(f"Folio verified the card copy for {today} ({len(packet)} bytes)")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(str(error))
