# Classic 1.6.0-public-dev

Read and Today stay available offline. This build targets the X4 Classic only. Keep the application image separate from all boot and factory data. [The update preflight](RELEASE-PREFLIGHT.md) is an offline operator check. Standard builds have no OTA write path. See the [separate wireless update lab](ota/README.md).

## Keep books in Relay

In the web library, open **Devices** and choose your main reader. Android’s **Readers and book sync** opens the same controls in a browser. The web library is where you grant the reader access. The Classic can pause or narrow that permission and resume it later.

| Book sync | What goes to Relay |
| --- | --- |
| **All books** | Back up the title list and supported EPUBs on the card. On wake, download new books added to Relay from the 1.6 web library and Android companion. This is the starting choice for a new main reader linked by QR. |
| **Selected books** | The title list and only the EPUBs you choose. On the Classic use **Folio Relay → Book sync → Choose a book**. |
| **Off** | No new book uploads from this reader. You can still send it individual deliveries. |

For an existing link, keep the link and choose **All books → Save book sync** on the web. On the Classic, choose **Menu → Folio Relay → Check now** on Wi-Fi. Open **Book sync → All books → Confirm** when prompted. Allow the first scan to finish. Older or unconfigured links keep the previous **Share books** controls until the first settings update arrives. Additional named readers have their own delivery queues and receive only the files you send them.

**Waiting for reader** means the choice is saved in Relay. **Confirmed on reader** means the reader has acknowledged that choice. Check **Library** for actual copies. A title in the card list alone is not a stored EPUB. Once confirmed, new EPUBs you add to the Relay library on the web or Android queue automatically for this reader. Choose **Cloud only** when adding a book to skip delivery. For older or cloud-only titles, choose **Book sync → Browse Relay** or send them from Library. Imports kept only on a phone or browser stay there. Changing sync mode never erases your card or removes copies from Relay. Reading places and article titles have separate controls.

**Check now** collects a waiting delivery first. Check again for the book scan once deliveries and manually queued backups have cleared. A full pass compares file contents, including books with different names. A Wi-Fi session lasts up to three minutes. Repeat **Check now** to resume after an interruption. A partial book starts again from its beginning. With **On wake**, a background check considers one book at a time. An unchanged shelf waits at least 15 minutes between checks and six hours after reaching the end. These intervals apply to book scans only.

The scan uses the reader’s indexed bookshelf. It skips unreadable files, non-EPUBs and EPUBs over 16 MiB. A partial index or a shelf over 500 entries needs attention. The title list is limited to 64 KiB. Your Relay storage allowance also applies. A local receipt file in **/Folio** records up to 2,048 distinct copies per library without titles or filenames. If a confirmed card original is later removed from Relay, the reader keeps that original without automatically uploading it again. Use **Choose a book** to restore it. Removing that receipt file, changing cards or deleting a copy before the reader has recorded it can cause another upload. If the receipt file is damaged or full, use **Selected books** until the card history is resolved.

## Remove a book

- **Book menu → Remove from device** removes the open EPUB from this Classic after confirmation. The initial selection keeps the book. For several titles, open **Reading tools → Remove books**. Check that a backup exists first. These actions leave any existing Relay and phone copies intact.
- **Delete synced copies everywhere** in the web library cancels deliveries and removes the Relay copy. A main Classic on 1.6 with **All books** or **Selected books** checks for removals during an idle queue check. It moves up to one matching managed download per check to `/Folio/Removed/` on the card. The file still occupies space. To recover, copy the file off the card and rename it with an `.epub` ending.
- Earlier downloads, sideloaded originals, files changed on the card and additional delivery-only readers stay untouched. A removal requires a matching receipt from the same link, an authenticated request for the same item and verification of the complete file. A lost receipt or an interrupted transfer can leave the book on the Classic.

## Tidy the article inbox

On the Classic go to **Read → Articles** and press either side key, or choose **Read → Reading tools → Manage articles**.

1. Choose **Archive older than 7 days** to review a list. Use the arrows to see all its pages. **Back** cancels. **Archive** hides the listed stories on this Classic, including unread ones. There is no automatic deletion.
2. Choose **Restore archived articles** to review and return all hidden stories, including their saved places. Archiving keeps the files on the card. It leaves the phone and Relay copies alone.
3. To free space instead, choose **Delete selected articles**, mark titles and review the count before confirming. This deletes those copies from this Classic. Restore any archived articles you want to delete first.

An exact repeat delivery of an archived Relay story stays archived. **Read** shows **ARCHIVED** beside Articles. Open Articles and press a side key to review and restore the archive. A new delivery with changed text or credits can show up as a separate article.

