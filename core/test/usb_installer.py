"""Synthetic tests only. No device, firmware downloads or private backup required."""
import contextlib
import hashlib
import importlib.util
import io
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from types import SimpleNamespace as NS
import unittest
from unittest.mock import patch
import zlib


spec = importlib.util.spec_from_file_location("installer", Path(__file__).resolve().parents[2] / "folio-install.py")
usb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(usb)


def app(name="daily"):
    data = bytearray(304)
    data[0] = 0xE9
    data[1] = 1
    data[12] = 9
    data[23] = 1
    struct.pack_into("<II", data, 28, 256, 0xABCD5432)
    marker = b"FolioCore/" + usb.VERSION + b"/x4c/" + name.encode() + b"\0"
    data[64:64+len(marker)] = marker
    data[-1] = 0xEF
    for b in data[32:288]:
        data[-1] ^= b
    return bytes(data) + hashlib.sha256(data).digest()


def target():
    data = bytearray(b"\xff" * usb.FLASH)
    data[0] = 0xE9
    data[12:14] = b"\x09\0"
    table = bytes.fromhex(
        "aa50010200900000005000006e76730000000000000000000000000000000000"
        "aa50010000e00000002000006f74616461746100000000000000000000000000"
        "aa5000100000010000007e006170703000000000000000000000000000000000"
        "aa50001100007f0000007e006170703100000000000000000000000000000000"
        "aa5001820000fd00004001007370696666730000000000000000000000000000"
        "aa5001030040fe0000c00100636f726564756d70000000000000000000000000"
        "ebebffffffffffffffffffffffffffffcdf6c703ad3f5cfd62194feec63a1c58")
    data[0x8000:0x8000+len(table)] = table
    data[usb.LIMIT:usb.LIMIT+4] = b"XTSF"
    old = app("old")
    data[usb.START:usb.START+len(old)] = old
    data[usb.START+usb.BLOCK-10] = 71
    return data


def ota(seq, state=2):
    record = struct.pack("<I20xI", seq, state)
    return record + struct.pack("<I", zlib.crc32(record[:4], 0xFFFFFFFF))


class Checks(unittest.TestCase):
    def test_ports(self):
        for port in ("/dev/cu.usbmodem101", "/dev/ttyUSB0", "/dev/ttyACM1", "COM3"):
            usb.check_port(port)
        for port in ("/dev/random", "socket://example.org", "COM1/dev/ttyUSB1", "COM0", ""):
            self.assertRaises(usb.Stop, usb.check_port, port)

    def test_device(self):
        info = {"chip_id": 9, "flags": 0, "flash_crypt_cnt": 0}
        rom = NS(CHIP_NAME="ESP32-S3", secure_download_mode=False, get_psram_cap=lambda: 1,
                 get_security_info=lambda cache: info, read_mac=lambda: tuple(range(6)),
                 get_secure_boot_enabled=lambda: False, get_flash_encryption_enabled=lambda: False)
        self.assertEqual(len(usb.chip(rom)), 64)
        for attr, val in (("CHIP_NAME", "ESP32-C3"), ("secure_download_mode", True),
                          ("get_psram_cap", lambda: 2), ("get_secure_boot_enabled", lambda: True),
                          ("get_flash_encryption_enabled", lambda: True)):
            with patch.object(rom, attr, val):
                self.assertRaises(usb.Stop, usb.chip, rom)
        for key, val in (("chip_id", 2), ("flags", 4), ("flash_crypt_cnt", 2)):
            with patch.dict(info, {key: val}):
                self.assertRaises(usb.Stop, usb.chip, rom)

    def test_images(self):
        for name in ("paper", "daily"):
            data = app(name)
            self.assertEqual(name, usb.profile(data, usb.sha(data)))
            self.assertRaises(usb.Stop, usb.profile, data, "0" * 64)
            for bad in (app("pro"), data + b"x", data[:300], data[:-1] + bytes([data[-1] ^ 1])):
                self.assertRaises(usb.Stop, usb.profile, bad, usb.sha(bad))

    def test_partitions(self):
        data = target()
        usb.layout(data)
        for offset in (0, 0x8000, usb.LIMIT):
            data[offset] ^= 1
            self.assertRaises(usb.Stop, usb.layout, data)
            data[offset] ^= 1
        data[0xE000:0xE020] = ota(1)
        usb.layout(data)
        for record in (ota(2), ota(0), ota(3, 0), ota(3, 1), ota(3, 3), ota(3, 4), bytes(32)):
            data[0xF000:0xF020] = record
            self.assertRaises(usb.Stop, usb.layout, data)
        data[0xF000:0xF020] = ota(3, 0xFFFFFFFF)
        usb.layout(data)
        data[0xF01F] ^= 1
        self.assertRaises(usb.Stop, usb.layout, data)


