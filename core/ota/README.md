# Folio 1.6 · Classic wireless update lab

**Do not install the lab build on a retail reader.** The ordinary Daily and Paper builds still use the existing USB installation path. The lab isolates the wireless installer in a separate application and build directory. No update server, signing key, migration utility that writes to hardware or qualified bootloader ships with this code.

## What a reader sees

Daily → Menu → Settings → Side up opens **Software update**. On the original layout this explains why USB is still needed. On a qualified A/B build, **Check** uses saved Wi-Fi, **Review** shows the restart prompt, **Install** downloads and installs, and **Later** or **Cancel** exits before the download. Holding OK or a queued double tap cannot approve the restart. The firmware does not require a phone or Relay login. The existing Updates menu still concerns content.

Folio checks charge and voltage before downloading, before erasing, while writing and before selecting a new image. The lab threshold is 60% with a plausible 3.70–4.45 V measurement. Validate those thresholds against the board before release. During an install Folio reserves the foreground, stops automatic radio work and discards queued input. An interrupted download starts from the beginning.

## Reproduce without a device

Use the normal development environment, Node 22 and a system installation of libsodium with headers. Set SODIUM_PREFIX to the installation prefix. On Apple Silicon with Homebrew use these commands from the project root.

```sh
export SODIUM_PREFIX="$(brew --prefix libsodium)"
node core/ota/rehearse.mjs
python core/test/check.py --ota-ui
```

The first command uses an ephemeral Ed25519 key, a reserved .invalid origin and an impossible chip revision. It builds the actual ESP32-S3 application, checks the ELF and partition table, signs the release and runs the firmware verifier on the host with sanitizers. The harness injects failures around begin, writes, readback, power, boot selection, trial and confirmation. The second runs the screen and button paths, including cancel, with the SDK renderer. Run the regular simulator without --ota-ui to test the stock build.

To rehearse against previously verified private dumps, append STOCK_DUMP STOCK_SHA CURRENT_DUMP CURRENT_SHA [OLDER_APP...] to the first command. The arguments are individual paths and independently recorded SHA-256 digests. Supply older application images in flash order to account for historical bytes. The process reconstructs the proposed change in memory, compares protected ranges, and emits only sizes and check results for that comparison. Never upload dumps or the generated lab folder. The rehearsal intentionally accepts only the two recorded, valid boot sequences 3 and 2. Other devices require their own assessment.

## Storage and recovery boundary

| Region | Start | Bytes | Proposed use |
| --- | --- | --- | --- |
| Existing boot, table, settings, OTA records | 0x000000 | 0x010000 | Only the table at 0x8000 changes in the rehearsal |
| Application A | 0x010000 | 0x3f0000 | Known working copy |
| Application B | 0x400000 | 0x3f0000 | Second bootable copy |
| Original XTSF | 0x7f0000 | 0x7e0000 | Read-only data |
| Remaining storage | 0xfd0000 | 0x030000 | Unchanged |

The two application banks occupy exactly the original first slot. The old second slot contains resources. An [ESP-IDF application update](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/ota.html) can use an inactive bank. A partition table change can itself fail during a power cut. **The initial USB change is a separate, unproven operation.** Neither this application nor the existing USB installer changes the table. Do not apply a generated factory image or use generic upload.

Before any owner migration, use a spare Classic of the same revision. Verify an independent USB restore of its own full backup. Demonstrate that the exact bootloader implements rollback, including a trial that hangs before drawing, a failed card mount and a failed confirmation. Test interrupted table migration and independent recovery on the spare. Test both directions of the bank switch and repeated restarts, loss of power before selection and during the trial, Wi-Fi loss, wrong signatures, competing sync requests, and a large shelf with a low battery. Check the card, network, link, settings and XTSF bytes after each trial. The lab does not undo data migrations. Future changes to persistent formats must remain readable by the fallback version. If the bootloader lacks rollback, stop and qualify a separate recovery design.

## Release preparation

A private lab configuration pins the dedicated DNS host, exact silicon revision, SHA-256 of the 32 KiB boot area and XTSF region, and the independently provisioned public key. See binding() in kit.mjs. The two recovery attestation fields are operator assertions. A build flag cannot establish that physical tests passed. The public test fixture never qualifies a board. No production trust anchor is configured.

build_lab.py accepts a pins file and a numeric version. kit.mjs pack accepts pins, version, app image, offline signing key and a fresh output directory. Keep private keys outside the checkout, build host and web server. Pack validates the signed release with [the desktop verifier](../RELEASE-PREFLIGHT.md) and enforces the smaller image budget and embedded configuration identity. A future publisher can serve the three generated files at /classic/daily/ on the pinned HTTPS origin. Use a fixed Content-Length, no compression or redirects, immutable digest-named images and atomically published release.json and release.sig. The client rechecks the version, digest, size and signature after approval. It sends no Relay credentials.

The reader uses [libsodium detached signatures](https://doc.libsodium.org/public-key_cryptography/public-key_signatures), verifies a complete image in PSRAM and reads the new flash contents back before switching. Unknown layouts, bad boot records, earlier versions, key mismatches and missing recovery checks fail closed. Only the first successful display, card mount, fonts, button task and fallback checks permit a trial to be confirmed. The 45-second timer starts in setup. Earlier faults still require bootloader recovery. Trust is relative to the currently installed firmware. There is no provisioned secure boot, hardware anti-rollback or remote signing-key rotation here.
