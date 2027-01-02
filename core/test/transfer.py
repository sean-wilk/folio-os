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
timings = importlib.util.spec_from_file_location(
    "game_log", Path(__file__).resolve().parents[2] / "tools/game-log.py"
)
game_log = importlib.util.module_from_spec(timings)
timings.loader.exec_module(game_log)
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
        rows = game_log.collect(usb)
        assert len(rows) == 512
        assert rows[0][:7] == ("Cold Orbit", "Select", 111, 15, 8, 217, 240)
        assert rows[-1][2] == 514 * 37 and all(row[8] == 1 for row in rows)
        assert "p95 240 ms" in game_log.summary(rows)
        # Both live timing traffic and a truncated reply can precede a retry.
        class NoisyLink(Link):
            def __init__(self, process):
                super().__init__(process)
                self.extra = [b"booting", b"FOLIO GAME RO", b"unrelated"]

            def readline(self, limit):
                return self.extra.pop() if self.extra else super().readline(limit)

        assert game_log.collect(NoisyLink(proc)) == rows

        class DamagedLink(Link):
            def readline(self, limit):
                # Alter only the panel timing. The row number can also be 217.
                return super().readline(limit).replace(b" 15 8 217 ", b" 15 8 218 ")

        try:
            game_log.collect(DamagedLink(proc))
        except RuntimeError as err:
            assert "changed log" in str(err)
        else:
            raise AssertionError("Accepted changed game data")
        # A log request inside a binary day payload can only be body bytes.
        usb.write(b"FOLIO DAY 12 00000000\n")
        sender.reply(usb, "NEXT 0")
        usb.write(b"FOLIO GAME?\n")
        assert usb.readline(160).strip() == b"FOLIO DAY ERROR checksum"
        print("PASS · USB timings, 512 verified rows in order and isolated binary transfer")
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
