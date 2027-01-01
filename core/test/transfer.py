"""Run the USB sender against the actual C++ receiver on a disposable card."""

import importlib.util
import io
import json
import subprocess
import sys
import tempfile
from pathlib import Path

spec = importlib.util.spec_from_file_location(
    "sender", Path(__file__).resolve().parents[2] / "tools/send-day.py"
)
sender = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sender)
date = "2026-12-29"
day = {
    "format": "folio.day/1",
    "source": "agent",
    "date": date,
    "priority": "Take a walk.",
    "emails": [{"name": "Book club", "detail": "Confirm Monday’s reservation."}],
}
payload = json.dumps(day, ensure_ascii=False).encode()


class Link:
    def __init__(self, process):
        self.proc = process

    def write(self, data):
        count = self.proc.stdin.write(data)
        self.proc.stdin.flush()
        return count

    def readline(self, limit):
        if not (result := self.proc.stdout.readline(limit)):
            raise RuntimeError("receiver stopped")
        return result


def rejects(link, data, reason):
    try:
        sender.send(link, data)
    except RuntimeError as e:
        assert reason in str(e), str(e)
    else:
        raise AssertionError("Unexpected acceptance")


with tempfile.TemporaryDirectory() as tmp:
    args = [sys.argv[1], tmp, sys.argv[2], sys.argv[3], "--receive"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        usb = Link(proc)
        assert sender.read_day(io.BytesIO(payload), date) == payload
        sender.send(usb, payload)
        target = Path(tmp) / "Folio/today.day.json"
        assert target.read_bytes() == payload
        sender.send(usb, payload)
        for invalid in [
            b"{}",
            b"no json",
            b"\x00",
            json.dumps({**day, "secret": "private"}).encode(),
            json.dumps({**day, "agents": [{"name": "x", "url": "private"}]}).encode(),
        ]:
            rejects(usb, invalid, "invalid")
        rejects(usb, json.dumps({**day, "date": "2026-12-28"}).encode(), "older")
        usb.write(b"FOLIO DAY 32769 00000000\n")
        sender.reply(usb, "ERROR length")
        usb.write(b"FOLIO DAY 3 00000000\n")
        sender.reply(usb, "NEXT 0")
        usb.write(b"bad")
        sender.reply(usb, "ERROR checksum")
        assert target.read_bytes() == payload
        updated = json.dumps({**day, "priority": "Second edition"}).encode()
        sender.send(usb, updated)
        assert target.read_bytes() == updated
        usb.write(b"FOLIO DAY 1000 00000000\n")
        sender.reply(usb, "NEXT 0")
        usb.write(b"interrupted")
        proc.stdin.close()
        assert proc.wait(timeout=10) == 0
        assert target.read_bytes() == updated
    print(
        "PASS · sender to C++ receiver, readback, repeat, replacement, invalid, older, oversized, bad checksum and interrupted"
    )
