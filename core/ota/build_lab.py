"""Build an isolated Classic A/B test application. No USB and no merged image."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys
from hashlib import sha256
from elftools.elf.elffile import ELFFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build

def main():
    p = argparse.ArgumentParser()
    p.add_argument("pins", type=Path)
    p.add_argument("version")
    args = p.parse_args()
    if not re.fullmatch(r"1\.(?:[6-9]|[1-9][0-9]{1,5})\.(?:0|[1-9][0-9]{0,5})", args.version):
        raise SystemExit("Expected a numeric lab version starting with 1.6.0")
    lab = Path(__file__).resolve().parent
    pins = sp.check_output(["node", lab / "kit.mjs", "header", args.pins])
    build.prepare()
    project = build.OUT / "ab-lab"
    project.mkdir(exist_ok=True)
    # No upload environment, partition table or credentials shared with the normal build.
    for name in ("sdk", "brief.ttf", "folio.ttf"):
        if not (project / name).exists():
            (project / name).symlink_to(build.PROJECT / name)
    dst = project / "src"
    dst.mkdir(exist_ok=True)
    for f in (build.PROJECT / "src").iterdir():
        if f.is_file():
            if f.name != "Build.h":
                build.copy(f, dst / f.name)
    build.write(dst / "Build.h", f'#pragma once\n#define FOLIO_VERSION "{args.version}"\n')
    build.write(dst / "OtaPins.h", pins.decode("ascii"))
    build.copy(lab / "classic-ab.csv", project / "classic-ab.csv")
    ini = (build.HERE / "platformio.ini").read_text()
    ini = ini.replace("classic.csv", "classic-ab.csv").replace("8257536", "4128768")
    ini = ini.replace("-DFOLIO_DAILY=1", "-DFOLIO_DAILY=1 -DFOLIO_AB_LAB=1")
    ini = ini.replace("default_envs = paper, daily", "default_envs = daily")
    ini = ini.replace("[env]", "[env]\nupload_protocol = custom\nupload_command = false")
    build.write(project / "platformio.ini", ini)
    sp.run(["pio","run","-e","daily","-j","6"],cwd=project,check=True)
    out = project / ".pio/build/daily"
    # PlatformIO also emits a merged factory image, which is never suitable here.
    (out / "firmware.factory.bin").unlink(missing_ok=True)
    assert sha256((out / "partitions.bin").read_bytes()).hexdigest() == (
        "e9e84b28529c91e809f8dd4072c6f887848b6d2ce9ae17faa750bd7fed75cd34")
    with (out / "firmware.elf").open("rb") as f:
        sym = ELFFile(f).get_section_by_name(".symtab")
        for name in ("esp_ota_begin", "esp_ota_write", "esp_ota_set_boot_partition",
                     "esp_ota_mark_app_valid_cancel_rollback", "esp_ota_mark_app_invalid_rollback_and_reboot",
                     "verifyRollbackLater"):
            assert sym.get_symbol_by_name(name)[0]["st_info"]["bind"] == "STB_GLOBAL", name
    data = (out / "firmware.bin").read_bytes()
    assert data.count(b"FolioCore/") == 1 and b"FolioAB1/" in data
    assert f"FolioCore/{args.version}/x4c/daily\0".encode() in data
    assert sha256(data[:-32]).digest() == data[-32:] and len(data) <= 0x3f0000
    target = project / ("LAB-ONLY-" + args.version + ".bin")
    shutil.copyfile(out / "firmware.bin",target)
    print(target.name, len(data), sha256(data).hexdigest())

if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Enable Python checks")
    main()
