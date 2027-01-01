# Firmware compatibility and update safety

**Standard X4 Classic builds use USB only.** A [separate 1.6 lab build](ota/README.md) exercises a proposed two-bank layout. It is unqualified for physical installation. The Updates menu controls content delivery. No Relay response can install software or change the boot slot.

## Evidence for the board boundary

These findings use [the pinned FreeInk SDK](https://github.com/Free-Ink/freeink-sdk/tree/4aee76c9d865acfadceb27cd3d44c725b46d9f57) and the recorded development hardware profile. SDK support for a panel or board does not establish a tested Folio build.

| Reader | Evidence | Decision |
|---|---|---|
| [X4 Classic](https://github.com/Free-Ink/freeink-sdk/blob/4aee76c9d865acfadceb27cd3d44c725b46d9f57/docs/xteink-x4c-support.md) | ESP32-S3, 16 MiB flash, 8 MiB PSRAM. Digital buttons and no touch or frontlight. Display DC, reset and busy are GPIO 14, 10 and 18. The SDK probes SSD1677, UC8179 and UC8279 panels. | The only build profile. The board and display geometry are compile-time checks. Test panel batches and physical controls individually before claiming compatibility. |
| [Original X4](https://github.com/Free-Ink/freeink-sdk/blob/4aee76c9d865acfadceb27cd3d44c725b46d9f57/libs/hardware/BoardConfig/include/BoardConfig.h) | ESP32-C3, ADC ladder keys. Different CPU family, storage path and memory budget. | Requires an independent port, including a new memory budget for fonts, layout, book cache and radios. No Classic binary. |
| [X4 Pro](https://github.com/Free-Ink/freeink-sdk/blob/4aee76c9d865acfadceb27cd3d44c725b46d9f57/docs/xteink-x4pro-support.md) | ESP32-S3 with GT911 touch and dual frontlight. Display DC, reset and busy are GPIO 18, 14 and 6. GPIO 6 powers the SD card on Classic. The documented Pro sample boots app1 and holds another variant in app0. | Requires a separate board profile, touch navigation, power and storage validation, and its own recovery proof. No Classic binary. |

## Why standard builds block wireless installation

The [Classic table](../firmware/partitions.csv) labels app0 at `0x10000` and app1 at `0x7f0000` as OTA slots of `0x7e0000` bytes each. The recorded Classic backup has a valid app in app0 and an **XTSF factory resource** in app1. Treat both as occupied. The identical-looking Pro partition layout has a different active image. Matching a table, checking the chip family or fitting the binary into a slot cannot establish that the other slot is writable.

The pinned Arduino core's `cores/esp32/esp32-hal-misc.c` normally confirms a pending image in `initArduino()`. Both profiles override its documented `verifyRollbackLater()` hook to defer that action and never confirm or reject an image. The build requires the strong override and checks the linked ELF for OTA writer and boot-selection entry points. These are regression checks on the application. They cannot attest to the bootloader or the state of a live unit. A device in a pending-verification or rollback state is outside this build's supported starting conditions.

A physical release must satisfy **all** of these conditions before an updater is enabled.

1. Identify the specific board and revision, chip, bootloader and security settings. Match the live partition table, both OTA records, current boot selection and the contents of both application slots. Require two verified compatible application slots, a preserved known-good fallback and no factory resources or other data in the proposed update target. Unknown, mismatched, pending or protected states block installation.
2. Verify a signed release manifest and image against a provisioned trust anchor, binding target board, profile, release version, image length and hash. Reject a downgrade, wrong board, modified file or development build. A SHA-256 sidecar alone proves no release authority.
3. Prove recovery for that exact device and layout with a verified private backup, a tested independent recovery route, interruption tests, boot self-tests and rollback to a previously working application. Require stable power and explicit owner approval for the installation.

The standard reader builds exclude the OTA writer. The separate USB utility requires an existing verified backup and matching hardware. Keep the bootloader, partition table, OTA records, calibration, NVS and factory resources intact. Never use a generated combined factory image or a generic upload target.
