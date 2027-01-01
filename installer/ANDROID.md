# Updating a Classic from Android

**Folio 1.6 still needs a USB data cable and a computer to install reader firmware.** The Android companion can update its own APK and sync content with Daily over Bluetooth. Neither action replaces the software that starts the reader. Paper stays offline.

## Could the phone replace the computer?

Yes, in principle. The closest fit for the existing Classic is a **wired Android installer**. A phone with [USB host support](https://developer.android.com/develop/connectivity/usb/host) can power the bus, detect devices and ask the owner for USB access. The [ESP32-S3 USB serial interface](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/usb-serial-jtag-console.html) supports flashing. A compatible data cable and possibly a USB host adapter would still be needed.

This requires new code in the APK. Start by testing detection, download mode, reconnect and two matching 16 MiB reads on a spare Classic. Save and reopen a private local recovery copy. Enable writes only after proving the same model, release and layout checks as the [desktop plan](../ROADMAP.md), including full readback and recovery from an interrupted write. Test phone lock, app termination, cable removal, permission loss and USB power changes on each supported setup.

## Could we remove the cable?

[Espressif supports transferring firmware over Bluetooth Low Energy](https://components.espressif.com/components/espressif/ble_ota). That requires a matching service on the reader. Sending the file is only one step. The Classic also needs a safe place to install and test it while keeping a working copy available.

On the [tested Classic layout](../core/CLASSIC-SAFETY.md), the second slot holds factory resources. Neither Bluetooth, Wi-Fi nor a file on the microSD card changes that. The [standard firmware excludes the wireless writer](../core/src/OtaDevice.h). The separate [lab installer](../core/ota/README.md) downloads over Wi-Fi and has no verified hardware rollback yet.

Keep wireless installation off the launch path. If a spare reader passes the [boot and rollback tests](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/ota.html#app-rollback), the proposed layout would still need a one-time USB migration. Then let Android offer an update and ask Daily to fetch it over Wi-Fi or a phone hotspot. The reader should verify the signed release and request confirmation before installing. Consider direct Bluetooth transfer later for offline use.