The seven days run from the save timestamp on the sending device. A story can be older than the date it arrived on the Classic. The current article, pictures, legacy rotating clips, incomplete transfers and unrecognised dates stay out of this archive action. Sync the clock first if asked.

## Sync article titles and reading places

The main Classic exchanges saved EPUB places with the web reader and an authorised Android companion over Relay. Android needs a library link with two-way reading permission. An existing view-only link stays view-only. To read a book stored only in Relay on Android, also allow downloads. Additional reader links accept deliveries only. A delivery-only reader identifies itself after its first queue check. It can receive and acknowledge its own books and articles, but cannot publish a card inventory or use reading sync. Paper stays offline.

1. In the hosted web library, open **Devices → your main reader → Articles and reading progress**. In the standalone companion, open **Reader → Reading sync** and allow the information you want to share.
2. On the primary Classic, open **Read → Reading tools → Folio Relay → Reading sync**. Choose **Article titles**, **Reading places**, or both. Each starts off and needs its own confirmation. The previous **Share books** setting covers book titles and opening order only.
3. Choose **Sync now** for the initial scan and leave the reading screen closed. A full check uses the linked Relay, saved Wi-Fi and more than 20% battery. **Article titles** replaces the shared list with the current card’s titles. It does not upload article bodies, pictures, authors or URLs. To read an article on the web, keep a copy of that article in Relay.
4. For ordinary use, leave **Menu → Updates → On wake** enabled. Each Wi-Fi check collects one waiting delivery. After the reader confirms an EPUB, it also checks that book’s reading place if you allowed it. A progress failure leaves the downloaded book in place. When there are no outstanding deliveries or manual backup requests, a check compares other reading places. **Last Relay check** and **Reading sync → Last full check** distinguish a successful check from a complete reading comparison. The reader does this work after startup. Turning off automatic checks leaves **Sync now** available.
5. To resume, close the article or book before syncing. Open the same edition on the reader. A shared bookmark can point partway through a page. The Classic opens the containing page and preserves the exact offset if you resize the text or close without turning. Complex publisher layouts can produce slightly different character offsets on other devices. Reading history, reading-time statistics, home-screen order and the selected book remain local.
6. If both copies changed, **Reading sync → Review changes** compares the two positions. **Decide later** leaves them separate. **Keep Classic place** or **Use Relay place** compares the same edition, both positions and the shared revision before updating. If several items conflict, resolve one at a time. A new check reconstructs outstanding conflicts after sleep.
7. Turn each choice off on the reader to stop future sharing. Revoke it on the web to remove that report. Disconnecting clears the local grant. Changing the origin, token or library key prevents a previous grant being reused. Saved books, articles, places and sync records remain on the unencrypted card.

### Bounds and failure handling

- An automatic pass budgets up to 100 indexed articles, 8 MiB of article data, 150 library entries and normally 8 MiB of EPUB hashing. A recently opened book gets priority. A cursor rotates through deferred books on subsequent wakes. A single larger EPUB up to 16 MiB can use a turn by itself. **Sync now** runs a full comparison. If only a book exceeds the remaining byte budget, the reader keeps its previous shared place and can sync smaller verified editions.
- A damaged article index, missing article or over-budget inbox skips the whole article report and its places for that check. EPUB places can still sync independently. An empty card or unfamiliar list cannot replace the previous report in the background. A manual **Sync now** can replace it. Title publication and progress are independent requests and may succeed separately.
- A single report supports at most 1,000 distinct editions and 256 KiB on the wire. Each upload needs a complete authenticated report. Remote-only positions survive local deletion, partial book checks and edits to unrelated items. There are no automatic position deletions. Two local copies with different marks for the same digest require resolving the duplicate on the card.
- The existing Wi-Fi session has a 180-second ceiling. Large scans, low memory or interrupted writes can require another check. Book hashing reads one 16 KiB block per foreground poll. Article validation processes one article per poll. Saving many places can still delay a check. Desktop tests do not measure physical latency or battery use.
- The reader detects changes to indexed content and changes made through its UI. Keep the card inserted and avoid edits from another host during a check. Local page and anchor records use existing alternating writes. A power loss can interrupt a multi-record update. Retry after checking the card. Last-synced positions are recorded separately for each edition and link.

## Review a book for backup

On a configured reader, **Reading tools → Folio Relay → Book sync → Choose a book** shows the selected EPUB, the encrypted storage required and a choice of **Back up now** or **Queue for Wi-Fi**. The owner must allow book uploads on the web. Title updates require a separate action on the reader and start off. Neither option opts future files into backup.

