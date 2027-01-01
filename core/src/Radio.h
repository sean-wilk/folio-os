#pragma once
#include "ArticleTransfer.h"
#include "AutoSave.h"
#include "Bundle.h"
#include "CertificateDates.h"
#include "DayTransfer.h"
#include "Nearby.h"
#include "NearbyBook.h"
#include "PairTrace.h"
#include "PhoneInstall.h"
#include "PhonePacket.h"
#include "SyncPanel.h"
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <WiFi.h>
#include "WifiStation.h"
#include <atomic>
#include <esp_random.h>
#include <host/ble_store.h>
#include <mutex>

extern "C" const uint8_t _binary_x509_crt_bundle_start[], _binary_x509_crt_bundle_end[];

#if FOLIO_AB_LAB
#include "OtaTransfer.h"
#endif
#include "BookPull.h"
#include "RelayBackups.h"
#include "RelayPull.h"
#include "ActivationCrypto.h"
#include "ActivationTask.h"
#include <qrcode.h>
namespace core {
RTC_DATA_ATTR static PhoneCounts sleepCounts{};
RTC_DATA_ATTR static uint32_t lastMissedWifi;
RTC_DATA_ATTR static RelayExport::Revision sharedRevision{};

// Only the main loop touches the UI, SD card or saved network. The Wi-Fi task
// owns its response until finished. BLE callbacks only assemble one bounded
// frame.
class Radio : public BLECharacteristicCallbacks, public BLESecurityCallbacks, public BLEServerCallbacks {
  static constexpr const char* Service = "d8a8cb01-f116-42b6-bc9b-cf1c946ce13a";
  static constexpr const char* Write = "d8a8cb02-f116-42b6-bc9b-cf1c946ce13a";
  static constexpr const char* Status = "d8a8cb03-f116-42b6-bc9b-cf1c946ce13a";
  static constexpr const char* Policy = "d8a8cb04-f116-42b6-bc9b-cf1c946ce13a";
  static constexpr const char* WeatherBeacon = "d8a8cb05-f116-42b6-bc9b-cf1c946ce13a";
  static constexpr const char* Feed = "";  // Optional direct day-feed integration is disabled in the public build.
  static constexpr bool HasDayFeed = Feed[0] != 0;
  Preferences prefs;
  WifiProfiles network;
  struct WifiCheck {
    WifiEntry test;
    WifiSurvey survey;
    bool scanning = false, ok = false, phone = false;
    ~WifiCheck() {
      volatile char* p = test.password;
      for (size_t i = 0; i < sizeof(test.password); ++i) p[i] = 0;
    }
  };
  std::unique_ptr<WifiCheck> wifiCheck;
  BookPull filePull;
  RelayPull direct;
  std::unique_ptr<ActivationTask> activation;
  RelayBackups backups;
  uint32_t relayStart = 0, progressAt = 0;
  RelayPull::Step progressShown = RelayPull::Step::Wifi;
  BookJobs* queue = nullptr;
  BookShelf shelf;
  NearbyBook nearbyBook;
  BookReturn handoff;
  std::atomic<uint32_t> receiptReadAt{0};
  uint32_t relayReceiptAt = 0;  // protected by gate
  bool approvedBook = false, checkingShelf = false;
  std::atomic<bool> returnOnly{false};
  bool pullingFile = false;
  unsigned fileRetry = 0, percent = 0;
  std::atomic<unsigned> receivedStories{0};
  bool storage = false;
  BLEServer* server = nullptr;
  BLECharacteristic* policy = nullptr;
  BLECharacteristic* options = nullptr;
  BLECharacteristic* batteryLevel = nullptr;
  BLECharacteristic* relayCapability = nullptr;
  BLECharacteristic* wifiCapability = nullptr;
  // Set only for the selected network's foreground Bluetooth session.
  char wifiTarget[33]{};
  uint32_t wifiReplyAt = 0;
  uint16_t clockHandle = 0xffff;
  std::atomic<bool> setupOpen{false};
  bool skipRelay = false;
  bool shareNow = false, sendBook = false;
  bool wantCatalogue = false, wantTitle = false;
  bool readNow = false;
  struct BookRecord {
    uint8_t binding[32]{};
    BookSettings settings{};
  };
  bool storeBooks(SyncPanel& ui, const BookSettings& settings) {
    BookRecord record{}, check{};
    if (!storage || !RelayExport::binding(direct.config, record.binding)) return false;
    record.settings = settings;
    if (prefs.putBytes("book-mode", &record, sizeof(record)) != sizeof(record) ||
        prefs.getBytes("book-mode", &check, sizeof(check)) != sizeof(check) ||
        memcmp(&record, &check, sizeof(check))) return false;
    ui.bookSync = settings;
    return true;
  }
  void loadBooks(SyncPanel& ui) {
    ui.bookSync = {};
    BookRecord record{};
    uint8_t stamp[32];
    if (storage && prefs.getBytesLength("book-mode") == sizeof(record) &&
        prefs.getBytes("book-mode", &record, sizeof(record)) == sizeof(record) &&
        RelayExport::binding(direct.config, stamp) && !memcmp(record.binding, stamp, sizeof(stamp)) &&
        record.settings.consent >= BookMode::Off && record.settings.consent <= BookMode::All &&
        record.settings.pending <= record.settings.consent &&
        (!record.settings.remote.revision || record.settings.remote.valid()))
      ui.bookSync = record.settings;
    else if (ui.sharingTitles) ui.bookSync.consent = BookMode::Titles;
  }
  // Full catalogue reads are costly. Check a changed shelf immediately and
  // space out background passes over an unchanged shelf across deep sleep.
  struct ScanStamp {
    uint8_t shelf[32];
    uint32_t at, delay;
  };
  bool scanDue(uint32_t now) {
    ScanStamp seen{};
    const auto& shelf = direct.outgoing.revision;
    return !shelf.valid || !now || prefs.getBytesLength("book-check") != sizeof(seen) ||
           prefs.getBytes("book-check", &seen, sizeof(seen)) != sizeof(seen) ||
           memcmp(shelf.bytes, seen.shelf, 32) || now < seen.at || now - seen.at >= seen.delay;
  }
  ScanStamp scanning{};
  char bookProgress[72]{};
  unsigned shownBook = 0;
  bool titleConsent(bool set = false) {
    uint8_t stamp[32], stored[32];
    if (!storage || !RelayExport::binding(direct.config, stamp)) return false;
    if (set && prefs.putBytes("reader-list", stamp, 32) != 32) return false;
    return prefs.getBytesLength("reader-list") == 32 && prefs.getBytes("reader-list", stored, 32) == 32 &&
           !memcmp(stamp, stored, 32);
  }
  std::atomic<char> currentMode{'W'};
  std::atomic<uint32_t> dayRevision{0};
  std::atomic<bool> cancelPull{false};
  bool timed = false, reached = false, allSent = false;
  uint8_t delivered = 0;
  std::atomic<int> battery{-1};
  uint32_t lastSaved = 0, lastClockPoll = 0;
  static uint32_t utc() {
    const auto now = std::time(nullptr);
    return WallClock::stamp(now) ? uint32_t(now) : 0;
  }
  void stamp(char* dst, size_t n, uint32_t t, bool date = false) {
    std::tm local{};
    *dst = 0;
    if (WallClock::local(t, wall.zone, local)) strftime(dst, n, date ? "%d %b  %H:%M" : "%H:%M", &local);
  }
  struct Checked {
    uint8_t binding[32]{};
    uint32_t relay = 0, places = 0;
  } checked;
  void checkTimes(SyncPanel& ui) {
    stamp(ui.relayChecked, sizeof(ui.relayChecked), checked.relay, true);
    stamp(ui.reading.checked, sizeof(ui.reading.checked), checked.places, true);
  }
  void loadChecks(SyncPanel& ui) {
    Checked stored;
    checked = {};
    if (storage && ui.relayReady && RelayExport::binding(direct.config, checked.binding) &&
        prefs.getBytesLength("relay-checks") == sizeof(stored) &&
        prefs.getBytes("relay-checks", &stored, sizeof(stored)) == sizeof(stored) &&
        !memcmp(stored.binding, checked.binding, sizeof(stored.binding))) checked = stored;
    checkTimes(ui);
  }
  void saveCheck(SyncPanel& ui, bool places) {
    auto now = utc();
    if (!storage || !now || !ui.relayReady) return;
    checked.relay = now;
    if (places) checked.places = now;
    checkTimes(ui);
    prefs.putBytes("relay-checks", &checked, sizeof(checked));
  }
  void labels(SyncPanel& ui) {
    checkTimes(ui);
    stamp(ui.last, sizeof(ui.last), lastSaved, true);
    stamp(ui.expiry, sizeof(ui.expiry), ui.plan.until);
    stamp(ui.nextCheck, sizeof(ui.nextCheck), ui.plan.next);
    stamp(ui.observed, sizeof(ui.observed), ui.counts.at);
  }
  void savedAt(SyncPanel& ui) {
    auto now = utc();
    if (!now || now == lastSaved) return;
    lastSaved = now;
    prefs.putUInt("auto-last", now);
    labels(ui);
  }
  bool persist(SyncPanel& ui, const UpdatePlan& plan) {
    if (!storage || !plan.valid() || prefs.putBytes("auto-plan", &plan, sizeof(plan)) != sizeof(plan))
      return false;
    ui.plan = plan;
    currentMode.store(plan.mode());
    if (plan.mode() == 'O') {
      ui.counts = sleepCounts = {};
      if (fetching) {
        cancelPull.store(true);
        WiFi.disconnect(true, false);
      }
    }
    labels(ui);
    return true;
  }
  bool change(SyncPanel& ui, char choice) {
    auto next = ui.plan;
    if (choice == 'P') {
      if (!next.start(utc(), battery.load(), ui.nearby && WallClock::valid(wall.zone))) {
        ui.message =
            !ui.nearby ? "Enable phone updates on Android first." : "Check the clock and charge above 20%.";
        return false;
      }
    } else {
      if (choice != 'W' && choice != 'O' && choice != 'E') return false;
      next.end();
      if (choice != 'E') next.automatic = choice == 'W';
    }
    if (!persist(ui, next)) {
      ui.message = "Could not save. Try again.";
      return false;
    }
    ui.notice = {};
    ui.message = choice == 'P'    ? "Pocket is on. Leave phone sync on."
                 : next.automatic ? "On wake saved."
                                  : "Automatic updates are off.";
    previous = relay.since = millis();
    interval = relay.delay = 0;
    return true;
  }
  void updateRevision(uint32_t issued) {
    if (issued > dayRevision.load()) {
      dayRevision.store(issued);
      prefs.putUInt("auto-day", issued);
    }
  }
  std::mutex gate;
  // Callbacks and the main loop share the peer record under gate. No user data
  // in advertising.
  RememberedPhone remembered{}, candidate{};
  bool newPairing = false, passive = false, clockAccepted = false;
  NearbyWindow relay;
  char wifiState = 'U';  // unconfigured, linked, saved, failed, expired
  bool openManual = false;
  uint32_t manualAt = 0;
  bool restored(const ble_gap_conn_desc* desc) const {
    return desc && remembered.restored(secure(desc), desc->sec_state.bonded, newPairing,
                                       desc->peer_id_addr.type, desc->peer_id_addr.val);
  }
  bool storePhone(SyncPanel& ui, RememberedPhone next) {
    if (!storage || prefs.putBytes("phone", &next, sizeof(next)) != sizeof(next)) return false;
    const bool samePhone = remembered.same(next.type, next.address);
    remembered = next;
    ui.remembered = next.valid();
    ui.mask = Delivery::scope(next.mode);
    ui.nearby = ui.mask != 0;
    ui.counts = sleepCounts = {};
    if (ui.plan.active() && (!samePhone || !ui.nearby)) {
      auto plan = ui.plan;
      plan.end();
      persist(ui, plan);
    }
    return true;
  }
  PhonePacket packet;
  ArticleTransfer story;
  char hello[16]{};
  Weather* weather = nullptr;
  using Phase = PairWindow::Phase;
  std::atomic<Phase> phase{Phase::Waiting};
  PairWindow window;
  unsigned lastProgress = 0;
  bool interrupted = false;  // protected by gate, including disconnect during a transfer
  bool indicated = false;
  const char* ack = "closed";
  bool itemSaved = false;
  bool accepting = false;
  uint32_t previous = 0, interval = 5000;
  bool fetching = false, blocked = false;
  uint32_t receivedAt = 0;
  std::atomic<bool> finished{false};
  HalMemory::PsramBuffer response;
  unsigned used = 0;
  int status = 0;

