# Folio OS update roadmap

**Launch with USB. Wireless firmware updates can wait.** The first priority is a guided way to install and update Folio on the supported X4 Classic from a computer. A Relay account, phone and terminal should all be optional.

| Milestone | Status | Release condition |
| --- | --- | --- |
| [Python USB installer](README.md#before-connecting-a-reader) | Experimental | Validate the published utility and its recovery flow on a spare Classic. Keep it available for support. |
| [Browser check and backup](installer/README.md) | Read-only preview | Validate the USB handshake, two flash reads and a reopened private copy on physical hardware. |
| [Browser install and update](installer/README.md#qualification) | First install, update and restore simulated | Qualify a factory image, signed releases, repeat upgrades and interrupted-write recovery on a spare Classic before enabling writes for users. |
| [Android with a USB cable](installer/ANDROID.md) | Feasibility only | Check USB host support, phone power, permissions, serial access and recovery with the same safety checks. |
| [Wireless firmware updates](core/ota/README.md) | Post-launch research | Prove safe migration and automatic rollback on a spare reader of the same revision. |

## What the web installer should feel like

Give **Install or update Folio** a public page on getfolio.org. Link to it from **Devices → Classic → Reader software** in the web library. Keep **Sync content**, **Update Android** and **Update reader software** separate. Books, articles and reading places can still sync wirelessly on Daily.

1. **Connect my X4 Classic.** Ask the owner to confirm the label, back up and remove the microSD card with the reader off, then plug in a USB data cable. Open the browser's device picker on click. Request download mode once for the selected reader. Show button instructions only if needed. Never ask the owner to pick a firmware file, partition or address.
2. **Check for updates.** Identify the board and installed edition. Show the installed version, proposed version and release notes. Keep Daily or Paper on upgrades. If current, say so and stop. Offer a separate first-install path only for a recognised factory image. A chip ID alone cannot distinguish the Classic from a Pro.
3. **Save a recovery copy.** The owner chooses a private folder on their computer. Save two matching reads as one verified 16 MiB backup plus a device-bound record and install plan. Reopen and verify the saved files before enabling a write. Never send the backup or reader identity to a server. The microSD card needs its own backup.
4. **Update Classic.** Show the exact version change and require a deliberate confirmation. Fetch and verify the complete release before writing. Show progress through writing and verification. Warn the owner to keep the tab open, computer awake and cable connected.
5. **Verify and restart.** Compare the entire flash with the expected result, then restart and check the running version. Distinguish a verified write from a confirmed boot. If the browser loses the port, show how to reconnect or check **About** on the reader. Never repeat a write automatically.

## What has to work before release

- Start with desktop Chrome and Edge on a secure, dedicated installer page. Use [Web Serial](https://developer.chrome.com/docs/capabilities/serial) and assess [Espressif's JavaScript loader](https://espressif.github.io/esptool-js/docs/classes/ESPLoader.html) against the [existing checks](folio-install.py). Bundle pinned dependencies. Keep analytics, third-party scripts and Relay credentials out of the installer. Offer a clear fallback when a browser cannot access USB or verify a local backup.
- Match the [Classic safety checks](core/CLASSIC-SAFETY.md). Verify a signed release manifest, the intended board, edition, version and image before enabling **Update**. Refuse unknown layouts, incompatible images, bad signatures, unstable reads and a different device after reconnect.
- Replace only the intended application bytes in app0. Preserve the final write-block tail, bootloader, partition table, boot records, settings, device links and factory resources. The original layout has no automatic rollback. USB recovery is essential.
- Test first install and a second update in both editions on a spare Classic. Check books, positions, Wi-Fi and pairing after restart. Test a closed tab, lost cable and interrupted write, then restore from that device's backup. Publish only the browser and OS combinations that pass. Keep recovery instructions and tools available offline.

## Later, wireless firmware

Keep the lab build separate from the installer. The second slot on the tested Classic holds factory resources. A one-time USB migration would need to create room for two bootable copies without overwriting those resources. Before offering it, prove USB restoration, power-loss recovery during migration, successful updates in both directions and automatic rollback after a bad boot. Follow the [hardware test plan](core/ota/README.md) on a spare Classic. If safe recovery cannot be demonstrated, keep shipping USB updates.