class Transfers(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name) / "private"
        self.initial = bytes(target())
        self.data = bytearray(self.initial)
        self.id = usb.sha(b"synthetic")
        self.writes = []
        self.file = self.directory.parent / "application.bin"
        self.file.write_bytes(app())
        self.args = NS(backup=self.directory, port="COM3", image=self.file, sha256=usb.sha(app()),
                       action="install", fresh=True)
        output = contextlib.redirect_stdout(io.StringIO())
        output.__enter__()
        self.addCleanup(output.__exit__, None, None, None)
        mock = patch.object(usb, "device", self.usb_device)
        mock.start()
        self.addCleanup(mock.stop)

    @contextlib.contextmanager
    def usb_device(self, port):
        yield self.id, lambda: bytes(self.data), self.write

    def write(self, payload):
        self.assertEqual(len(payload), usb.BLOCK)
        self.writes.append(payload)
        self.data[usb.START:usb.START+len(payload)] = payload

    def run_step(self, action, confirm=None):
        self.args.action = action
        with patch("builtins.input", return_value=confirm or action.upper() + " X4 CLASSIC"):
            usb.change(self.args)

    def test_install_readback_and_recovery(self):
        self.run_step("install")
        expected = bytearray(self.initial)
        expected[usb.START:usb.START+len(app())] = app()
        self.assertEqual(self.data, expected)
        self.data[0x9000] ^= 1
        self.run_step("restore")
        self.assertEqual(len(self.writes), 2)
        self.data[0x9000] ^= 1
        self.assertEqual(bytes(self.data), self.initial)
        self.assertRaises(usb.Stop, self.run_step, "restore")

    def test_partial_write_can_be_restored(self):
        self.run_step("install")
        self.data[usb.START:usb.START+100] = b"\xff" * 100
        self.run_step("restore")
        self.assertEqual(bytes(self.data), self.initial)

    def test_no_overwrite_of_backup_or_user_cancellation(self):
        self.assertRaises(usb.Stop, self.run_step, "install", "no")
        self.assertFalse((self.directory / "install.json").exists())
        self.assertRaises(usb.Stop, self.run_step, "install")
        self.assertFalse(self.writes)

    def test_wrong_device_and_changed_flash(self):
        usb.capture(self.directory, self.id, lambda: bytes(self.data))
        self.args.fresh = False
        self.id = usb.sha(b"another device")
        self.assertRaises(usb.Stop, self.run_step, "install")
        self.id = usb.sha(b"synthetic")
        self.data[0x9000] ^= 1
        self.assertRaises(usb.Stop, self.run_step, "install")
        self.assertFalse(self.writes)
        (self.directory / "flash.bin").write_bytes(b"short")
        self.assertRaises(usb.Stop, usb.read_backup, self.directory)

    def test_failed_verification_and_changed_recovery_data(self):
        self.write = lambda payload: None
        self.assertRaises(usb.Stop, self.run_step, "install")
        self.data[usb.START:usb.START+len(app("other"))] = app("other")
        self.assertRaises(usb.Stop, self.run_step, "restore")
        self.data[usb.LIMIT+5] ^= 1
        self.assertRaises(usb.Stop, self.run_step, "restore")

    def test_disagreeing_reads(self):
        reads = iter([self.initial, b"short"])
        self.assertRaises(usb.Stop, usb.capture, self.directory, self.id, lambda: next(reads))
        self.assertFalse((self.directory / "flash.bin").exists())


if __name__ == "__main__":
    unittest.main()