  using Event = PairTrace::Event;
  PairTrace trace;
  ble_gap_event_listener listener{};
  void record(Event event, int value = 0) { trace.push(millis(), event, value); }
  void flushTrace() {
    PairTrace::Record item;
    while (trace.pop(item)) {
      if (!Serial) continue;
      char line[80];
      item.format(line, sizeof(line));
      Serial.println(line);
    }
  }

  // Observe raw NimBLE result codes before the high-level callbacks lose them.
  // Leave the server as the sole owner of every GAP decision.
  static int observe(ble_gap_event* event, void* context) {
    auto& radio = *static_cast<Radio*>(context);
    switch (event->type) {
      case BLE_GAP_EVENT_CONNECT: radio.record(Event::Connected, event->connect.status); break;
      case BLE_GAP_EVENT_MTU: radio.record(Event::Mtu, event->mtu.value); break;
      case BLE_GAP_EVENT_PASSKEY_ACTION: radio.record(Event::PairAction, event->passkey.params.action); break;
      case BLE_GAP_EVENT_ENC_CHANGE: radio.record(Event::Encryption, event->enc_change.status); break;
      case BLE_GAP_EVENT_DISCONNECT: radio.record(Event::Disconnect, event->disconnect.reason); break;
    }
    return 0;
  }

  static bool secure(const ble_gap_conn_desc* desc) {
    return desc && PairWindow::secure(desc->sec_state.encrypted, desc->sec_state.authenticated,
                                      desc->sec_state.key_size);
  }
  bool setupAllowed(const ble_gap_conn_desc* desc) const {
    return RelayReview::permitted(secure(desc), desc && desc->sec_state.bonded,
                                  accepting && !passive && !returnOnly && !timed && setupOpen, clockAccepted,
                                  desc && desc->conn_handle == clockHandle);
  }
  void onWrite(BLECharacteristic* ch, ble_gap_conn_desc* desc) override {
    std::lock_guard<std::mutex> lock(gate);
    if (!accepting || !secure(desc) || !ch->getLength() || checkingShelf || packet.complete() ||
        (returnOnly && (!restored(desc) || (packet.kind ? packet.kind : ch->getData()[0]) != 'T')) ||
        (passive && currentMode.load() == 'O') ||
        !Delivery::permits(passive, restored(desc), remembered.mode, packet.kind, ch->getData()[0], timed) ||
        (passive && relay.received)) {
      record(Event::WriteDenied);
      return;
    }
    const char kind = packet.kind ? packet.kind : ch->getData()[0];
    if (*wifiTarget && (wifiReplyAt || (kind != 'T' && kind != 'P' && kind != 'C') ||
                        (kind == 'C' && !setupAllowed(desc)))) {
      record(Event::WriteDenied);
      return;
    }
    if (kind == 'T' && !packet.kind) {
      clockHandle = desc->conn_handle;
      clockAccepted = false;
    }
    if ((kind == 'T' && desc->conn_handle != clockHandle) || (kind == 'G' && !setupAllowed(desc))) {
      packet.reset();
      ack = "unbonded";
      return;
    }
    if (passive && !packet.kind && (delivered & Delivery::flag(ch->getData()[0])) &&
        !((ch->getData()[0] == 'K' || ch->getData()[0] == 'J') && !timed && receivedStories < 12)) {
      ack = "invalid";
      return;
    }
    if (!packet.kind && ch->getData()[0] == 'M' &&
        (!clockAccepted || !remembered.same(desc->peer_id_addr.type, desc->peer_id_addr.val))) {
      ack = "invalid";
      return;
    }
    if (!packet.kind && ch->getData()[0] == 'P') {
      // Trust can only be changed in the foreground after a confirmed clock
      // transfer.
      const auto& peer = desc->peer_id_addr;
      const auto type = RememberedPhone::identity(peer.type, peer.val);
      if (!clockAccepted || !desc->sec_state.bonded || type > 1) {
        ack = "unbonded";
        return;
      }
      candidate.type = type;
      memcpy(candidate.address, desc->peer_id_addr.val, sizeof(candidate.address));
    }
    if (!packet.kind && ch->getData()[0] == 'K') {
      approvedBook = clockAccepted && desc->sec_state.bonded &&
                     remembered.same(desc->peer_id_addr.type, desc->peer_id_addr.val);
    }
    const bool header = !packet.kind;
    if (!packet.accept(ch->getData(), ch->getLength())) {
      record(Event::InvalidFrame);
      interrupted = true;
      packet.reset();
      ack = "failed";
    } else {
      if (header) record(Event::Receiving);
      ack = packet.complete() ? "pending" : "receiving";
    }
  }
  void onRead(BLECharacteristic* ch, ble_gap_conn_desc* desc) override {
    std::lock_guard<std::mutex> lock(gate);
    const bool verified = accepting && secure(desc);
    const bool known = verified && restored(desc);
    if ((returnOnly && !known) ||
        (passive && (!known || !Delivery::scope(remembered.mode) || currentMode.load() == 'O'))) {
      ch->setValue("closed");
      return;
    }
    if (ch == wifiCapability) {
      // Never expose the scan, the saved list, or any password.
      char value[40]{};
      snprintf(value, sizeof(value), "wifi1:%s", wifiTarget);
      ch->setValue(setupAllowed(desc) ? value : "closed");
      return;
    }
    if (ch == relayCapability) {
      ch->setValue(setupAllowed(desc) ? "relay1" : "closed");
      return;
    }
    if (ch == batteryLevel) {
      // Out of band, like policy and options. Never consume a transfer receipt,
      // advance a pairing challenge or extend the connection.
      char value[4];
      ch->setValue(verified ? batteryText(battery.load(), value) : "closed");
      return;
    }
    if (ch == options) {
      if (!verified) {
        ch->setValue("closed");
        return;
      }
      char value[20];
      const unsigned scope = known ? Delivery::scope(remembered.mode) : 0;
      snprintf(value, sizeof(value), (scope & Delivery::App) ? "u3%02x%c%c%lu" : "u2%x%c%c%lu", scope,
               currentMode.load(), passive ? (timed ? 'T' : 'A') : 'M',
               (unsigned long)((scope & Delivery::Brief) ? dayRevision.load() : 0));
      ch->setValue(value);
      return;
    }
    if (ch == policy) {
      if (!verified) {
        ch->setValue("closed");
        return;
      }
      // R = an existing authenticated bond and approved phone, B = bonded but
      // needs an owner check, U = no persistent bond. 2 is passive.
      char value[] = "v1UU0";
      const auto& peer = desc->peer_id_addr;
      const bool persistent = desc->sec_state.bonded && RememberedPhone::identity(peer.type, peer.val) < 2;
      value[2] = known ? 'R' : persistent ? 'B' : 'U';
      value[3] = wifiState;
      value[4] = passive ? '2' : known && Delivery::scope(remembered.mode) ? '1' : '0';
      ch->setValue(value);
      return;
    }
    if (passive) {
      ch->setValue(ack);
      return;
    }
    const Phase current = phase.load();
    // Only a foreground request for the actual four digits should show them.
    // An already approved phone goes from the policy read straight to the
    // clock.
    const Phase next = PairWindow::onRead(current, verified && ack == hello && !packet.kind);
    if (!verified) record(Event::ReadDenied);
    if (next != current) {
      phase.store(next);
      record(Event::PhoneCheck);
    }
    ch->setValue(verified ? ack : "closed");
    if (verified && !strcmp(ack, "relay") && !relayReceiptAt) relayReceiptAt = millis();
    if (verified && ack == handoff.reply && handoff.preferred && !receiptReadAt.load()) {
      receiptReadAt.store(millis());
      record(Event::DownloadRead);
    }
  }
  bool onConfirmPIN(uint32_t) override { return false; }
  void onPassKeyNotify(uint32_t) override {
    std::lock_guard<std::mutex> lock(gate);
    if (!accepting) return;
    newPairing = true;
    if (passive || returnOnly) {
      phase.store(Phase::Failed);
      return;
    }
    record(Event::DisplayRequested);
    phase.store(PairWindow::onDisplay(phase.load()));
  }
  void onConnect(BLEServer*, ble_gap_conn_desc* desc) override {
    bool reject;
    {
      std::lock_guard<std::mutex> lock(gate);
      reject = !accepting || !desc ||
               ((passive || returnOnly) && !remembered.same(desc->peer_id_addr.type, desc->peer_id_addr.val));
      if (!reject) phase.store(Phase::Connecting);
    }
    if (reject && desc) ble_gap_terminate(desc->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
  }
  void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
    std::lock_guard<std::mutex> lock(gate);
    if (!accepting) return;
    if (desc) {
      const auto& state = desc->sec_state;
      record(Event::LinkFlags, int(state.encrypted) | (int(state.authenticated) << 1) |
                                   (int(state.bonded) << 2) | (int(state.key_size) << 3));
    }
    if (secure(desc)) {
      record(Event::Authenticated);
    } else {
      // Android can retry at a higher security level on this same link. No
      // application data may be read or written until the full check succeeds.
      record(Event::Unverified);
      clockAccepted = false;
      interrupted = interrupted || packet.kind;
      packet.reset();
      ack = hello;
      phase.store(Phase::Failed);
    }
  }
  void onDisconnect(BLEServer*) override {
    std::lock_guard<std::mutex> lock(gate);
    if (!accepting) return;
    accepting = false;
    clockAccepted = false;
    interrupted = interrupted || packet.kind;
    packet.reset();
    ack = "closed";
    record(Event::LinkLost);
    phase.store(Phase::Lost);
  }
  bool onSecurityRequest() override {
    std::lock_guard<std::mutex> lock(gate);
    return accepting && !passive && !returnOnly;
  }

