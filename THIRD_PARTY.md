# Dependency and attribution record

This is a source project. Folio's original work is GPL-3.0-only, as stated in [README](README.md) and [LICENSE](LICENSE). Separate upstream material retains its original terms. No platform linking exception is granted by this source release.

## Included material

- Daily uses the Latin subset `core/assets/brief.ttf`. Copyright 2022 The Noto Project Authors. The [font recipe](core/assets/README.md) identifies its source and modifications. The font remains under the [SIL Open Font License 1.1](core/assets/OFL.txt).
- The unchanged third-party licence texts and credits in [LICENSES](LICENSES/) document the components listed here. They do not relicense Folio.

## Device build inputs

The build obtains the following from upstream. No SDK checkout, hardware dump or compiled app is included in this archive.

| Component | Source and version | Terms and notes |
| --- | --- | --- |
| FreeInk SDK | [4aee76c9](https://github.com/Free-Ink/freeink-sdk/tree/4aee76c9d865acfadceb27cd3d44c725b46d9f57) | [MIT](LICENSES/FreeInk-MIT.txt) and [NOTICE](LICENSES/FreeInk-NOTICE.txt) including Open X4. Only modules selected in [platformio.ini](core/platformio.ini) are requested. The optional EPDiy submodule is not selected for this board. |
| Book support | [FreeInkBook dependencies](https://github.com/Free-Ink/freeink-sdk/tree/4aee76c9d865acfadceb27cd3d44c725b46d9f57/libs/book/FreeInkBook/third_party) | [Expat](LICENSES/Expat.txt), [miniz](LICENSES/miniz.txt), [libunibreak](LICENSES/libunibreak.txt), [pngle](LICENSES/pngle.txt), [TJpgDec](LICENSES/TJpgDec.txt), [stb](LICENSES/stb_truetype.txt), [hyphenation](LICENSES/hyphen-patterns.txt) and [Unicode](LICENSES/Unicode-3.txt) |
| Font support | [FreeInkFont](https://github.com/Free-Ink/freeink-sdk/tree/4aee76c9d865acfadceb27cd3d44c725b46d9f57/libs/font/FreeInkFont/third_party) and the SDK's DejaVu Sans test fixture | [FreeType License](LICENSES/FreeType-FTL.txt), [stb](LICENSES/stb_truetype.txt) and [DejaVu](LICENSES/DejaVu-LICENSE.txt) |
| SdFat | [2.3.1](https://github.com/greiman/SdFat/tree/2.3.1) | [MIT](LICENSES/SdFat.md) |
| ArduinoJson, Daily only | [7.4.2](https://github.com/bblanchon/ArduinoJson/tree/v7.4.2) | [MIT](LICENSES/ArduinoJson.txt) |
| Board platform | [pioarduino 55.03.311](https://github.com/pioarduino/platform-espressif32/releases/download/55.03.311/platform-espressif32.zip) | The platform selects the toolchain, framework and build scripts. |
| Arduino-ESP32 | [3.3.11 source](https://github.com/espressif/arduino-esp32/tree/3.3.11) and [framework package](https://github.com/espressif/arduino-esp32/releases/download/3.3.11/esp32-core-3.3.11.tar.xz) | The framework declares LGPL-2.1-or-later with separate component terms. See [LGPL 2.1](LICENSES/LGPL-2.1.txt) and [LGPL 3](LICENSES/LGPL-3.0.txt). |
| Prebuilt ESP-IDF libraries | [3.3.11 package](https://github.com/espressif/arduino-esp32/releases/download/3.3.11/esp32-core-3.3.11-libs.tar.xz), package version `5.5.5+sha.b774170ff46`, [IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5), [Espressif build scripts](https://github.com/espressif/esp32-arduino-lib-builder) | [Apache 2.0](LICENSES/Apache-2.0.txt) and individual component licences. [Framework, IDF and toolchain notices](LICENSES/IDF-platform.txt) include FreeRTOS, lwIP, mbedTLS, WPA supplicant, Newlib, NimBLE, TinyCrypt and the GCC Runtime Library Exception. |

Portions of this software are copyright © 1996–2026 The FreeType Project (www.freetype.org). All rights reserved.

### Precompiled Espressif components

The following ESP32-S3 static libraries are supplied as binary archives upstream. The pinned sources below identify where to retrieve them. The upstream repositories carry Apache-2.0 licences. Their archives do not supply the preferred source for modifying the radio code.

- Both profiles reference [coexistence](https://github.com/espressif/esp-coex-lib/tree/79e618f033e926d134decc6d95bb1b1850bd032c/esp32s3).
- Daily additionally references [Wi-Fi](https://github.com/espressif/esp32-wifi-lib/tree/22bb3517b08760ed43b889013f8a122db0d46da0/esp32s3), [PHY](https://github.com/espressif/esp-phy-lib/tree/59c1234e929212aec0fdda75769b759951235536/esp32s3) and the [Bluetooth controller](https://github.com/espressif/esp32c3-bt-lib/tree/0a08c4b32f3666003080b662a1a61794da24ff0f/esp32s3).

The source tree enables local compilation. Anyone contemplating distribution of a linked binary should separately check the [GPLv3 corresponding source obligations](LICENSE), framework source and relinking requirements, licences of every linked component and required installation information. These dependency links alone do not establish permission to redistribute a combined executable.

## Host-only tools

The Python launcher and build scripts use installed Python 3.12, [pioarduino 6.1.19](https://pypi.org/project/pioarduino/6.1.19/), [pyelftools 0.33](https://pypi.org/project/pyelftools/0.33/) and [esptool 5.7.0](https://pypi.org/project/esptool/5.7.0/). Node.js generates the scenes and pairing code using [qrcode 1.5.4](https://www.npmjs.com/package/qrcode/v/1.5.4) under the [MIT licence](LICENSES/qrcode.txt). Exact npm package versions and integrity values are recorded in [package-lock.json](package-lock.json). The tools and their downloaded dependencies are installed separately.

## USB implementation references

The optional [browser preview](installer/README.md) has its own [dependency lock](installer/package-lock.json). It bundles [Espressif esptool-js](https://github.com/espressif/esptool-js) under Apache 2.0, esp-flasher-stub under Apache 2.0, atob-lite under MIT and pako under MIT and zlib. The build writes corresponding notices to `out/installer/NOTICES.txt`. esbuild and Playwright are local development tools.

The installer checks the application framing against the [ESP32-S3 image format](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/firmware-image-format.html). OTA records are checked against the [Espressif OTA record utility](https://github.com/espressif/esp-idf/blob/v5.5.5/components/app_update/otatool.py), [slot selection](https://github.com/espressif/esp-idf/blob/v5.5.5/components/bootloader_support/src/bootloader_utility.c) and [OTA states](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/ota.html). No OTA records are written.

## Optional wireless update lab

The isolated A/B build uses the [Espressif libsodium component](https://components.espressif.com/components/espressif/libsodium) from the pinned Arduino-ESP32 libraries. The package lock for ESP32-S3 identifies version `1.0.22~1`. Host checks link to a separately installed copy of [libsodium](https://github.com/jedisct1/libsodium). Neither its sources nor lab binaries are distributed by this repository.
