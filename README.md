# Folio OS for the X4 Classic

**Development source · 1.6.0-public-dev · USB installation for one Classic layout**

[Project website](https://getfolio.org/) · [Source repository](https://github.com/sean-wilk/folio-os) · [Update roadmap](ROADMAP.md)

Folio is a quiet reader for EPUB and TXT. Your books stay on your microSD card. Choose a profile when you build.

| Profile | What you get |
| --- | --- |
| **Paper** | Offline library, text sizing, chapter navigation, reading positions and sleep artwork. |
| **Daily** | The reading tools plus Today, articles, apps, games, Bluetooth companion and optional Wi-Fi delivery. |

**Arcade development preview** · [Play Cold Orbit, Breakwater and Starboard offline](arcade/README.md). The Daily build on this branch includes all three under Games. Try the browser build before changing a reader.

Paper works without a phone or an account. Daily works locally too. To link a hosted library, open **Menu → Folio Relay → Sign in to Folio**. Scan the QR with your phone or type the code in a browser. This requires a compatible Relay deployment. The regular Bluetooth setup stays available. There is no built-in private weather or brief endpoint in this edition. Daily can receive a prepared brief over Bluetooth. Wi-Fi supports book downloads and a linked Relay. Card contents are readable to anyone with the card. Read [what is shared and how to turn it off](core/MOBILE-LIBRARY.md) before linking.

With the matching 1.6 Relay and companion, choose **All books** on your main Classic for new EPUBs on wake. Allow reading places separately to continue an EPUB on the web, Android or Classic. [See what syncs and how to keep a book local](core/MOBILE-LIBRARY.md).

Already installed Daily? [Link your Classic and check your first reading sync](LINKING.md). Use **Menu → Wi-Fi** to scan for a hotspot or router and manage up to six saved networks. The guide covers changing networks, linking libraries and self-hosted setup.

## Before connecting a reader

The [browser installer preview](installer/README.md) offers a local version check and backup for the Classic. You can rehearse an update and interruption in a separate demo without plugging anything in. Browser writes remain disabled. [Android update options](installer/ANDROID.md) explain why syncing a phone still leaves the reader firmware unchanged.

**This experimental USB utility has been tested on simulated flash. A physical install and interrupted-write recovery using this exact utility still need validation.** Replacing the active app can leave the reader unable to boot normally. There is no spare application slot for rollback. Use a spare device if available.

- Check the label and model yourself. Only the button-only **X4 Classic** with 16 MiB flash, 8 MiB embedded PSRAM and the [documented app0 layout](core/CLASSIC-SAFETY.md) is eligible. Never use this for X4, X4 Pro, a different revision or an unidentified reader. A chip check cannot distinguish every model.
- Charge the reader. Copy the microSD card separately, switch off the reader and remove the card. Use a stable power source and a USB data cable. Close serial monitors and disconnect other development boards.
- Use a fresh source extraction on a trusted local computer. Verify the distribution against a trusted SHA-256 record before running any script. A checksum only detects differences from that record. There is no signed production firmware here.
- Choose a new, private backup directory **outside the source tree** on local storage. Its parent must already exist. Use your own encrypted storage with access restricted to your user. Keep the full folder, including the install record. It can contain Wi-Fi credentials, pairing material, usage history and proprietary factory data. Never upload or share it.
- No generic Upload, Erase, merged factory image, SD update or OTA. If a safety check fails, stop. Do not bypass the check.

**Wireless updates are experimental.** The [1.6 OTA lab](core/ota/README.md) can be tested without a reader. The normal installer and both regular firmware profiles preserve the original partition layout.

## Build and install in one command

Install Python 3.12 with venv and pip, Git and Node.js 22 with npm. Internet access and several gigabytes of free space are needed for build dependencies. Use an ordinary user account. The development build was checked on macOS. Linux and Windows USB paths exist but require separate hardware testing.

1. Open a terminal in the extracted `folio-os` folder. Connect USB. Hold the upper page-turn button on the right edge, tap Reset once, then release the page button. This is USB download mode. The e-ink screen can keep its previous picture.
2. Identify the USB serial port that appears. Compare `ls /dev/cu.usbmodem*` on macOS, `ls /dev/ttyACM* /dev/ttyUSB*` on Linux or **Device Manager → Ports** on Windows. If charging is the only change, check the cable and repeat download mode. Never guess the port.
3. Replace `PORT` and `PRIVATE-DIR` below. Choose `paper` instead of `daily` for the offline edition. On Windows use `py -3.12` instead of `python3.12`.

```sh
python3.12 folio-install.py source --profile daily --port PORT --backup PRIVATE-DIR
```

The utility creates a local `.venv`, fetches Python dependencies and reinstalls the locked npm dependencies into `node_modules`. It builds and checks the selected application before opening USB. Leave the cable attached throughout. The utility checks security settings, reads the entire 16 MiB twice, compares both reads, verifies the saved backup and checks the board layout. The backup is the reader's own flash, separate from its microSD card.

**Nothing is written to flash until you type `INSTALL X4 CLASSIC`.** Check the selected profile and model first. Any other answer cancels. The installer saves `install.json` before writing. It replaces only the opening part of app0 and preserves the existing bytes through the final transfer block. Keep power connected until **Full readback verified**. Tap Reset once. To reinsert a card, first power down normally. Start with a spare card and test the controls, display, opening a book, sleep and resume.

If the build or USB connection stops before installation, check the message first. A partial backup folder is never overwritten. Choose a fresh directory for a new backup. If the write started, use recovery below.

## USB recovery

Keep `flash.bin`, `manifest.json` and `install.json` together. Leave the device in download mode or use the same upper page button and Reset sequence again. Recheck the USB port. From the extracted source folder, use the Python environment created above. On Windows use `.venv\Scripts\python.exe`.

```sh
.venv/bin/python folio-install.py check --backup PRIVATE-DIR
.venv/bin/python folio-install.py restore --port PORT --backup PRIVATE-DIR
```

`check` runs offline. Compare its flash digest to the one shown when the backup was made. `restore` checks device identity, security, layout, active slot, boot region, app tail and factory resource against the saved backup. It can recover the recorded application span after an interrupted write. Type `RESTORE X4 CLASSIC` only for that reader. After successful full readback, tap Reset once.

Recovery restores the previous app bytes only. It deliberately preserves live settings, OTA data and the rest of flash. Changes a booted app made to settings or to the card can persist. If another valid app is present, the backup is missing or corrupt, USB download mode is unavailable or a check fails, stop and seek board-specific help. Do not write a full dump or swap another reader's backup into this directory.

## Build without USB

Start in a fresh source folder. On Windows create the environment with `py -3.12 -m venv .venv` and activate it with `.venv\Scripts\Activate.ps1`. In a POSIX shell use these commands.

```sh
python3.12 -m venv .venv
. .venv/bin/activate
python -m pip install pioarduino==6.1.19 pyelftools==0.33 esptool==5.7.0
npm ci --ignore-scripts
python core/build.py all
```

Use `daily` or `paper` in place of `all` to build just that profile. The script uses the [pinned dependencies](THIRD_PARTY.md). A local Git checkout containing the exact FreeInk SDK commit can be supplied in `FREEINK_SDK`. The script exports the pinned commit, ignoring uncommitted files. Use a fresh `out` directory when changing SDK versions or build configuration. Inspect `out/core/logs` if compilation stops.

Only these app images are suitable inputs. The build prints their SHA-256 values and writes adjacent `.sha256` files. Toolchain and environment changes can affect hashes. Use the digest from your own trusted build when installing your own image.

- `out/core/Folio-Core-1.6.0-public-dev-X4C-daily.bin`
- `out/core/Folio-Core-1.6.0-public-dev-X4C-paper.bin`

### Optional manual steps

With the virtual environment active, put the Classic in USB download mode and substitute the actual paths, port and matching lowercase 64-character digest. A separate backup command loads a temporary RAM helper. Re-enter download mode with the page button and Reset before installing, without a normal boot. Any change to flash invalidates this install attempt.

```sh
python folio-install.py backup --port PORT --backup PRIVATE-DIR
python folio-install.py check --backup PRIVATE-DIR
python folio-install.py install --port PORT --backup PRIVATE-DIR --image APP.bin --sha256 EXPECTED_DIGEST
```

Check a local digest independently with `shasum -a 256 APP.bin` on macOS, `sha256sum APP.bin` on Linux or `Get-FileHash APP.bin -Algorithm SHA256` on Windows. Use lowercase hex for the installer. There is no unattended write switch.

### Run tests locally

The first two commands need only Python and Node respectively. The simulator also needs the above build environment, a C99 and C++20 compiler with address and undefined-behaviour sanitizers, and the pinned SDK and dependencies. It writes fixtures to a disposable card directory and captures to `out/core/host`.

```sh
python core/test/usb_installer.py
node --test core/test/release-preflight.mjs
python core/test/check.py
```

These checks cover simulated USB guardrails, application framing, reading, rendering and state. They cannot establish battery life, chipset compatibility, live sync timing, panel behaviour or physical recovery. The [offline release verifier](core/RELEASE-PREFLIGHT.md) is a separate future-release check. Development builds are ineligible for OTA.

The optional reader handoff test needs Node 22 and a local build of mbedTLS 3.6.6. Build the upstream library, then run `MBEDTLS_ROOT=/path/to/mbedtls-3.6.6 node core/test/activation-crypto.mjs`. The included Web Crypto test sender uses synthetic library credentials. The test never connects to a real service or reader.

## Licence

Copyright © 2027 Folio OS contributors. Folio's original code, documentation and application examples are licensed under the [GNU General Public License version 3 only](LICENSE), SPDX `GPL-3.0-only`. This software is provided without warranty. Third-party fonts, software, notices and build dependencies keep [their own licences](THIRD_PARTY.md). This source package excludes proprietary hardware backups, private service configuration, the companion, the hosted server and precompiled firmware.

### Reproduce a memory-constrained TLS setup

Daily uses the Classic's external RAM first for mbedTLS allocations of 16 KiB or larger. The allocator is registered once at startup before the radios start. Smaller requests and the fallback use internal RAM. Certificate verification and record sizes are unchanged. Paper has no TLS client.

For the optional host regression, build a separate copy of mbedTLS 3.6.6 with `MBEDTLS_PLATFORM_MEMORY` enabled and point `MBEDTLS_ROOT` to that copy. Run from the repository root.

```sh
c++ -std=c++20 -Icore/src -I"$MBEDTLS_ROOT/include" core/test/tls-setup.cpp \
  -L"$MBEDTLS_ROOT/library" -lmbedtls -lmbedx509 -lmbedcrypto -o out/core/tls-setup
out/core/tls-setup
```

This test runs the real client setup with a simulated 12 KiB limit on individual internal allocations. It expects allocation failure, success with two external record buffers, and failure again when external RAM is unavailable. Each case frees all allocations. No network traffic is generated. Check the sign-in screen on a physical Classic after using Bluetooth to verify the board's memory layout.