  bool initBLE() {
    if (!server) {
      if (!BLEDevice::init("Folio Classic")) return false;
      BLEDevice::setMTU(247);
      static BLESecurity security;
      security.setCapability(ESP_IO_CAP_OUT);
      security.setAuthenticationMode(true, true, true);
      // Let Android discover the service first, then request authentication
      // when reading the protected status. Keep both ATT guards in place.
      security.setForceAuthentication(false);
      record(Event::Listener, ble_gap_event_listener_register(&listener, observe, this));
      BLEDevice::setSecurityCallbacks(this);
      server = BLEDevice::createServer();
      if (!server) return false;
      server->setCallbacks(this);
      // A disconnect must discard unfinished data and issue fresh challenges
      // before the next phone can see the service.
      server->advertiseOnDisconnect(false);
      auto* service = server->createService(BLEUUID(Service), 32);
      if (!service) return false;
      auto* tx = service->createCharacteristic(
          Write, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_AUTHEN);
      auto* rx = service->createCharacteristic(
          Status, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      policy = service->createCharacteristic(
          Policy, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      options = service->createCharacteristic(
          "d8a8cb06-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      auto* capability = service->createCharacteristic(
          "d8a8cb07-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      if (!capability) return false;
      capability->setValue("article/1");
      auto* wakeApps = service->createCharacteristic(
          "d8a8cb08-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      if (!wakeApps) return false;
      wakeApps->setValue("approved-app/1");
      auto* groups = service->createCharacteristic(
          "d8a8cb09-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      if (!groups) return false;
      groups->setValue("brief-groups/1");
      batteryLevel = service->createCharacteristic(
          "d8a8cb0a-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      if (batteryLevel) batteryLevel->setCallbacks(this);
      relayCapability = service->createCharacteristic(
          "d8a8cb0b-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      if (relayCapability) relayCapability->setCallbacks(this);
      wifiCapability = service->createCharacteristic(
          "d8a8cb0c-f116-42b6-bc9b-cf1c946ce13a",
          BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_READ_AUTHEN);
      if (wifiCapability) wifiCapability->setCallbacks(this);
      options->setCallbacks(this);
      policy->setCallbacks(this);
      tx->setCallbacks(this);
      rx->setCallbacks(this);
      service->start();
    }
    return true;
  }
  bool advertise(bool weatherOnly) {
    auto* adv = BLEDevice::getAdvertising();
    adv->reset();
    BLEAdvertisementData data, responseData;
    data.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
    data.setCompleteServices(BLEUUID(weatherOnly ? WeatherBeacon : Service));
    responseData.setName(weatherOnly ? "Folio Sky" : "Folio Classic");
    return adv->setAdvertisementData(data) && adv->setScanResponseData(responseData) && adv->start();
  }
  bool pair(SyncPanel& ui, bool retry = false) {
    if (!initBLE() || server->getConnectedCount()) return false;
    const uint32_t pin = 100000 + esp_random() % 900000;
    BLESecurity::setPassKey(true, pin);
    snprintf(ui.code, sizeof(ui.code), "%06u", unsigned(pin));
    {
      std::lock_guard<std::mutex> lock(gate);
      packet.reset();
      passive = newPairing = clockAccepted = false;
      returnOnly = handoff.returning;
      wifiReplyAt = 0;
      strcpy(wifiTarget, ui.wifi.view == WifiPanel::Phone ? ui.wifi.input.ssid : "");
      snprintf(ui.match, sizeof(ui.match), "%04u", unsigned(esp_random() % 10000));
      snprintf(hello, sizeof(hello), "ready-%s.2", ui.match);
      phase.store(Phase::Waiting);
      ack = hello;
      interrupted = false;
      accepting = true;
    }
    if (!advertise(false)) {
      stop(ui);
      return false;
    }
    record(Event::Advertising, retry ? int(window.attempts) : 0);
    if (!retry) window.begin(millis());
    ui.receiving = false;
    if (!handoff.returning) ui.notice = {};
    if (!retry) ui.recovering = false;
    ui.pairing = true;
    ui.relayReview = {};
    ui.phase = Phase::Waiting;
    ui.message = retry ? "New code. Tap Connect again on your phone." : "Can’t find Folio? Press Retry.";
    return true;
  }
  void stop(SyncPanel& ui, bool timedOut = false) {
    setupOpen = false;
    ui.relayReview = {};
    {
      std::lock_guard<std::mutex> lock(gate);
      accepting = false;
      relayReceiptAt = 0;
      wifiReplyAt = 0;
      memset(wifiTarget, 0, sizeof(wifiTarget));
      if (wifiCapability) wifiCapability->setValue("closed");
      if (!returnOnly) ui.notice.end(interrupted || packet.kind, timedOut);
      returnOnly = false;
      if (handoff.returning) {
        ui.reconnecting = ui.transferring = false;
        handoff = {};
      }
      interrupted = false;
      phase.store(Phase::Waiting);
      ack = "closed";
      indicated = false;
      packet.reset();
    }
    BLEDevice::stopAdvertising();
    if (server && server->getConnectedCount()) server->disconnect(server->getConnId());
    ui.pairing = false;
    ui.receiving = false;
    ui.phase = Phase::Waiting;
    memset(ui.code, 0, sizeof(ui.code));
    memset(ui.match, 0, sizeof(ui.match));
    ui.message = ui.remembered ? "Disconnected. Your phone stays paired."
                               : "Bluetooth closed. Select Pair phone to try again.";
  }
  bool receive(SyncPanel& ui, DayTransfer& transfer) {
    std::unique_lock<std::mutex> lock(gate);
    if (!packet.complete()) {
      // One refresh for long writes. Chunk-by-chunk progress belongs on the
      // phone.
      if (packet.kind && packet.kind != 'K' && !ui.receiving && packet.length > 512) {
        ui.receiving = true;
        ui.notice = {};
        return true;
      }
      return false;
    }
    const bool continuing = ui.receiving;
    ui.receiving = false;
    bool ok;
    Bundle result;
    bool returning = handoff.returning && packet.kind == 'T';
    if (packet.kind == 'G') {
      interrupted = false;
      if (!relayCapability || !storage || !setupOpen || !clockAccepted || phase.load() != Phase::Ready ||
          !ui.relayReview.present(packet, millis())) {
        packet.reset();
        ack = "failed";
        ui.notice = {"Relay not linked", "Check the reader file and try again.", true};
      } else {
        ack = "review";
        ui.notice = {};
        window.begin(millis());
      }
      // Keep the complete packet locked against further writes until the
      // owner responds. A disconnect or failed authentication discards it.
      return true;
    }
    if (packet.kind == 'K') {
      const auto* data = packet.bytes.get();
      if (data[0] == '!') {
        if (!approvedBook || passive || !ui.books || !ui.editable || ui.books->current()) {
          packet.reset();
          ack = "unbonded";
          return false;
        }
        auto bytes = std::move(packet.bytes);
        unsigned n = packet.length;
        packet.reset();
        checkingShelf = true;
        ack = "pending";
        lock.unlock();
        const char* response = queue->scan ? "busy" : nearbyBook.receive(bytes.get(), n, *ui.books);
        lock.lock();
        checkingShelf = false;
        const bool done = !strcmp(response, "book");
        if (done) queue->scan = true;
        if (!accepting) return false;
        ack = response;
        window.begin(millis());
        if (!strncmp(ack, "b1:", 3)) {
          ui.receiving = true;
          if (continuing) return false;
          ui.notice = {"Receiving book", "Bluetooth · Keep your phone nearby.", false};
        } else {
          ui.receiving = false;
          ui.notice = {done ? "Book saved" : "Book not saved",
                       done ? "Open Read > Books." : "Retry Bluetooth from Books on the phone.", !done};
        }
        return true;
      }
      if (data[0] == '?' || data[0] == '-') {
        bool lookup = data[0] == '?';
        if (approvedBook && ui.books) {
          // The SD card can take seconds to hash a large EPUB. Keep the BLE
          // task free to answer pending reads and process disconnections.
          auto command = std::move(packet.bytes);
          unsigned length = packet.length;
          packet.reset();
          checkingShelf = true;
          ack = "pending";
          lock.unlock();
          auto result =
              queue->scan ? "busy" : shelf.request(*ui.books, *queue, command.get(), length, ui.editable);
          lock.lock();
          checkingShelf = false;
          if (!accepting) return false;
          ack = result;
        } else {
          ack = "unbonded";
          packet.reset();
        }
        ok = lookup ? (!strncmp(ack, "s:", 2) || !strncmp(ack, "r:", 2)) : !strcmp(ack, "removed");
        if (ok) window.begin(millis());
        if (lookup) return false;
        if (Serial) Serial.println(ok ? "library copy removed" : "library copy kept");
        ui.notice = {ok ? "Removed from Classic" : "Book kept",
                     ok ? "Still in Books on your phone." : "Return to Read and try again.", !ok};
        return true;
      }
      unsigned preferred = 0;
      ack =
          ui.linked ? ui.downloads.accept(data, packet.length, approvedBook ? &preferred : nullptr) : "wifi";
      ok = !strcmp(ack, "queued");
      if (ok && preferred) {
        receiptReadAt.store(0);
        ack = handoff.begin(preferred, esp_random(), millis());
        ui.transferring = true;
      }
      if (Serial)
        Serial.println(!ui.linked ? "library Wi-Fi missing"
                       : ok       ? "library request queued"
                                  : "library request rejected");
      ui.notice = !ui.linked ? PhoneNotice{"Wi-Fi needed", SyncPanel::WifiHelp, true}
                             : PhoneNotice{ok ? "Download queued" : "Could not queue",
                                           ok ? "Check Downloads in Reading tools."
                                              : "Check storage and the download queue.",
                                           !ok};
    } else if (packet.kind == 'J') {
      ack = story.accept(packet.bytes.get(), packet.length, false);
      if (!strncmp(ack, "next:", 5)) {
        ui.receiving = packet.length > 28;
        packet.reset();
        return false;
      }
      ok = !strcmp(ack, "shared");
      packet.kind = 'R';  // same final receipt and destination as a short clip
    } else if (packet.kind == 'M') {
      ok = change(ui, packet.bytes.get()[0]);
      ack = ok ? "mode" : "failed";
      ui.notice = {ok ? "Updates saved" : "Mode unchanged", ui.message, !ok};
    } else if (packet.kind == 'P') {
      const char setting = packet.bytes.get()[0];
      candidate.mode = Delivery::option(setting);
      bool remove = setting == '0' && remembered.same(candidate.type, candidate.address);
      ok = packet.length == 1 && clockAccepted && (remove || candidate.valid()) &&
           storePhone(ui, remove ? RememberedPhone{} : candidate);
      ack = ok ? "trusted" : "failed";
      if (ok && !(ui.mask & Delivery::Article)) ArticleTransfer::clear();
      if (ok && ui.nearby) {
        relay.since = millis();
        relay.delay = NearbyWindow::Wait;
      }
      ui.notice = !ok         ? PhoneNotice{"Phone not saved", "Reconnect and check the codes again.", true}
                  : remove    ? PhoneNotice{"Phone forgotten", "The next connection needs a phone check."}
                  : ui.nearby ? PhoneNotice{"Phone updates saved", ui.plan.mode() == 'O'
                                                                       ? "Choose On wake in Menu > Updates."
                                                                       : "Leave automatic sync on. Wake your "
                                                                         "Classic nearby."}
                              : PhoneNotice{"Phone paired", "Use Reader in Folio to reconnect."};
    } else if (packet.kind == 'T') {
      time_t utc{};
      int zone{};
      ok = Bundle::timePacket(packet.bytes.get(), packet.length, utc, zone) && wall.set(utc, zone);
      ack = ok ? "timed" : "failed";
      clockAccepted = ok;
      if (ok && returning) {
        ack = handoff.reply;
        handoff.returning = false;
        returnOnly = false;
        ui.transferring = ui.reconnecting = false;
        if (Serial) Serial.println("library phone reconnected");
      }
    } else if (strchr("ANR", packet.kind)) {
      ack = PhoneInstall::save(packet.kind, packet.bytes.get(), packet.length);
      ok = !strcmp(ack, "installed") || !strcmp(ack, "updated") || !strcmp(ack, "shared");
    } else if (packet.kind == 'S') {
      ok = result.save(packet.bytes.get(), packet.length, *weather, transfer);
      if (ok && result.day) updateRevision(result.utc);
      ack = ok ? "saved" : "failed";
    } else if (packet.kind == 'C') {
      NetworkKey sent{};
      ok = storage && sent.parse(packet.bytes.get(), packet.length, network.token);
      if (*wifiTarget) {
        // Keep the completed packet locked against new writes. Android polls
        // the existing receipt while the Wi-Fi task tests this password.
        wifiCheck.reset(new (std::nothrow) WifiCheck);
        if (ok && wifiCheck && clockAccepted && setupOpen && phase.load() == Phase::Ready &&
            ui.wifi.view == WifiPanel::Phone && wifiCheck->test.fromPhone(sent, wifiTarget)) {
          wifiCheck->phone = true;
          cancelPull = finished = false;
          fetching = xTaskCreate(run, "folio-wifi", 12288, this, 1, nullptr) == pdPASS;
          if (fetching) {
            ui.wifi.view = WifiPanel::Joining;
            ack = "pending";
            return true;
          }
        }
        wifiCheck.reset();
        finishWifiPhone(ui, false, ok && strcmp(sent.ssid, wifiTarget)
                                      ? "The names differ. Choose the same network on both devices."
                                      : "Could not test Wi-Fi. Try again.");
        return true;
      }
      auto next = network;
      ok = ok && next.provision(sent) && network.replace(prefs, next);
      if (ok) wifiChanged(ui);
      ack = ok ? "linked" : "failed";
    } else {
      ok = transfer.save(packet.bytes.get(), packet.length);
      ack = ok ? "saved" : "failed";
    }
    interrupted = false;
    if (!returning && packet.kind != 'P' && packet.kind != 'M' && packet.kind != 'K')
      ui.notice = PhoneNotice::receipt(packet.kind, ok, result.day, result.sky, ack);
    if (packet.kind == 'C' && !ok && network.count == WifiProfiles::Max)
      ui.notice = {"Wi-Fi not saved", "Check details or forget a network in Menu > Wi-Fi.", true};
    record(!ok                  ? Event::SaveFailed
           : packet.kind == 'T' ? Event::ClockSaved
           : packet.kind == 'A' ? Event::AppSaved
           : packet.kind == 'N' ? Event::AgentSaved
           : packet.kind == 'R' ? Event::ClipSaved
           : packet.kind == 'C' ? Event::SettingsSaved
                                : Event::SyncSaved);
    if (ok) window.begin(millis());
    phase.store(Phase::Ready);
    ui.phase = Phase::Ready;
    indicated = true;
    packet.reset();
    // Skip the intermediate e-ink refresh. The next frame is the Wi-Fi
    // transfer.
    return !handoff.preferred;
  }
  void acceptLink(SyncPanel& ui) {
    direct.forgetCursor();
    sharedRevision = {};
    ui.catalogue.reset();
    ui.showCatalogue = wantCatalogue = wantTitle = false;
    shareNow = sendBook = false;
    backups.load(prefs, ui, direct.config);
    ui.sharingTitles = titleConsent();
    loadBooks(ui);
    ui.deliveryOnly = false;
    readNow = false;
    ui.reading = {};
    ui.reading.consent = ReadingExchange::consent(prefs, direct.config);
    skipRelay = ui.relayCanSkip = ui.relayOwnWifi = ui.relaySuspended = false;
    ui.relayReady = ui.relayStored = true;
    loadChecks(ui);
    ui.relayResult = nullptr;
  }
  bool pairing(SyncPanel& ui, DayTransfer& transfer, SyncPanel::Action action) {
    using Action = SyncPanel::Action;
    auto now = millis();
    const auto next = phase.load();
    // Extend the inactivity window only for forward progress on an
    // authenticated transfer. A stuck or abandoned packet still expires.
    {
      std::lock_guard<std::mutex> lock(gate);
      if (packet.kind && packet.received != lastProgress) window.begin(now);
      lastProgress = packet.received;
    }
    if (handoff.preferred) {
      const auto readAt = receiptReadAt.load();
      // A callback may race the millisecond sample at the top of this tick.
      if (!handoff.canSwitch(millis(), next == Phase::Lost, readAt)) return false;
      stop(ui);
      if (!startFile(handoff.preferred)) resumePhone(ui, 'c', "Check the card and try again.");
      return true;
    }
    if (handoff.returning && (next == Phase::Lost || next == Phase::Failed || now - handoff.since >= 75000)) {
      stop(ui);
      return true;
    }
    if (wifiReplyAt) {
      if (action == Action::Stop || next == Phase::Lost || next == Phase::Failed || now - wifiReplyAt >= 3000) {
        stop(ui);
        return true;
      }
      return false;
    }
    // Let the sender read the saved receipt before yielding Bluetooth to Wi-Fi.
    // An unrelated foreground sync must never be closed by a Relay setup.
    if (ui.relaySetup && ui.relayStored) {
      std::lock_guard<std::mutex> lock(gate);
      if (!packet.kind && !strcmp(ack, "relay") && relayReceiptAt && millis() - relayReceiptAt >= 900) {
        accepting = false;
        action = Action::Stop;
      }
    }
    if (action == Action::Stop || window.expired(now)) {
      record(action == Action::Stop ? Event::Close : Event::Timeout);
      stop(ui, action != Action::Stop);
      return true;
    }
    if (ui.phase == Phase::Restarting) {
      if (window.stuck(now)) {
        stop(ui);
        ui.message = "Phone still connected. Disconnect it, then try again.";
        return true;
      }
      if (server->getConnectedCount() || !window.settled(now)) return false;
      if (!pair(ui, true)) {
        record(Event::Unavailable);
        ui.pairing = false;
        ui.message = "Bluetooth unavailable. Select Pair phone to try again.";
      }
      return true;
    }
    if (next == Phase::Lost || action == Action::Retry) {
      stop(ui);
      // A disconnect after a confirmed operation is a completed session.
      // A partial write needs an explicit resend. Neither should loop to the
      // QR.
      if (!ui.visible || ui.updates || ui.notice.title) return true;
      ui.recovering = action != Action::Retry;
      record(Event::Retry, action == Action::Retry ? 1 : 0);
      if (!window.restart(now)) {
        ui.notice = {"Could not pair", "Select Pair phone again. Check Android notifications.", true};
        return true;
      }
      ui.pairing = true;
      ui.phase = Phase::Restarting;
      ui.message = "Preparing a new code…";
      return true;
    }
    if (ui.relayReview.pending) {
      std::lock_guard<std::mutex> lock(gate);
      const bool trusted = accepting && setupOpen && clockAccepted && phase.load() == Phase::Ready &&
                           packet.kind == 'G' && packet.complete();
      if (trusted && action != Action::RelayApprove && action != Action::RelayDecline &&
          !ui.relayReview.expired(now))
        return false;
      relayReceiptAt = 0;
      ack = ui.relayReview.decide(prefs, direct.config, packet, action == Action::RelayApprove, trusted, now);
      if (!strcmp(ack, "relay")) {
        acceptLink(ui);
        ui.notice = {"Relay linked",
                     ui.relayPaused ? "Resume Relay in Reading tools."
                     : ui.linked    ? "Open Folio Relay in Reading tools to check for items."
                                    : SyncPanel::WifiHelp,
                     false, false, 'G'};
        record(Event::SettingsSaved);
      } else if (!strcmp(ack, "declined"))
        ui.notice = {"Link declined", "Your existing settings are unchanged."};
      else ui.notice = {"Relay not linked", "Could not save the new link. Try again.", true};
      window.begin(now);
      return true;
    }
    if (receive(ui, transfer)) return true;
    if (next == ui.phase) return false;
    ui.phase = next;
    indicated = next == Phase::Compare || next == Phase::Ready;
    if (next == Phase::Verify) ui.message = "Only enter this code on your own phone.";
    return true;
  }
  class DatedClient final : public NetworkClientSecure {
   public:
    using NetworkClientSecure::connect;
    int connect(const char* host, uint16_t port) override {
      if (!NetworkClientSecure::connect(host, port)) return 0;
      auto t = std::time(nullptr);
      std::tm now{};
      if (gmtime_r(&t, &now) && currentChain(getPeerCertificate(), now)) return 1;
      stop();
      return 0;
    }
    int connect(const char* host, uint16_t port, int32_t timeout) override {
      _timeout = timeout;
      return connect(host, port);
    }
  };
  struct Download final : Stream {
    uint8_t* data;
    size_t received = 0;
    bool overflow = false;
    explicit Download(uint8_t* p) : data(p) {}
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    size_t write(uint8_t b) override { return write(&b, 1); }
    size_t write(const uint8_t* p, size_t len) override {
      if (len > 32768 - received) {
        overflow = true;
        return 0;
      }
      memcpy(data + received, p, len);
      received += len;
      return len;
    }
  };
  static bool ensureTime(const std::atomic<bool>* stop = nullptr) {
    if (std::time(nullptr) < 1767225600) {
      configTime(0, 0, "time.cloudflare.com", "pool.ntp.org");
      auto start = millis();
      while (std::time(nullptr) < 1767225600 && millis() - start < 9000 && !(stop && stop->load()))
        delay(100);
      if (std::time(nullptr) < 1767225600) return false;
    }
    return true;
  }
  int download() {
    if (!HasDayFeed) return 0;
    if (!ensureTime()) return -1;
    DatedClient tls;
    tls.setCACertBundle(_binary_x509_crt_bundle_start,
                        _binary_x509_crt_bundle_end - _binary_x509_crt_bundle_start);
    tls.setHandshakeTimeout(15);
    HTTPClient http;
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setConnectTimeout(15000);
    http.setTimeout(15000);
    if (!http.begin(tls, Feed)) return 0;
    http.addHeader("Authorization", String("Bearer ") + network.token);
    int result = http.GET();
    if (result == 200) {
      Download body(response.get());
      const int expected = http.getSize();
      const int count = expected > 32768 ? -1 : http.writeToStream(&body);
      if (count <= 0 || body.overflow || size_t(count) != body.received ||
          (expected >= 0 && count != expected))
        result = 0;
      else used = body.received;
    }
    http.end();
    return result;
  }
  static void activationQr(ActivationCode& output, const char* url) {
    // The ESP callback is synchronous and has no context argument. The only
    // producer is our single foreground Wi-Fi worker. Never use the console
    // renderer, even on failure.
    static ActivationCode* target = nullptr;
    target = &output;
    esp_qrcode_config_t options{[](esp_qrcode_handle_t qr) {
                                  const int n = esp_qrcode_get_size(qr);
                                  if (!target || n < 21 || n > ActivationCode::Max) return;
                                  for (int y = 0; y < n; ++y)
                                    for (int x = 0; x < n; ++x)
                                      if (esp_qrcode_get_module(qr, x, y))
                                        target->rows[y] |= uint64_t{1} << x;
                                  target->side = n;
                                },
                                10, ESP_QRCODE_ECC_MED};
    if (esp_qrcode_generate(&options, url) != ESP_OK) output.side = 0;
    target = nullptr;
  }
  void runActivation() {
    if (!ensureTime(&cancelPull)) {
      activation->error = "Could not set the clock. Check your network and retry.";
      return;
    }
    if (cancelPull.load()) return;
    struct Clock {
      uint32_t now() const { return millis(); }
      void wait() const { delay(50); }
    } clock;
    ActivationCrypto crypto;
    RelayTLS<DatedClient> link(cancelPull, Activation::Lifetime + 5000);
    activation->run(crypto, link, clock, activationQr);
  }
  static void run(void* arg) {
    auto* r = static_cast<Radio*>(arg);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WifiStation station{r->cancelPull};
    // Card-provided credentials remain scoped to that card's Relay.
    bool joined = false;
    if (r->wifiCheck) {
      auto& job = *r->wifiCheck;
      job.ok = job.scanning ? station.scan(job.survey, r->network) : station.join(job.test, 0, 12000u);
    } else if (r->direct.running && r->direct.config.wifi.valid()) {
      joined = station.join(r->direct.config.wifi, 0, r->direct.joinBudget);
    } else {
      joined = joinSaved(station, r->network, r->direct.running ? r->direct.joinBudget : 12000u);
    }
    if (!r->cancelPull.load() && joined) {
      if (r->activation) r->runActivation();
      else if (r->direct.running) {
        if (Serial) Serial.printf("relay wifi at %u ms\n", unsigned(millis()));
        r->direct.step = RelayPull::Step::Time;
        if (ensureTime()) {
          RelayTLS<DatedClient> link(r->cancelPull);
          r->status = r->direct.fetch(link, r->utc());
        }
      } else r->status = r->pullingFile ? r->filePull.fetch<DatedClient>(r->queue->active) : r->download();
    }
    if (r->direct.running && Serial)
      Serial.printf("relay step=%u wifi=%d http=%d saved=%u elapsed=%lu ms\n",
                    unsigned(r->direct.step.load()), int(WiFi.status()), int(r->status),
                    unsigned(r->direct.saved()), (unsigned long)(millis() - r->relayStart));
    // A 204 may be an empty inbox, settings acknowledgement or a full pass.
    // Report aggregates only, on the worker that owns these counters.
    if (r->direct.running && Serial && r->direct.mirror.started) {
      const auto& scan = r->direct.mirror;
      Serial.printf("relay books total=%u uploaded=%u skipped=%u local=%u complete=%u\n",
                    scan.total, scan.uploaded, scan.skipped, scan.leftLocal, unsigned(scan.complete));
    }
    r->receivedAt = millis();
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    r->finished.store(true);
    vTaskDelete(nullptr);
  }
  void wifiChanged(SyncPanel& ui) {
    ui.wifi.sync(network);
    ui.linked = network.count != 0;
    ui.message = ui.linked ? "Manage saved networks in Wi-Fi." : "Save a network in Wi-Fi.";
    wifiState = ui.linked ? 'L' : 'U';
    blocked = false;
    lastMissedWifi = 0;
    direct.attempted = false;
    interval = 0;
  }
  // Called with gate held. Confirmation means the tested entry was persisted.
  void finishWifiPhone(SyncPanel& ui, bool ok, const char* message) {
    ui.wifi.finish(message);
    wifiReplyAt = millis();
    ack = ok ? "linked" : "wifi-failed";
    packet.reset();
    interrupted = false;
    record(ok ? Event::SettingsSaved : Event::SaveFailed);
  }
  bool wifiTick(SyncPanel& ui, bool transferring) {
    auto& w = ui.wifi;
    if (wifiCheck) {
      if (w.cancel || (wifiCheck->phone && phase.load() != Phase::Ready)) cancelPull = true;
      if (!finished.load()) return false;
      auto job = std::move(wifiCheck);
      fetching = false;
      if (job->phone) {
        std::lock_guard<std::mutex> lock(gate);
        const bool live = !w.cancel && !cancelPull && accepting && clockAccepted && setupOpen &&
                          ui.visible && ui.pairing && w.view == WifiPanel::Joining &&
                          phase.load() == Phase::Ready && packet.complete() && packet.kind == 'C';
        const bool saved = network.saveTested(prefs, job->test, wifiTarget, live, job->ok);
        if (saved) {
          wifiChanged(ui);
          wifiState = 'S';
        }
        finishWifiPhone(ui, saved, saved ? "Joined and saved. Folio will reconnect for sync."
                                   : !live ? "Setup stopped. Saved networks are unchanged."
                                   : !job->ok ? "Could not join. Check the password and signal, then retry."
                                              : "Joined but could not save. Check Saved for free space.");
        return true;
      }
      if (w.cancel) {
        w.clearPassword();
        w.cancel = false;
        w.view = job->scanning ? WifiPanel::List : WifiPanel::Detail;
      } else if (job->scanning) w.scanned(job->survey, job->ok);
      else if (!job->ok) w.finish("Could not join. Check your password and signal. Saved networks are unchanged.");
      else {
        auto next = network;
        if (!next.put(job->test) || !network.replace(prefs, next)) w.finish("Joined, but could not save the network.");
        else {
          wifiChanged(ui);
          w.finish("Joined and saved as first choice. Folio will reconnect for sync.");
        }
      }
      return true;
    }
    if (w.removing) {
      auto next = network;
      if (!storage || !next.erase(w.input.ssid) || !network.replace(prefs, next))
        w.finish("Could not forget this network. Try again.");
      else {
        wifiChanged(ui);
        w.finish("Network forgotten. Your Relay link is unchanged.");
      }
      return true;
    }
    if (w.view != WifiPanel::Scanning && w.view != WifiPanel::Joining) return false;
    if (w.cancel) {
      w.clearPassword();
      w.cancel = false;
      w.view = WifiPanel::List;
      return true;
    }
    if (transferring || ui.transferring || ui.pairing || direct.manual ||
        (server && server->getConnectedCount())) {
      w.finish("Finish the current transfer or disconnect Bluetooth, then try again.");
      return true;
    }
    if (!storage) {
      w.finish("Settings unavailable. Restart your Classic.");
      return true;
    }
    wifiCheck.reset(new (std::nothrow) WifiCheck);
    if (wifiCheck) {
      auto& job = *wifiCheck;
      job.scanning = w.view == WifiPanel::Scanning;
      if (!job.scanning) {
        const int at = network.index(w.input.ssid);
        job.test = !*w.input.password && at >= 0 ? network.items[at] : w.input;
        w.clearPassword();
        if (!job.test.valid()) {
          wifiCheck.reset();
          w.finish("Check the network name and password.");
          return true;
        }
      }
      cancelPull = false;
      finished = false;
      fetching = xTaskCreate(run, "folio-wifi", 12288, this, 1, nullptr) == pdPASS;
    }
    if (!fetching) {
      wifiCheck.reset();
      w.finish("Not enough memory. Wake the Classic and retry.");
    }
    return true;
  }
  void startActivation(SyncPanel& ui, bool transferring) {
    auto& login = ui.activation;
    if (fetching || ui.pairing || direct.manual || ui.transferring || ui.backups.checking || transferring ||
        (relay.active && phase.load() != Phase::Waiting) || (server && server->getConnectedCount()))
      return login.show(Activation::Error, "Finish the current sync or Bluetooth connection, then retry.");
    if (!storage || !ui.linked || !network.valid())
      return login.show(Activation::Error, "Save reader Wi-Fi and try again.");
    if (battery.load() <= 20) return login.show(Activation::Error, "Charge above 20% to sign in.");
    if (relay.active) endNearby();
    setupOpen = false;
    ui.relayResult = nullptr;
    cancelPull = false;
    finished = false;
    activation.reset(new (std::nothrow) ActivationTask);
    if (!activation || xTaskCreate(run, "folio-signin", 24576, this, 1, nullptr) != pdPASS) {
      activation.reset();
      return login.show(Activation::Error, "Not enough memory. Wake the Classic and retry.");
    }
    fetching = true;
  }
  bool activationTick(SyncPanel& ui, SyncPanel::Action action) {
    using Task = ActivationTask;
    auto& work = *activation;
    auto& login = ui.activation;
    const auto stage = work.stage.load();
    const auto now = millis();
    const auto decision = work.decision.load();
    if (finished.load()) {
      if (decision == Task::Saved) {
        if (Serial) Serial.println("signin phase=linked");
        login.show(Activation::Linked,
                   work.acknowledged ? nullptr : "The browser may not have received confirmation.");
        ui.relayResult =
            ui.relayPaused ? "Linked. Resume Relay to collect items." : "Linked. Choose Check now.";
      } else if (decision == Task::Cancelled || decision == Task::Declined) {
        login.show(Activation::Off);
        ui.relayResult = ui.hasRelay() ? "Cancelled. Previous link unchanged." : "Sign-in cancelled.";
      } else {
        login.show(Activation::Error, decision == Task::Expired ? Task::Expiry
                                      : decision == Task::WriteFailed
                                          ? "Could not save this link. Retry sign-in."
                                          : work.error);
      }
      activation.reset();
      fetching = false;
      return true;
    }
    if (decision != Task::Pending) {
      // A missing web receipt must never undo a successful on-device save.
      if (now - work.closingAt >= 5000) cancelPull = true;
      return false;
    }
    auto result = Task::Pending;
    if (action == SyncPanel::Action::SignInCancel) {
      result = login.phase == Activation::Review ? Task::Declined : Task::Cancelled;
      if (stage == Task::Starting) cancelPull = true;
    } else if (stage != Task::Starting && work.expired(now)) result = Task::Expired;
    else if (action == SyncPanel::Action::SignInApprove) {
      result = work.approve(prefs, direct.config, login, now);
      if (result == Task::Saved) {
        acceptLink(ui);
        // Only the two-sided hosted sign-in discloses and approves the
        // owner's initial book choice. A card link never implies consent.
        BookSettings initial{};
        if (work.initialBooks != BookMode::Unknown) {
          initial.consent = work.initialBooks;
          storeBooks(ui, initial);
        }
      }
    }
    if (result != Task::Pending) {
      if (stage == Task::Reviewing) work.packet.reset();
      work.closingAt = millis();
      work.decision.store(result);
      login.show(Activation::Closing,
                 result == Task::Saved ? "Link saved. Confirming with Folio…" : "Closing this sign-in…");
      return true;
    }
    if (stage == Task::Reviewing && login.phase != Activation::Review) {
      if (Serial) Serial.println("signin phase=review");
      login.review(work.comparison, work.since);
      login.books = work.initialBooks;
      return true;
    }
    if (stage == Task::Scanning && login.phase == Activation::Joining) {
      if (Serial) Serial.println("signin phase=code");
      login.show(Activation::Scan);
      login.code = work.code;
      return true;
    }
    return false;
  }
  void resumePhone(SyncPanel& ui, char result, const char* detail) {
    handoff.finish(result, millis());
    ui.reconnecting = true;
    ui.notice = {result == 's'   ? "Saved in Books"
                 : result == 't' ? "Font installed"
                                 : "Download paused",
                 detail, result != 's' && result != 't'};
    if (!pair(ui)) {
      ui.transferring = ui.reconnecting = false;
      handoff = {};
    }
  }
  bool startFile(unsigned preferred = 0) {
    if (!queue->take(preferred)) {
      fileRetry = millis() + 300000;
      queue->requested = false;
      return false;
    }
    queue->requested = false;
    percent = 0;
    status = 0;
    cancelPull = false;
    finished = false;
    pullingFile = true;
    if (!filePull.begin(queue->active) || xTaskCreate(run, "folio-book", 20480, this, 1, nullptr) != pdPASS) {
      filePull.close();
      queue->finish(false, "Check card space. Retry in Downloads.");
      pullingFile = false;
      fileRetry = millis() + 60000;
      return false;
    }
    fetching = true;
    if (Serial) Serial.println("library Wi-Fi started");
    return true;
  }
  bool fileTick(SyncPanel& ui, bool home) {
    filePull.drain(*queue);
    auto mark = 100ull * queue->progress / queue->active.bytes / 20;
    if (!finished.load()) {
      if ((ui.downloadsVisible || (ui.transferring && ui.visible)) && percent != mark) {
        percent = mark;
        return true;
      }
      return false;
    }
    filePull.drain(*queue);
    bool closed = filePull.file.close();
    filePull.close();
    bool ok = closed && status == 200 && !filePull.failed && queue->active.commit(BookPull::Stage);
    CardSnapshot{BookPull::Stage, BookPull::Stage, nullptr, 0}.removeStage();
    bool font = queue->active.face;
    bool local = queue->active.key[0];
    queue->finish(ok, ok              ? (font ? "Font ready. Choose it in Reading style." : "Saved in Books.")
                      : local         ? "Keep phone open on same Wi-Fi and resend."
                      : status == 200 ? "Check file, card or EPUB format."
                                      : "Check Wi-Fi or link. Retry in Downloads.");
    pullingFile = fetching = false;
    fileRetry = ok ? 0 : millis() + 60000;
    if (Serial) Serial.println(ok ? "library file verified" : "library download paused");
    if (handoff.preferred) {
      const char outcome = ok ? (font ? 't' : 's') : !status ? 'w' : status == 200 ? 'c' : local ? 'l' : 'f';
      if (Serial && !ok) Serial.printf("library result %c, HTTP %d\n", outcome, status);
      resumePhone(ui, outcome,
                  ok               ? (font ? "Choose it in Reading style." : "Open Read, then Books.")
                  : outcome == 'w' ? "Check your 2.4 GHz Wi-Fi details."
                                   : queue->message);
    }
    if (ui.visible) ui.message = queue->message;
    return home || ui.downloadsVisible || ui.visible;
  }
  bool relayDue(const SyncPanel& ui) const {
    return ui.relayEnabled() && direct.due(ui.plan.automatic, battery.load(), ui.linked);
  }
  void relayMessage(SyncPanel& ui, const char* value) {
    ui.relayResult = value;
    snprintf(queue->message, sizeof(queue->message), "%s", value);
  }
  void loadRelay(SyncPanel& ui) {
    ui.relaySuspended = false;
    ui.relayCard = Storage.exists(RelayConfig::Path);
    ui.relayStored = storage && RelayLink::active(prefs);
    ui.relayPaused = !storage || RelayLink::paused(prefs);
    if (!ui.relayCard && !ui.relayStored) {
      checked = {};
      checkTimes(ui);
      return;
    }
    ui.relayReady = ui.relayStored ? RelayLink::load(prefs, direct.config) : direct.config.load();
    ui.sharingTitles = ui.relayReady && titleConsent();
    if (ui.relayReady) loadBooks(ui);
    ui.deliveryOnly = false;
    ui.reading = {};
    loadChecks(ui);
    if (storage && ui.relayReady) ui.reading.consent = ReadingExchange::consent(prefs, direct.config);
    if (storage && ui.relayReady) backups.load(prefs, ui, direct.config);
    ui.relayOwnWifi = ui.relayReady && direct.config.wifi.valid();
    if (ui.relayReady && Storage.exists(RelayItem::Stage))
      CardSnapshot{nullptr, RelayItem::Stage, nullptr, 0}.removeStage();
    relayMessage(ui, !storage         ? "Settings unavailable. Relay disabled."
                     : !ui.relayReady ? (ui.relayStored ? "Sign in to Folio to replace the link."
                                                        : "Check /Folio/relay.json on the card.")
                     : ui.relayPaused ? "Relay paused. Resume in Reading tools."
                     : !ui.linked && !ui.relayOwnWifi ? "Set up Wi-Fi for Relay."
                     : ui.plan.automatic ? "Ready. Checks for deliveries on wake."
                                         : "Automatic updates off. Select Check now.");
  }
  void relayCommand(SyncPanel& ui, SyncPanel::Action action) {
    using Action = SyncPanel::Action;
    if (action == Action::SetBookSync) {
      if (direct.running || direct.manual || fetching || ui.pairing)
        return relayMessage(ui, "Finish the current sync first.");
      if (ui.deliveryOnly || !ui.relayReady || !ui.bookSync.remote.valid() ||
          ui.bookChoice > ui.bookSync.remote.ceiling || ui.bookChoice < BookMode::Off)
        return relayMessage(ui, "Allow this in Devices in your web library first.");
      auto choice = ui.bookSync;
      choice.consent = choice.pending = ui.bookChoice;
      if (!storeBooks(ui, choice)) return relayMessage(ui, "Could not save. Pause Relay and retry.");
      sharedRevision = {};
      if (!ui.relayEnabled() || (!ui.linked && !ui.relayOwnWifi))
        return relayMessage(ui, "Saved here. Check now on Wi-Fi to update Relay.");
    }
    if (action == Action::ToggleArticles || action == Action::TogglePlaces) {
      if (ui.deliveryOnly) return relayMessage(ui, "This link receives files only.");
      if (direct.running || direct.manual || fetching || ui.pairing)
        return relayMessage(ui, "Finish the current sync first.");
      if (!storage || !ui.relayReady) return relayMessage(ui, "Check the Relay link first.");
      uint8_t bit = action == Action::ToggleArticles ? ReadingState::Articles : ReadingState::Progress;
      const auto requested = uint8_t(ui.reading.consent ^ bit);
      const bool changed = ReadingExchange::change(prefs, direct.config, requested);
      ui.reading.consent = ReadingExchange::consent(prefs, direct.config);
      if (!(ui.reading.consent & ReadingState::Progress)) ui.reading.conflict = {};
      ui.reading.result = !changed || requested != ui.reading.consent
                              ? "Change failed. Pause Relay and retry."
                          : requested & bit ? "On here. Allow in Devices on the web, then choose Sync now."
                                            : "Off here. Clear the shared copy on the web.";
      return relayMessage(ui, ui.reading.result);
    }
    if (action == Action::QueueBook || action == Action::DropBackup || action == Action::ClearBackups) {
      if (direct.running || direct.manual || fetching || ui.pairing)
        return relayMessage(ui, "Finish the current sync first.");
      if (!storage || !ui.relayReady) return relayMessage(ui, "Check the Relay link first.");
      if (action == Action::QueueBook) {
        if (relay.active && phase.load() != Phase::Waiting)
          return relayMessage(ui, "Finish your phone sync, then try again.");
        if (relay.active) endNearby();
        return relayMessage(ui, backups.stage(ui, direct.config));
      }
      const bool ok = action == Action::DropBackup ? backups.drop(prefs, ui) : backups.clear(prefs, ui);
      return relayMessage(ui, ok ? "Backup queue updated. No copies removed."
                                 : "Queue change failed. Pause Relay.");
    }
    if (action == Action::StopTitles) {
      if (direct.running) return relayMessage(ui, "Finish the current check first.");
      if (!storage || (prefs.isKey("reader-list") && !prefs.remove("reader-list")))
        return relayMessage(ui, "Could not change sharing. Pause Relay.");
      ui.sharingTitles = shareNow = false;
      sharedRevision = {};
      return relayMessage(ui, ui.backups.count ? "Title updates off. Backups still queued."
                                               : "Stopped. Remove the shared list on the web.");
    }
    if (action == Action::RelayPause || action == Action::RelayForget) {
      const bool remove = action == Action::RelayForget;
      if (remove && direct.running) return relayMessage(ui, "Pause Relay and wait for it to stop first.");
      if (remove && storage && prefs.isKey("book-mode") && !prefs.remove("book-mode"))
        return relayMessage(ui, "Cannot clear book sync. Pause Relay.");
      if (remove && storage && !ReadingExchange::clear(prefs))
        return relayMessage(ui, "Cannot clear reading settings. Pause Relay.");
      if (remove && storage && !backups.clear(prefs, ui))
        return relayMessage(ui, "Cannot clear backups. Pause Relay first.");
      const bool pause = remove || !ui.relayPaused;
      if (!storage || !(remove ? RelayLink::forget(prefs) : RelayLink::pause(prefs, pause))) {
        ui.relayPaused = !storage || RelayLink::paused(prefs);
        return relayMessage(ui, "Could not save the change. Check settings.");
      }
      ui.relayPaused = pause;
      if (pause) {
        readNow = false;
        direct.manual = ui.collect = skipRelay = shareNow = sendBook = false;
        if (direct.running) cancelPull = true;
      }
      if (!remove)
        return relayMessage(ui, pause ? "Relay paused. Local copies stay here." : "Relay resumed.");
      direct.forgetCursor();
      sharedRevision = {};
      ui.catalogue.reset();
      ui.showCatalogue = wantCatalogue = wantTitle = false;
      ui.sharingTitles = false;
      ui.bookSync = {};
      ui.reading = {};
      if (storage && prefs.isKey("reader-list")) prefs.remove("reader-list");
      direct.config = {};
      ui.relayReady = ui.relayOwnWifi = ui.relayCanSkip = false;
      loadRelay(ui);
      return relayMessage(ui, ui.relayCard ? "Paused. Remove /Folio/relay.json with power off."
                                           : "Disconnected. Local copies stay here.");
    }
    if (ui.pairing) return relayMessage(ui, "Disconnect Bluetooth in Sync phone first.");
    if (direct.running) return;
    if (fetching) return relayMessage(ui, "Wait for the current Wi-Fi check.");
    if (!ui.relayEnabled()) return relayMessage(ui, "Set up or resume Relay first.");
    if (!ui.linked && !ui.relayOwnWifi) return relayMessage(ui, SyncPanel::WifiHelp);
    if (action == Action::RelayNext && !direct.canSkip)
      return relayMessage(ui, "Try next is available after an item fails.");
    direct.manual = true;
    if (!relayDue(ui)) {
      direct.manual = false;
      return relayMessage(ui, "Charge above 20% for Relay.");
    }
    wantCatalogue = action == Action::BrowseRelay;
    readNow = action == Action::SyncReading;
    wantTitle = action == Action::ChooseRelay;
    shareNow = action == Action::ShareTitles;
    sendBook = action == Action::BackupBook;
    if (shareNow) {
      if (!titleConsent(true)) {
        shareNow = direct.manual = false;
        return relayMessage(ui, "Could not save title sharing. Try again.");
      }
      ui.sharingTitles = true;
    }
    if (relay.active) endNearby();
    skipRelay = action == Action::RelayNext;
    relayMessage(ui, "Ready. Keep this screen open to check.");
  }
  void startRelay(SyncPanel& ui) {
    status = 0;
    cancelPull = false;
    finished = false;
    progressShown = RelayPull::Step::Wifi;
    relayStart = progressAt = millis();
    direct.joinBudget = RelayPull::joinLimit(direct.manual, ui.nearby && ui.plan.mode() == 'W');
    const bool manual = direct.manual;
    bool ready = direct.begin(skipRelay);
    shownBook = 0;
    direct.booksMode = ui.bookSync;
    direct.legacyTitles = ui.sharingTitles && titleConsent();
    const bool modern = ui.bookSync.remote.revision || ui.bookSync.pending != BookMode::Unknown;
    const bool allowBook = !modern || ui.bookSync.effective() >= BookMode::Selected;
    const bool mayShare = ui.bookSync.consent >= BookMode::Titles || (!modern && direct.legacyTitles);
    if (modern && (shareNow || (sendBook && !allowBook))) ready = false;
    const bool explicitReading = manual && readNow;
    if (ready && !ui.deliveryOnly && storage && ui.reading.consent &&
        (explicitReading || (!wantCatalogue && !shareNow && !sendBook)) &&
        ui.reading.consent == ReadingExchange::consent(prefs, direct.config)) {
      direct.reading.reset(new (std::nothrow) ReadingExchange);
      if (direct.reading &&
          !direct.reading->start(direct.config, ui.books, ui.articles, ui.reading, explicitReading))
        direct.reading.reset();
    }
    ui.reading.conflict.decision = ReadingState::Undecided;
    readNow = false;
    if (explicitReading) {
      ready = ready && bool(direct.reading);
    } else if (ready && manual && (wantCatalogue || wantTitle)) {
      direct.browsing = wantCatalogue;
      ui.catalogue.reset();
      ui.showCatalogue = false;
      if (wantTitle) {
        if (strlen(ui.chosenBook) != 32 || strspn(ui.chosenBook, RelayConfig::Hex) != 32) ready = false;
        else strcpy(direct.requested, ui.chosenBook);
      }
    } else if (ready && manual && sendBook) {
      direct.explicitShare = true;
      ready = direct.outgoing.prepareBook(ui.backupPath, ui.backupTitle);
    } else if (ready && !ui.deliveryOnly && !skipRelay && !shareNow && allowBook && ui.backups.count &&
               backups.prepare(prefs, ui, direct.config, direct.outgoing)) {
      // RelayPull checks incoming deliveries before sending a queued backup.
    } else if (ready && !ui.deliveryOnly && !skipRelay && mayShare && ui.books) {
      direct.explicitShare = shareNow;
      const bool prepared = (shareNow || ui.books->count()) && direct.outgoing.prepareList(*ui.books, direct.config);
      if (!prepared && shareNow) ready = false;
      const bool unchanged = prepared && direct.outgoing.revision.matches(sharedRevision);
      if (!shareNow && ui.bookSync.consent == BookMode::All && !ui.books->incomplete() &&
          ui.books->count() <= 500 && ui.books->count() && (manual || scanDue(utc()))) {
        scanning = {};
        if (prepared) memcpy(scanning.shelf, direct.outgoing.revision.bytes, 32);
        direct.mirror.total = ui.books->count();
        direct.mirror.manual = manual;
      }
      if (!manual && unchanged)
        direct.outgoing.close();
    } else if (shareNow)
      ready = false;
    wantCatalogue = wantTitle = false;
    const bool invalidBook = sendBook && !ready;
    const bool incomplete = shareNow && !ready && direct.outgoing.incomplete;
    shareNow = sendBook = false;
    fetching = ready && xTaskCreate(run, "folio-relay", 20480, this, 1, nullptr) == pdPASS;
    ui.relayBusy = fetching;
    skipRelay = ui.relayCanSkip = false;
    if (!fetching) {
      direct.finish(0);
      if (explicitReading) ui.reading.result = "Reading sync unavailable. Check your link and retry.";
    }
    if (incomplete) return relayMessage(ui, RelayExport::IncompleteList);
    if (invalidBook) return relayMessage(ui, "Choose a readable EPUB up to 16 MiB.");
    if (Serial) Serial.printf("relay start t=%lu active=%u\n", (unsigned long)relayStart, unsigned(fetching));
    relayMessage(ui, fetching ? RelayPull::progress(progressShown) : "Relay unavailable. Try after waking.");
  }
  bool relayTick(SyncPanel& ui, bool home) {
    if (!finished.load()) {
      if (!cancelPull) direct.poll(ui.books);
      // No home-screen refreshes for background progress. Throttle full
      // e-ink updates so fast transfers do not wait on a series of paints.
      const auto step = direct.step.load();
      auto book = direct.mirror.current.load();
      if (!cancelPull && step == RelayPull::Step::Mirror && book && book != shownBook &&
          millis() - progressAt >= 2000) {
        shownBook = book;
        progressShown = step;
        progressAt = millis();
        snprintf(bookProgress, sizeof(bookProgress), "Checking book %u of %u…", book, direct.mirror.total);
        relayMessage(ui, bookProgress);
        return ui.downloadsVisible;
      }
      if (!cancelPull && step != progressShown && millis() - progressAt >= 1500) {
        progressShown = step;
        progressAt = millis();
        relayMessage(ui, RelayPull::progress(step));
        return ui.downloadsVisible;
      }
      return false;
    }
    if (!cancelPull) lastMissedWifi = direct.step.load() == RelayPull::Step::Wifi ? utc() : 0;
    if (direct.sentList && !cancelPull) sharedRevision = direct.outgoing.revision;
    if (direct.mirror.started && !cancelPull && status == 204 && storage) {
      scanning.at = utc();
      scanning.delay = direct.mirror.passEnded ? 21600u : 900u;
      if (scanning.at) prefs.putBytes("book-check", &scanning, sizeof(scanning));
    }
    if (!cancelPull && direct.browsing && status == 200 && direct.list.count) {
      ui.catalogue = std::move(direct.list);
      direct.list.reset();
      ui.showCatalogue = ui.downloadsVisible;
    } else direct.list.reset();
    const char* backup = nullptr;
    if (!direct.explicitShare && direct.outgoing.backup && direct.step == RelayPull::Step::Share)
      backup = backups.finish(prefs, ui, status, direct.outgoing.changed);
    const bool readingRequested = direct.reading && direct.reading->manual;
    if (!cancelPull && (status == 204 || status == 201))
      saveCheck(ui, direct.reading && direct.reading->placesChecked());
    const char* result = direct.finish(status, &ui.reading);
    ui.deliveryOnly = direct.deliveryOnly;
    if (!ui.deliveryOnly && direct.observed.valid()) {
      auto next = ui.bookSync;
      next.observe(direct.observed, direct.applied);
      if (next.remote.revision != ui.bookSync.remote.revision || next.remote.mode != ui.bookSync.remote.mode ||
          next.pending != ui.bookSync.pending || next.consent != ui.bookSync.consent) {
        if (!storeBooks(ui, next)) result = "Could not save book settings. Check now.";
        if (!direct.sentList) sharedRevision = {};
      }
    }
    if (backup) result = backup;
    if(ui.showCatalogue)result="Choose a book in Relay.";
    ui.relayBusy = false;
    ui.relaySuspended = !cancelPull && status == 402 && !direct.saved();
    ui.relayCanSkip = !cancelPull && direct.canSkip;
    relayMessage(ui, cancelPull && !direct.saved() ? "Relay stopped." : result);
    if (readingRequested) ui.reading.result = ui.relayResult;
    fetching = false;
    if (direct.archive.moved) {
      queue->scan = true;
      sharedRevision = {};
    }
    if (direct.saved()) {
      if (direct.book()) ui.relayBook = queue->scan = true;
      else {
        ui.relayArticle = true;
        ui.relayArticleArchived = direct.archivedArticle;
      }
      savedAt(ui);
    }
    if (ui.pairAfterFetch) {
      ui.pairAfterFetch = false;
      if (ui.visible && !pair(ui)) ui.message = "Bluetooth unavailable. Try waking again.";
      return ui.visible;
    }
    return ui.downloadsVisible || ((direct.saved() || direct.archive.moved) && home);
  }
  void start(SyncPanel& ui) {
    if (ui.linked && (!HasDayFeed || network.booksOnly())) {
      if (queue->count()) queue->retry();
      ui.message = queue->count() ? "Downloads requested. See Reading tools."
                                  : "Wi-Fi for books. No downloads waiting.";
      return;
    }
    if (!ui.linked || blocked) {
      ui.message = SyncPanel::WifiHelp;
      return;
    }
    cancelPull.store(false);
    used = status = 0;

    response = HalMemory::allocatePsram(32768);
    finished.store(false);
    fetching = response && xTaskCreate(run, "folio-pull", 16384, this, 1, nullptr) == pdPASS;
    ui.message = fetching ? "Checking for a new brief..." : "Not enough memory. Try after waking.";
    previous = millis();
    interval = 300000;
  }
  void finish(SyncPanel& ui, DayTransfer& transfer) {
    Bundle bundle;
    const bool ok = status == 200 && bundle.save(response.get(), used, *weather, transfer);
    bool clockOk = ok && wall.set(bundle.utc + (millis() - receivedAt) / 1000,
                                  WallClock::valid(wall.zone) ? wall.zone : WallClock::London);
    blocked = status == 401 || status == 403;
    wifiState = blocked ? 'E' : ok ? 'S' : 'F';
    if (ok && bundle.day) updateRevision(bundle.utc);
    if (ok && (bundle.day || bundle.sky)) savedAt(ui);
    ui.message = ok              ? (clockOk ? bundle.result() : "Saved. Check the reader clock.")
                 : blocked       ? "Key expired or revoked. Pair again."
                 : status == -1  ? "Cannot set clock. Keeping your last brief."
                 : status == 404 ? "Today’s brief is not published yet."
                 : status == 429 ? "Recently synced. Retrying in a minute."
                 : status == 200 ? "Check the card and brief date."
                                 : "Offline. Keeping your last brief.";
    response.reset();
    fetching = false;
    previous = millis();
    interval = status == 429 ? 60000 : (ok && bundle.day ? 1800000 : 300000);
  }

  // App and article transfers can continue during reading without taking focus.
  bool startNearby(bool retry = false) {
    if (!initBLE() || server->getConnectedCount()) return false;
    // Do not display or reuse a foreground pairing challenge in an automatic
    // window.
    BLESecurity::setPassKey(true, 100000 + esp_random() % 900000);
    {
      std::lock_guard<std::mutex> lock(gate);
      packet.reset();
      itemSaved = reached = allSent = false;
      delivered = 0;
      if (!retry) relay.start(millis());
      passive = accepting = true;
      newPairing = clockAccepted = interrupted = false;
      phase.store(Phase::Waiting);
      ack = "closed";
    }
    const bool started = advertise(true);
    receivedStories = 0;
    if (started && !timed && Serial)
      Serial.printf(retry ? "auto retry at %u ms\n" : "auto beacon at %u ms\n", unsigned(millis()));
    return started;
  }
  void endNearby() {
    {
      std::lock_guard<std::mutex> lock(gate);
      accepting = passive = false;
      packet.reset();
      ack = "closed";
      relay.end(millis(), itemSaved);
    }
    if (server) {
      BLEDevice::stopAdvertising();
      if (server->getConnectedCount()) server->disconnect(server->getConnId());
    }
  }
  bool collectNearby(SyncPanel& ui, DayTransfer& transfer) {
    std::lock_guard<std::mutex> lock(gate);
    if (!accepting || !passive || !packet.complete() || relay.received) return false;
    const auto kind = packet.kind;
    const auto* data = packet.bytes.get();
    const unsigned n = packet.length;
    bool ok = false;
    ack = "invalid";
    if (kind == 'Z') {
      ok = n == 1 && (*data == '0' || *data == '1');
      if (ok) {
        reached = true;
        allSent = *data == '1' && ui.mask == Delivery::Article;
        ack = "done";
      }
      relay.complete(millis());
    } else if (kind == 'I') {
      if (!timed && (ui.mask & Delivery::App) && currentMode.load() != 'O') {
        ack = PhoneInstall::save('A', data, n);
        ok = !strcmp(ack, "installed");
      }
    } else if (kind == 'W') {
      ok = weather->phone(data, n);
      if (remembered.mode == 2) relay.complete(millis());
    } else if (kind == 'B') {
      uint32_t revision = dayRevision.load();
      ok = saveBrief(data, n, ui.mask, utc(), revision, transfer);
      if (ok) updateRevision(revision);
    } else if (kind == 'H') {
      ok = ui.counts.read(data, n, utc());
      if (ok) {
        sleepCounts = ui.counts;
        labels(ui);
      }
    } else if (kind == 'K') {
      ack = timed ? "invalid" : !ui.linked ? "wifi" : ui.downloads.accept(data, n);
      ok = !strcmp(ack, "queued");
    } else if (kind == 'J') {
      ack = story.accept(data, n, true);
      if (!strncmp(ack, "next:", 5)) {
        if (n > 28) relay.progress(millis());
        packet.reset();
        return false;
      }
      ok = !strcmp(ack, "shared");
    } else if (kind == 'L') {
      ack = saveArticle(data, n);
      ok = !strcmp(ack, "shared");
    }
    packet.reset();
    if (ok && kind != 'Z') {
      if (kind == 'J' || kind == 'K') {
        ++receivedStories;
        relay.progress(millis());
      }
      if (kind != 'L' && kind != 'J' && kind != 'K' && kind != 'I') ack = "saved";
      delivered |= Delivery::flag(kind);
      itemSaved = reached = true;
      savedAt(ui);
      automaticSave = kind == 'J' ? 'L' : kind;
      if (!timed && Serial) Serial.printf("auto %c saved at %u ms\n", kind, unsigned(millis()));
    }
    record(ok ? Event::SyncSaved : Event::SaveFailed);
    return ok && kind != 'Z';
  }
  bool recentWeather() const {
    const auto& f = weather->latest;
    std::tm local{};
    if (!f.valid() || !WallClock::local(std::time(nullptr), wall.zone, local)) return false;
    return f.recent(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour * 60 + local.tm_min);
  }
  bool forgetPhones(SyncPanel& ui) {
    if (!initBLE() || server->getConnectedCount()) return false;
    {
      std::lock_guard<std::mutex> lock(gate);
      if (!storePhone(ui, RememberedPhone{})) return false;
      ArticleTransfer::clear();
    }
    ble_addr_t peers[CONFIG_BT_NIMBLE_MAX_BONDS]{};
    int count = 0;
    if (ble_store_util_bonded_peers(peers, &count, CONFIG_BT_NIMBLE_MAX_BONDS)) return false;
    bool ok = true;
    for (int i = 0; i < count; ++i)
      if (ble_gap_unpair(&peers[i])) ok = false;
    return ok;
  }

 public:
  WallClock wall;
#if FOLIO_AB_LAB
  ota::Result softwareUpdate(SoftwareUpdate& view, SyncPanel& ui, bool transferring,
                             bool (*power)(), void (*writing)(), const char* identity) {
    if (fetching || ui.pairing || direct.manual || ui.transferring || ui.backups.checking || transferring ||
        (relay.active && phase.load() != Phase::Waiting) || (server && server->getConnectedCount()))
      return ota::Result::Busy;
    if (relay.active) endNearby();
    setupOpen = false;
    return ota::run<DatedClient>(view, network, [] { return ensureTime(); }, power, writing, identity);
  }
#endif
  bool downloading() const { return pullingFile || direct.running; }
  bool phoneDownload() const { return pullingFile; }
  void closeStage() {
    if (wifiCheck) cancelPull = true;
    if (activation) {
      cancelPull = true;
      auto pending = ActivationTask::Pending;
      activation->decision.compare_exchange_strong(pending, ActivationTask::Cancelled);
    }
    if (pullingFile) filePull.file.close();
    if (direct.running) {
      cancelPull = true;
      direct.close();
    }
  }
  bool connected() const { return indicated; }
  char automaticSave = 0;
  void setBattery(int percentage) { battery.store(percentage); }
  // Called after the screen has gone to sleep, or after a timer-only attempt.
  uint32_t sleepDelay(SyncPanel& ui, int percent) {
    if (relay.active) endNearby();
    if (!ui.plan.active()) return 0;
    auto next = ui.plan;
    const auto now = utc();
    if (!next.live(now, percent, ui.nearby && WallClock::valid(wall.zone))) next.end();
    else next.advance(now);
    if ((next.next != ui.plan.next || next.active() != ui.plan.active()) && !persist(ui, next)) return 0;
    return next.active() ? next.next - now : 0;
  }
  bool startTimed(SyncPanel& ui, int percent) {
    const auto now = utc();
    if (!ui.plan.live(now, percent, ui.nearby && WallClock::valid(wall.zone)) || now < ui.plan.next ||
        now > ui.plan.next + 60)
      return false;
    timed = true;
    reached = allSent = false;
    if (!startNearby()) {
      endNearby();
      finishTimed(ui);
      return false;
    }
    return true;
  }
  bool stepTimed(SyncPanel& ui, DayTransfer& transfer) {
    if (phase.load() == Phase::Lost || phase.load() == Phase::Failed || relay.expired(millis())) return false;
    collectNearby(ui, transfer);
    return !relay.received || millis() - relay.since < 550;
  }
  void finishTimed(SyncPanel& ui) {
    if (relay.active) endNearby();
    auto next = ui.plan;
    next.finish(utc(), reached, allSent);
    if (!persist(ui, next)) ui.plan.end();
  }
  void begin(SyncPanel& ui, Weather& sky, freeink::Rtc& chip, bool timer = false) {
    queue = &ui.downloads;
    queue->begin();
    weather = &sky;
    storage = prefs.begin("folio-link", false);
    wall.begin(chip, prefs);
    if (storage && prefs.isKey("auto-plan") &&
        (prefs.getBytesLength("auto-plan") != sizeof(ui.plan) ||
         prefs.getBytes("auto-plan", &ui.plan, sizeof(ui.plan)) != sizeof(ui.plan) || !ui.plan.valid())) {
      ui.plan = {};
      ui.plan.automatic = 0;
    }
    currentMode.store(ui.plan.mode());
    dayRevision.store(prefs.getUInt("auto-day", 0));
    lastSaved = prefs.getUInt("auto-last", 0);
    if (storage && network.load(prefs)) {
      ui.wifi.sync(network);
      ui.linked = true;
      ui.message = "Manage saved networks in Wi-Fi.";
    }
    if (storage && prefs.getBytesLength("phone") == sizeof(remembered) &&
        prefs.getBytes("phone", &remembered, sizeof(remembered)) == sizeof(remembered) &&
        remembered.valid()) {
      ui.remembered = true;
      ui.mask = Delivery::scope(remembered.mode);
      ui.nearby = ui.mask != 0;
      if (ui.plan.mode() != 'O' && (ui.mask & Delivery::Notifications) && sleepCounts.fresh(utc()))
        ui.counts = sleepCounts;
      else sleepCounts = {};
      if (!ui.linked)
        ui.message =
            ui.nearby ? "Select Connect phone for manual sync." : "Choose what to sync in the Android app.";
    } else remembered = {};
    if (!timer) loadRelay(ui);
    wifiState = ui.linked ? 'L' : 'U';
    labels(ui);
    interval = 0;
    relay.since = previous = millis();
  }
  bool poll(SyncPanel& ui, DayTransfer& transfer, bool home, bool quiet, bool firstBeacon) {
    automaticSave = 0;
    flushTrace();
    using Action = SyncPanel::Action;
    const auto action = ui.action;
    ui.action = Action::None;
    if (activation) return activationTick(ui, action);
    if (wifiCheck) return wifiTick(ui, transfer.active());
    if (action == Action::SignIn) {
      startActivation(ui, transfer.active());
      return true;
    }
    // Let a previously started check finish while Retry is visible. The
    // sign-in screen itself must never start a background Wi-Fi check.
    if (ui.activation.phase == Activation::Error && (fetching || direct.manual)) home = true;
    if (ui.backups.checking) {
      if (action == Action::CancelCheck) {
        backups.cancel(ui);
        relayMessage(ui, "Cancelled. No book added.");
        return true;
      }
      const auto* result = backups.tick(prefs, ui, direct.config);
      if (result) relayMessage(ui, result);
      return result != nullptr;
    }
    setupOpen = storage && ui.visible && ui.pairing && !ui.updates && !ui.transferring;
    if (action == Action::ToggleArticles || action == Action::TogglePlaces || action == Action::SyncReading) {
      relayCommand(ui, action);
      ui.reading.result = ui.relayResult;
      if (action == Action::SyncReading && !readNow) ui.reading.conflict.decision = ReadingState::Undecided;
      return true;
    }
    if (action == Action::RelayPause || action == Action::RelayForget || action == Action::RelayNow ||
        action == Action::RelayNext || action == Action::SetBookSync || action == Action::ShareTitles || action == Action::StopTitles ||
        action == Action::QueueBook || action == Action::DropBackup || action == Action::ClearBackups ||
        action == Action::BackupBook || action == Action::BrowseRelay || action == Action::ChooseRelay) {
      relayCommand(ui, action);
      return true;
    }
    if (pullingFile) {
      if (action != Action::None) {
        ui.message = "Wait for the current download.";
        if (action == Action::Pair) ui.pairAfterFetch = false;
      }
      return fileTick(ui, home);
    }
    if (ui.collect && !ui.pairing && !fetching && !relay.active) {
      ui.collect = false;
      if (ui.relayEnabled()) relayCommand(ui, Action::RelayNow);
      if (ui.nearby && ui.plan.mode() != 'O') relay.delay = 0;
      queue->retry();
      if (ui.relayEnabled() && !direct.manual && action == Action::None) return ui.downloadsVisible;
    }
    if (ui.pairing) {
      if (action == Action::SetOff || action == Action::SetWake || action == Action::Pocket) {
        if (action == Action::SetOff) stop(ui);
      } else {
        bool changed = pairing(ui, transfer, action);
        return changed && (ui.visible || (home && !ui.receiving));
      }
    }
    if (action == Action::SetOff || action == Action::SetWake || action == Action::Pocket) {
      if (relay.active) endNearby();
      if (action == Action::SetOff) direct.manual = ui.collect = skipRelay = shareNow = sendBook = false;
      change(ui, action == Action::SetOff    ? 'O'
                 : action == Action::SetWake ? 'W'
                 : ui.plan.active()          ? 'E'
                                             : 'P');
      return true;
    }
    if (millis() - lastClockPoll >= 1000) {
      lastClockPoll = millis();
      if (ui.counts.at && !ui.counts.fresh(utc())) {
        ui.counts = sleepCounts = {};
        return home || ui.countsView;
      }
      if (ui.plan.active() && !ui.plan.live(utc(), battery.load(), ui.nearby)) {
        auto plan = ui.plan;
        plan.end();
        if (!persist(ui, plan)) ui.plan.end();
        return home || ui.visible;
      }
    }
    // A queued story may arrive even if the owner starts reading as soon
    // as the screen wakes. Opening a book should not close the scan window.
    const bool phoneWindow = home || (!ui.visible && (ui.mask & (Delivery::Article | Delivery::App)));
    if (relay.active) {
      // If the companion is absent, give saved Wi-Fi a turn promptly.
      const bool fallback = ((HasDayFeed && ui.linked && !network.booksOnly() && !blocked) || relayDue(ui)) &&
                            phase.load() == Phase::Waiting && relay.wifiDue(millis(), ui.mask);
      // A short link loss can happen during discovery. Only re-advertise on
      // an awake, approved window. Keep the same deadline and all auth checks.
      if (phase.load() == Phase::Lost && phoneWindow && ui.plan.mode() != 'O' && action == Action::None &&
          !transfer.active() && (ui.mask & Delivery::App) && !server->getConnectedCount() &&
          relay.retry(millis(), itemSaved, timed)) {
        if (!startNearby(true)) {
          endNearby();
          return false;
        }
        record(Event::Retry, 1);
        return false;
      }
      if ((!phoneWindow && phase.load() == Phase::Waiting) || ui.plan.mode() == 'O' ||
          action != Action::None || transfer.active() || fallback || relay.expired(millis()) ||
          phase.load() == Phase::Lost || phase.load() == Phase::Failed) {
        endNearby();
        if (delivered && AwayHint::nearbyFirst(lastMissedWifi, utc(), ui.nearby, direct.manual))
          direct.attempted = true;
        if (delivered & Delivery::Brief) {
          previous = millis();
          interval = NearbyWindow::Refresh;
        }
        if (allSent && ui.plan.active()) {
          auto plan = ui.plan;
          plan.end();
          persist(ui, plan);
        }
        if (action == Action::Pair && server && server->getConnectedCount()) {
          openManual = ui.pairAfterFetch = true;
          manualAt = millis();
          ui.message = "Closing the phone connection...";
          return true;
        }
      } else return quiet && collectNearby(ui, transfer) && home;
    }
    if (openManual) {
      if (!ui.pairAfterFetch || !ui.visible) openManual = false;
      else if (!server->getConnectedCount() || millis() - manualAt >= 3000) {
        openManual = ui.pairAfterFetch = false;
        if (!pair(ui)) ui.message = "Select Connect phone to try again.";
        return true;
      } else return false;
    }
    if (fetching) {
      if (direct.running) {
        ui.collect = false;
        if (action == Action::Pair) {
          ui.pairAfterFetch = true;
          ui.message = "Pairing will start after Relay.";
        } else if (action != Action::None) ui.message = "Finishing the current Relay check.";
        return relayTick(ui, home) || action != Action::None;
      }
      if (cancelPull.load() && finished.load()) {
        response.reset();
        fetching = false;
        return false;
      }
      if (action == Action::Pair) {
        ui.pairAfterFetch = true;
        ui.message = "Pairing will start after this Wi-Fi check.";
        return true;
      }
      if (quiet && finished.load() && !transfer.active() && (home || ui.visible)) {
        finish(ui, transfer);
        if (ui.pairAfterFetch) {
          ui.pairAfterFetch = false;
          if (ui.visible && !pair(ui)) ui.message = "Bluetooth unavailable. Try waking again.";
        }
        return true;
      }
      if (action == Action::None) return false;
      ui.message = "Finishing the current Wi-Fi check.";
      return true;
    }
    if (ui.wifi.showing() && action != Action::Pair) return wifiTick(ui, transfer.active());
    const bool early = FirstBeacon::eligible(firstBeacon, ui.plan.mode(), ui.downloads.count());
    if (action == Action::Pair) {
      ui.notice = {};
      if (!pair(ui)) {
        record(Event::Unavailable);
        ui.message = "Bluetooth unavailable. Try waking again.";
      }
    } else if (action == Action::ForgetPhones) {
      ui.notice = {};
      ui.message = forgetPhones(ui) ? "Phones forgotten. Forget Folio on Android too."
                                    : "Could not clear all phones. Try again.";
    } else if (action == Action::Pull) {
      start(ui);
    } else if (quiet && !transfer.active() && ui.linked && queue->count() &&
               (home || ui.downloadsVisible || (ui.visible && !ui.updates)) &&
               (queue->requested || (ui.plan.mode() != 'O' && int32_t(millis() - fileRetry) >= 0)) &&
               startFile()) {
      return ui.downloadsVisible;
    } else if ((quiet || (early && home)) && !transfer.active() && (home || ui.downloadsVisible) &&
               relayDue(ui) &&
               !(early && AwayHint::nearbyFirst(lastMissedWifi, utc(), ui.nearby, direct.manual))) {
      startRelay(ui);
      return ui.downloadsVisible;
    } else if (ui.plan.mode() != 'O' && !transfer.active()) {
      // Active downloads and Wi-Fi checks returned above. A queued download
      // still gets first choice when the normal quiet period elapses.
      if (relay.due(millis(), ui.nearby, phoneWindow, quiet || early, transfer.active())) {
        if (ui.mask == Delivery::Weather && recentWeather()) relay.end(millis(), false);
        else if (!startNearby()) endNearby();
        return false;
      }
      if (quiet && HasDayFeed && ui.linked && !network.booksOnly() && !blocked && (home || (ui.visible && !ui.updates)) &&
          millis() - previous >= interval)
        start(ui);
      else return false;
    } else return false;
    return ui.visible;
  }
};
}  // namespace core
