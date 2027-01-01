# Offline Classic release checks

Run `node --test core/test/release-preflight.mjs` with Node 22. Tests generate an ephemeral signing key in memory and use fictional images. They require no reader, network, private backup or signing service.

The checker reads regular local files and prints JSON. **Every report says `otaEligible: false`.** It cannot install firmware or change the device. The two operations answer different questions.

## Does the package match a trusted release?

```sh
node core/tools/release-preflight.mjs verify /trusted/folio-public.pem daily 1.0.2-dev release.json release.sig application.bin
```

Provide the reader's known profile (`daily` or `paper`) and the highest trusted installed version. Keep that version and the pinned Ed25519 public key outside the downloaded package. The public key must be in canonical SPKI PEM format with LF endings. No production key is provisioned in this repo. The detached signature is 64 raw bytes over the exact UTF-8 manifest. Format the following fields in order using compact JSON with no final newline. These illustrative values do not represent a published release.

```json
{"format":"folio.release/1","board":"x4c","profile":"daily","version":"1.5.0","bytes":123456,"sha256":"0000000000000000000000000000000000000000000000000000000000000000"}
```

The version must have three decimal components, each 0–999999 without leading zeroes. Only the installed version may have a `-dev` suffix. The incoming version must be strictly newer by component. A stable release with the same numbers as an installed development build fails this check.

Exit 0 means the [signature](https://nodejs.org/docs/latest-v22.x/api/crypto.html#cryptoverifyalgorithm-data-key-signature-callback), metadata, [image framing](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/firmware-image-format.html), digest and embedded Folio identity agree. Exit 1 means the check failed. This offline check relies on the operator to supply trustworthy inputs. It cannot establish protected on-device version history, secure boot, code quality or the ability to boot.

## What occupies the two nominal app slots?

```sh
node core/tools/release-preflight.mjs inspect /private/reader-backup.bin "$RECORDED_BACKUP_SHA256"
```

Use the existing full 16 MiB backup and its independently recorded lowercase SHA-256 digest. Keep them private. Inspection requires a byte match for the Classic build's partition table. It classifies both slots without printing their contents or device identifiers. An application classification checks ESP32-S3 framing and checksum only. A valid report exits 2 for blocked hardware. A bad input or unrecognised table exits 1.

The documented Classic contains XTSF resources in app1. Preserve both slots. Even an apparently empty slot or a second framed application cannot prove the live board, boot selection, rollback support or recovery status. The [hardware safety requirements](CLASSIC-SAFETY.md) and [Espressif rollback checks](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/ota.html#app-rollback) remain open. This report does not enable installation or OTA. For the separate development USB process see the [installation guide](../README.md).

The separate [wireless update lab](ota/README.md) exercises a proposed partition layout and never makes a retail backup eligible.