**Queue for Wi-Fi** checks one selected file in 16 KiB blocks. Back cancels during checking. The reader keeps up to four reviewed EPUBs of at most 16 MiB each. It saves path and content fingerprints, lengths and the link binding in local preferences. Only indexed card entries can be chosen. A normal Relay check delivers incoming items first. When none are waiting it can upload one queued book. With automatic checks disabled, use **Check now**. Pausing Relay holds the queue. Disconnecting or changing the link clears it. **Backup queue** lists waiting books, the total room required and actions to remove the first book or clear the queue. These actions leave all saved copies intact.

After a reboot or interrupted transfer, the reader retries from the start of that book. It rechecks the file before upload. A missing or changed book, denied permission, full library or conflicting ID pauses the queue. Review the first item and remove it before continuing. A lost receipt can cause a duplicate response even after success. Check the saved copy in Relay before trying again.

## Current wire format

FCS1 is an AES-GCM protected UTF-8 snapshot capped at 64 KiB including the four-byte marker, 12-byte nonce and 16-byte tag. The 44-byte associated data begins with folio.classic.shelf/1 and is zero-padded. Records now contain book labels and opening order. Both legacy position fields are zero. Older snapshots can retain the last section and page until replaced or revoked. Revoking title access on the server removes the saved list. Disable updates on the reader as well to stop future attempts.

This branch withholds known incomplete indexes, lists over 500 entries and records exceeding the byte budget. It also skips empty lists during automatic checks. A SHA-256 digest over the link binding and complete plaintext suppresses unchanged titles across warm wakes only after Relay acknowledges the list. This is a local optimisation. The existing service replaces one opaque snapshot per library on arrival. Older clients can still publish partial lists and a delayed complete list can supersede newer titles. Neither case deletes a book.

FCL1 returns up to 500 retained EPUB identifiers with their encrypted FOL1 headers. The online catalogue stays in memory. Choosing a book requests an ordinary delivery ticket for that item. Signed-in owner permissions, expiry and holds are checked by Relay. The request never consumes a different queue item. Uploads hash a selected book twice, seal blocks using FOL1 and publish only a complete request. A retry targets the same backup ID. Android Bluetooth transfers instead use a durable one-book partial on the card and the remembered device session.

### Article credits

In 1.6 the FOL1 manifest for an article can include an optional seventh field, `source`, alongside `author`. It contains the publisher hostname only, with up to 48 ASCII characters. It is displayed as text. The reader never fetches this address. The six-field format still works. To deliver new articles with a separate publisher, update the receiving Classic before sending from a 1.6 client. Older receivers reject the extra field.

### Reading reports

The reader checks `GET /v1/reader/reading` with its device credential. The server returns compact JSON with unsigned 32-bit `articles` and `progress` revisions. Zero disables a scope. `GET /v1/reader/progress` returns either its encrypted report or HTTP 204 when empty. Primary readers publish binary reports to `PUT /v1/reader/articles` and `PUT /v1/reader/progress`. Delivery-only readers use the existing queue and receipt endpoints. The server communicates their role through `X-Folio-Role: delivery`.

Each report starts with the four ASCII format bytes and a big-endian uint32 next revision. These eight bytes are associated data for AES-256-GCM with the existing library key. A 12-byte random nonce, ciphertext and 16-byte tag follow. HTTP 204 confirms acceptance or an identical retry. HTTP 409 requires another comparison. The server sees scope, revision, size and timing. Titles and places are encrypted.

The UTF-8 plaintext starts with the format and a newline. Each following record ends with a newline.

| Format | Record | Meaning |
| --- | --- | --- |
| FCA1 | `sha256\|title` | One title per article digest. Split at the first vertical bar. |
| FCP1 | `kind\|sha256\|section\|page\|anchor` | One position per edition with a saved place. No title, filename, timestamp or device name. |

The ID is lowercase SHA-256 of the original EPUB bytes (kind B) or exact joined UTF-8 article text (kind A). EPUB section and page are one-based. Its anchor is the zero-based character offset within the section. Article section is always one, and its anchor is a zero-based UTF-8 byte offset. Article page zero means the sender did not know the pagination. Section and page fit uint16. Anchor fits uint32. The reader compares section and anchor, since changing text size can move the page number without changing the place.

An accepted position becomes the common baseline. A change on one side updates the other. When both change or two existing marks have no shared baseline, the reader preserves both until a decision. A changed revision invalidates a pending decision. The browser can write an article bookmark without changing book places.

## Verification

Follow the tests in [the build guide](../README.md). Relay needs a compatible external service. The standalone source distribution does not include the private service or its integration tests.
