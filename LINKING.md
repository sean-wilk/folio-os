# Connect a Classic to your library

Folio Daily 1.5.4 development builds support reader sign-in with a matching hosted Relay. Paper stays offline. You can also use Daily without an account and read from the card.

## Link with a phone or computer

1. On the Classic, choose **Menu → Folio Relay → Sign in to Folio**. You can also get there from **Read → Reading tools → Folio Relay**. Charge above 20% first.
2. If the Classic asks for Wi-Fi, save a 2.4 GHz network once using the steps below. Otherwise, scan the QR with your phone’s camera. On a computer, open **library.getfolio.org/link** and enter the ten characters from the reader. You can also choose **Devices → Enter code** in the hosted library. The code lasts five minutes.
3. Sign in to your existing Folio library if asked. Check the account and code before choosing a destination. Use **Primary Classic** for your main reader. For a different device, choose **Add a new reader** and give it a name. Additional readers receive deliveries only.
4. Choose **Send link**. Both screens should now show the same six characters. On the Classic, check that the address is **library.getfolio.org**. Choose **Approve** only if the address and all six characters match your own library. Otherwise choose **Decline**.
5. Wait for **Classic linked** on the reader. Send a title from **Library** to that reader. Choose **Check now** on the Classic, then refresh **Devices** to see its first Wi-Fi check. **Menu → Updates → On wake** lets Daily collect a queued item when it wakes. You can leave the phone behind.

Only use a code from the Classic you have in hand. Treat the screen as private. The QR identifies a temporary reader key. The browser sends the encrypted reader link when you choose **Send link**. The reader stores it when you approve. Your password stays off the reader. Linking does not turn on sharing of your card contents.

**Changing libraries** replaces the saved reader link upon approval. Books already on the card stay there. A previous library’s queue and hosted files stay in that library. A paused reader stays paused until you choose **Resume Relay**.

## Save Wi-Fi on the Classic

Daily 1.5.4 remembers up to six personal 2.4 GHz networks. A network already saved on the Classic stays available after upgrading. No account or phone is needed to add another.

1. Open **Menu → Wi-Fi**. In the older Classic layout, open **About → Sync → Wi-Fi networks**.
2. In **Nearby**, use the bottom arrows to highlight your router or hotspot. Choose **Enter password**. Use the side keys to move between rows, the bottom arrows to move across and Select to add each character. **Delete** removes a character. Back cancels.
3. From the top row, press the upper side key to reach **Join and save**. Select it. Folio saves the password after joining Wi-Fi. This checks the connection to the router. You can check internet access separately with **Folio Relay → Check now** on a linked reader.
4. Use either side key on the network list to switch to **Saved**. Select a network to try it first, change its password or forget it. To make room when all six slots are full, forget one. Forgetting the last network also removes any associated Daily Brief key. The Relay link and books stay in place.

Folio connects when a download, sign-in or sync needs Wi-Fi. It tries visible saved networks in the order shown, within a single time budget, then turns the radio off. It does not continuously scan in sleep. The list shows up to 24 nearby names. Choose **Scan again** after moving or turning on a hotspot. If your phone hotspot is also on at home and you want the router first, select the router and choose **Join and use first**.

Use a password-protected personal network with an 8–63 character printable ASCII password. Select the 2.4 GHz or compatibility option on a hotspot. Open networks, browser sign-in pages and enterprise logins are unsupported. A hidden network can be sent from a companion and should be the first choice. A network supplied in a self-hosted card file stays specific to that Relay file.

Networks are identified by name. An updated password for the same name replaces the previous one. The Classic stores these settings in its internal flash. Treat full flash backups as private. Older firmware reads only the single-network format. Keep a pre-upgrade backup if you plan to downgrade.

### Use a phone or computer instead

Use **Menu → Sync phone → Connect phone** on the Classic. When the companion sends a new network name, the reader keeps the others. This route saves settings immediately. Use **Menu → Wi-Fi → Saved** on the Classic to test them.

- In Folio for Android, use **Reader → Wi-Fi & clock**.
- In desktop Chrome, open the unlocked library and choose **Devices → Nearby transfers and Wi-Fi setup**. Connect to the Classic over Bluetooth, check the digits on both screens, then open **Reader Wi-Fi**.

Once the Classic shows **Wi-Fi saved**, return to **Folio Relay** and choose **Sign in to Folio**. You can finish sign-in in a browser without Bluetooth. If you use a separate personal Daily Brief feed, check its settings before replacing the network. Saving Wi-Fi from the standalone web companion can clear a previous feed key.

## Other ways to connect

For self-hosting or an older build, open your own library over HTTPS. The hosted sign-in code only links to the hosted service. A browser-only collection stays on that browser.

- **Bluetooth**. On an unlinked Classic choose **Folio Relay → Link with Bluetooth**. On older builds this may say **Set up**. To replace an existing link, open **Menu → Sync phone → Connect phone**. In desktop Chrome choose **Bluetooth or SD** for the reader under **Devices**. In the standalone companion use **Reader → Link Classic to Relay**. Compare the digits, send the link and approve the correct hostname on the Classic.
- **Card**. Export the private reader file and power the reader off before putting it at `/Folio/relay.json`. Keep the file on the card. It contains keys and may contain Wi-Fi details. A link saved on the reader takes priority. Never put an account recovery file on the card.

## If you’re stuck

- **Expired or cancelled code**. Choose **Retry** or reopen **Sign in to Folio**. If a new name was reserved, reuse it in the same tab or remove the unused entry in **Devices**.
- **Browser can’t confirm**. If the Classic already says **Classic linked**, choose **Check now** and refresh **Devices**. If it still shows a comparison you can’t verify, choose **Decline**. A successful link and an item receipt are separate.
- **Asked to unlock**. A password-protected library normally opens with your password in a new browser. An older library may need its original backup once. After a password reset, use a previously trusted browser, a recovery code or the original backup. Keep your recovery method private.
- **No sign-in option**. Check that you have the Daily build with reader sign-in and a matching hosted service. The QR under **Sync phone** opens the companion for Bluetooth setup.

## Check one reading place

In the hosted library, open **Devices → Sync settings → Reading sync** and allow reading progress. On the primary Classic turn a page in a book, then go Back to save your place. In **Menu → Folio Relay → Reading sync**, enable **Reading places** and choose **Sync now**.

This shares positions for matching editions. Article titles are a separate choice. See [reading sync and conflicts](core/MOBILE-LIBRARY.md) for what happens if you read on two devices before syncing.
