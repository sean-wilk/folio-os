# Classic USB installer preview

Use **Try a demo** to install Folio on a fictional Classic. Then choose **Try an update** to see what an existing owner would see. Folio selects the software, backs up the reader and checks the result. To try recovery, open **What if the cable comes loose?** during review and choose **Simulate interruption**. This demo uses disposable signing keys, synthetic images and files in memory. No cable or account is needed.

The separate **USB** page is an experimental version check and backup utility. It can open a real port with your permission. It cannot install or restore firmware. No physical reader has been qualified with this build.

## Run locally

From the project root with Node.js 22 and npm, run

```sh
cd installer
npm ci --ignore-scripts
npm run build
npm test
npx playwright install chromium webkit
npm run test:browser
node preview.mjs
```

Open the printed loopback address in desktop Chrome or Edge. Add `demo.html` for the first-install simulator or `demo.html#update` for a reader already running Folio. The preview server serves just six static files from `out/installer`. Stop it with Ctrl+C. WebKit exercises the demo, fallback and mocked hardware in testing. It does not establish USB support.

## What a check does

1. Confirm the exact [button-only Classic model](../core/CLASSIC-SAFETY.md). A matching USB port alone cannot establish compatibility. Back up the microSD separately, power the charged reader off and remove the card.
2. Close any serial monitors and use a USB data cable. Select **Connect my X4 Classic** and choose the reader in the browser prompt. Never guess if multiple ports appear. The page requests one restart of that port into download mode. If the browser cannot connect, choose **Can’t connect?** and follow the button instructions. Manual retry skips the automatic restart.
3. The page checks the ESP32-S3 and memory settings. It loads an Espressif helper into temporary RAM, reads 16 MiB and checks the layout, boot records and application. A version label identifies a recognised Folio build. It cannot prove the origin of the installed code.
4. Choose a private, local folder on encrypted storage. Folio reads the flash again and compares every byte. It creates a new folder with `flash.bin` and `manifest.json`, then reopens both files to verify them. Keep the entire folder private. It may contain wireless credentials, device links and factory data. Do not upload it or place it on a synced drive.
5. Once disconnected, tap Reset once. Power off before reinserting the card. If the check stops early, keep any partial files separate. **Check a saved backup** checks a folder without USB. This proves consistency only. It cannot identify the physical reader.

The files use the [Python utility](../folio-install.py)'s `folio.usb/1` format. A backup by itself is insufficient to reverse an install. Recovery also needs the matching `install.json` produced before writing. The USB preview never creates that record.

## Qualification

The build checks both entry graphs. The USB page uses [Web Serial](https://developer.chrome.com/docs/capabilities/serial), local folder access and the pinned [Espressif loader](https://espressif.github.io/esptool-js/docs/classes/ESPLoader.html). Its loader allows only commands for identification, the RAM helper and readback. The demo has no serial adapter. Both pages exclude `write.mjs`. The separate qualification adapter has no public entry point. Do not add it to the site.

The simulation accepts one exact fictional factory image for a first install. A separate scenario validates a signed same-edition upgrade. Both check the exact pre-write bytes and preserve the final block tail. The simulator records the planned change and compares the full result. A verified readback cannot establish successful startup. Physical restoration is unproven.

Before release, qualify the read-only path against two independent reference reads on a spare Classic. Establish a trusted factory image list for first installs and a production key and release channel for upgrades. Test both editions, interrupted writes, manual recovery and startup according to the [roadmap](../ROADMAP.md). Record results by reader revision, OS and browser. Keep firmware writes disabled until these checks pass.

## Hosting

Serve only the six generated files over HTTPS without analytics, third-party code or a service worker. Keep them separate from authenticated Relay pages. Retain the page CSP and add a response policy of `frame-ancestors 'none'`, `Permissions-Policy: serial=(self)`, `X-Content-Type-Options: nosniff` and `Cache-Control: no-store`. Keep the exact corresponding source and notices available with each published build.
