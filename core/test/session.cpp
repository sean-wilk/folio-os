#include "Session.h"
#include "Idle.h"
#include <array>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
#if FOLIO_DAILY
#include "Bundle.h"
#include "CertificateDates.h"
#include "DayTransfer.h"
#include "Nearby.h"
#include "NearbyBook.h"
#include "AutoSave.h"
#include "ArticleTransfer.h"
#include "PairTrace.h"
#include "PhonePacket.h"
#include "tls-memory.h"
#endif
using namespace core;
namespace fs = std::filesystem;
using K = Key;
// Many before/after comparisons can coexist under ASan. Allocate the 48 KiB
// bitmaps like the device does, outside the thread stack.
struct Pixels : std::vector<uint8_t> {
  Pixels() : std::vector<uint8_t>(48000) {}
};
static Session session;
const char* profile = FOLIO_DAILY ? "daily" : "paper";
static bool hasMark(const Pixels& pixels, int x0 = 24, int y0 = 19, int scale = 1) {
  for (int y = 0; y < 24 * scale; y++)
    for (int x = 0; x < 24 * scale; x++) {
      bool expected = MarkRows[y / scale] & (1u << (23 - x / scale));
      bool actual = !(pixels[(479 - x0 - x) * 100 + (y0 + y) / 8] & (128 >> ((y0 + y) % 8)));
      if (actual != expected) return false;
    }
  return true;
}
static Pixels frame(const char* name = nullptr, bool sleep = false, uint32_t utc = 0) {
  Pixels bytes;
  if (sleep) {
    session.prepareSleep();
    session.sleep(bytes.data());
  } else {
    DeviceInfo info{2026, 12, 29, 9, 41, 82};
    info.utc = utc;
    session.paint(bytes.data(), info);
  }
  assert(std::count_if(bytes.begin(), bytes.end(), [](uint8_t x) { return x != 255; }) > 200);
  if (sleep)
    assert(hasMark(bytes, 192, 259, 4));
  else if (session.library.current() && !(name && (!strcmp(name, "chapters") || !strcmp(name, "book-menu") ||
                                               !strcmp(name, "book-remove"))))
    assert(!hasMark(bytes));
  else
    assert(hasMark(bytes));
  if (name)
    std::ofstream(std::string(profile) + "-" + name + ".raw", std::ios::binary)
        .write(reinterpret_cast<char*>(bytes.data()), bytes.size());
  return bytes;
}
static void idleTest() {
  Idle idle;
  idle.begin(0, false);
  assert(!idle.usb() && !idle.shouldSleep(299999) && idle.shouldSleep(300000));
  idle.activity(300000);
  assert(!idle.shouldSleep(599999));
  // A computer arrives on the very tick that sleep was due.
  idle.sample(600000, true);
  assert(!idle.usb() && !idle.shouldSleep(600000));
  idle.sample(600250, true);
  assert(idle.usb() && !idle.shouldSleep(3600000));
  // Transient signal loss on a still-connected cable must not repaint.
  idle.sample(3600000, false);
  idle.sample(3601000, true);
  assert(idle.usb() && !idle.shouldSleep(3601000));
  idle.sample(3602000, false);
  idle.sample(3603999, false);
  assert(idle.usb() && !idle.shouldSleep(3603999));
  idle.sample(3604000, false);
  assert(!idle.usb() && !idle.shouldSleep(3903999) && idle.shouldSleep(3904000));
  // Boot with USB attached. Detach across millis() rollover.
  idle.begin(UINT32_MAX - 5000, true);
  assert(idle.usb() && !idle.shouldSleep(UINT32_MAX - 2000));
  idle.sample(UINT32_MAX - 999, false);
  idle.sample(999, false);
  assert(idle.usb());
  idle.sample(1000, false);
  assert(!idle.usb() && idle.shouldSleep(301000));
  std::cout << "PASS · host awake, charge-only idle, late attach, link "
               "dropout, unplug and rollover\n";
}

static void usbTest(const Pixels& normal, const char* name) {
  DeviceInfo linked{2026, 12, 29, 9, 41, 82};
  linked.usb = true;
  Pixels p;
  session.paint(p.data(), linked);
  if (session.library.current()) {
    assert(p == normal);
    return;
  }
  int changed = 0;
  for (int x = 0; x < 480; ++x)
    for (int i = 0; i < 100; ++i) {
      const int offset = (479 - x) * 100 + i;
      if (p[offset] == normal[offset]) continue;
      assert(x >= 293 && x < 345 && i >= 2 && i < 6);
      ++changed;
    }
  assert(changed > 15 && hasMark(p));
  std::ofstream(std::string(profile) + "-usb-" + name + ".raw", std::ios::binary)
      .write(reinterpret_cast<char*>(p.data()), p.size());
  assert(frame() == normal);
}
static void press(K k) { session.key(k); }
static void file(const char* path, const std::string& contents) {
  std::ofstream(Storage.mount + path) << contents;
}
#if FOLIO_DAILY
static std::string receive(char kind, const std::string& payload) {
  return PhoneInstall::save(kind, reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
}
static bool ink(const Pixels& p, int x, int y) { return !(p[(479 - x) * 100 + y / 8] & (128 >> (y % 8))); }
static bool tabsMatchSelection(const Pixels& a, const Pixels& b) {
  return ink(a, 100, 381) && !ink(a, 350, 381) && !ink(b, 100, 127) && ink(b, 350, 127);
}
static void buttonsTest() {
  static_assert(bottomKeys[0] == K::Back && bottomKeys[1] == K::Open);
  static_assert(mappedKey(bottomKeys[1], true) == K::Back && mappedKey(bottomKeys[0], true) == K::Open);
  assert(!quietForBackground(1001, 1000, 0));
  assert(!quietForBackground(2000, 1000, 1));
  assert(quietForBackground(1000, UINT32_MAX - 1, 0));
  assert(AwayHint::nearbyFirst(40, 639, true, false));
  assert(!AwayHint::nearbyFirst(40, 640, true, false));
  assert(!AwayHint::nearbyFirst(40, 39, true, false));
  assert(!AwayHint::nearbyFirst(0, 10, true, false));
  assert(!AwayHint::nearbyFirst(40, 60, true, true));
  assert(!AwayHint::nearbyFirst(40, 60, false, false));
  assert(FirstBeacon::eligible(true, 'W', 0));
  assert(!FirstBeacon::eligible(false, 'W', 0) && !FirstBeacon::eligible(true, 'W', 1));
  assert(!FirstBeacon::eligible(true, 'P', 0) && !FirstBeacon::eligible(true, 'O', 0));
  FirstBeacon initial, queued, dispatched, wrap;
  assert(!initial.take(1119, 1000, 0) && initial.take(1120, 1000, 0));
  assert(!initial.take(1121, 1000, 0));
  assert(!queued.take(1120, 1000, 1) && !queued.take(1240, 1120, 0));
  dispatched.cancel();  // Input received between two polls.
  assert(!dispatched.take(1200, 1050, 0));
  assert(!wrap.take(19, UINT32_MAX - 99, 0) && wrap.take(20, UINT32_MAX - 99, 0));
  assert(!quietForBackground(1749, 1000, 0) && quietForBackground(1750, 1000, 0));
  char level[4];
  for (int i = 0; i <= 100; ++i) assert(batteryText(i, level) == std::to_string(i));
  assert(!strcmp(batteryText(-1, level), "unknown") && !strcmp(batteryText(101, level), "unknown"));
  std::cout << "PASS · single 120 ms wake opportunity, key priority, 750 ms background quiet and "
               "battery text for all percentages and missing readings\n";
  RememberedPhone saved{1, {1, 2, 3, 4, 5, 0xc6}, 2};
  const uint8_t other[] = {1, 2, 3, 4, 5, 0xc7};
  const uint8_t rotating[] = {1, 2, 3, 4, 5, 0x46};
  assert(RememberedPhone::identity(1, rotating) == 0xff);
  assert(RememberedPhone::identity(0xff, saved.address) == 0xff);
  assert(RememberedPhone::identity(2, saved.address) == 0);
  assert(saved.restored(true, true, false, 3, saved.address));
  assert(saved.restored(true, true, false, 1, saved.address));
  assert(!saved.restored(false, true, false, 1, saved.address));
  assert(!saved.restored(true, false, false, 1, saved.address));
  assert(!saved.restored(true, true, true, 1, saved.address));
  assert(!saved.restored(true, true, false, 1, other));
  assert(!saved.restored(true, true, false, 0, saved.address));
  saved.mode = 0;
  assert(!saved.restored(true, true, false, 1, saved.address));
  for (int mask = 0; mask < 32; mask++) {
    uint8_t mode = mask >= 16 ? Delivery::option('A' + mask - 16)
                   : mask     ? Delivery::option('a' + mask - 1)
                              : 1;
    assert(Delivery::scope(mode) == mask);
    for (char kind : std::string("CDTSANRPWBLHZMJKI+")) {
      bool allowed = mask && (kind == 'Z' || (Delivery::flag(kind) & mask));
      assert(Delivery::permits(true, true, mode, 0, kind) == allowed);
      assert(Delivery::permits(true, true, mode, kind, '+') == allowed);
      assert(!Delivery::permits(true, false, mode, 0, kind));
      assert(!Delivery::permits(true, true, mode, 'W', kind) || (kind == '+' && (mask & 1)));
      assert(Delivery::permits(false, false, mode, 0, kind) == !strchr("WBLHZI", kind));
      assert(!Delivery::permits(true, true, mode, 0, 'I', true));
      assert(!Delivery::permits(true, true, mode, 'I', '+', true));
      assert(Delivery::permits(true, true, mode, 0, 'I') == bool(mask & 16));
    }
  }
  assert(Delivery::permits(true, true, 2, 0, 'W') && !Delivery::permits(true, true, 2, 0, 'B'));
  UpdatePlan schedule;
  const uint32_t now = 1798536600;
  assert(schedule.mode() == 'W' && !schedule.start(now, 20, true) && !schedule.start(now, -1, true));
  assert(!schedule.start(0, 90, true) && !schedule.start(now, 90, false));
  assert(schedule.start(now, 90, true) && schedule.mode() == 'P' && schedule.next == now + 1800);
  assert(!schedule.live(now - 1, 90, true) && !schedule.live(now, 19, true) &&
         !schedule.live(now + 14400, 90, true));
  for (int i = 1; i <= 8; i++) {
    assert(schedule.next == now + i * 1800 - (i == 8 ? 20 : 0));
    schedule.finish(schedule.next, true, false);
  }
  assert(schedule.mode() == 'W');
  schedule.automatic = 0;
  assert(schedule.start(now, 80, true));
  schedule.finish(now + 1801, false, false);
  assert(schedule.missed == 1 && schedule.active());
  schedule.finish(now + 3602, false, false);
  assert(schedule.mode() == 'O' && schedule.valid());
  schedule.start(now, 80, true);
  schedule.advance(now + 5500);
  assert(schedule.next == now + 7200);
  schedule.finish(now + 7200, true, true);
  assert(!schedule.active());
  PhoneCounts counts{};
  auto notify = [&](std::string value) {
    return counts.read(reinterpret_cast<const uint8_t*>(value.data()), value.size(), now);
  };
  assert(notify(R"({"at":1798536600,"apps":[{"name":"Travel","count":3}]})"));
  assert(counts.fresh(now - 1) && !counts.fresh(now - 121));
  assert(counts.fresh(now + 3599) && !counts.fresh(now + 3600) && counts.count[0] == 3);
  assert(!notify(R"({"at":1798536600,"apps":[{"name":"Mail","count":3,"text":"Hello"}]})"));
  assert(!notify(R"({"at":1798536600,"apps":[{"name":"Mail","count":100}]})"));
  assert(!notify(R"({"at":1798500000,"apps":[]})"));
  assert(notify(R"({"at":1798536600,"apps":[]})") && counts.size == 0);
  std::cout << "PASS · all 32 permission sets, default wake, eight checks, cutoff, misses, expiry and "
               "private counts\n";
  NearbyWindow extending;
  extending.start(100);
  extending.progress(32000);
  assert(!extending.expired(35100) && extending.expired(67000));
  for (uint32_t now = 35000; now < 180100; now += 20000) extending.progress(now);
  assert(!extending.expired(180099) && extending.expired(180100));
  NearbyWindow relay;
  NearbyWindow reconnect;
  reconnect.start(UINT32_MAX - 999);
  assert(!reconnect.wifiDue(3999, Delivery::Brief) && reconnect.wifiDue(4000, Delivery::Brief));
  assert(!reconnect.wifiDue(10999, Delivery::App) && reconnect.wifiDue(11000, Delivery::App));
  assert(!reconnect.retry(11001, true, false) && !reconnect.retry(11001, false, true));
  assert(reconnect.retry(11001, false, false) && !reconnect.retry(11002, false, false));
  assert(!reconnect.wifiDue(11002, Delivery::App));
  assert(!reconnect.expired(33999) && reconnect.expired(34000));
  reconnect.start(1000);
  assert(!reconnect.retry(33000, false, false));
  reconnect.complete(34100);
  assert(!reconnect.retry(34101, false, false));
  reconnect.end(34200, true);
  assert(!reconnect.retry(34201, false, false));
  assert(relay.due(0, true, true, true, false));
  assert(!relay.due(5000, false, true, true, false));
  assert(!relay.due(5000, true, false, true, false));
  assert(!relay.due(5000, true, true, false, false));
  assert(!relay.due(5000, true, true, true, true));
  assert(relay.due(5000, true, true, true, false));
  relay.start(5000);
  assert(!relay.due(20000, true, true, true, false));
  assert(!relay.expired(39999) && relay.expired(40000));
  relay.end(40000, false);
  assert(!relay.due(339999, true, true, true, false) && relay.due(340000, true, true, true, false));
  relay.start(340000);
  relay.complete(350000);
  assert(!relay.expired(352499) && relay.expired(352500));
  relay.end(352500, true);
  assert(!relay.due(2152499, true, true, true, false) && relay.due(2152500, true, true, true, false));
  relay.start(UINT32_MAX - 999);
  assert(relay.expired(34000));
  std::cout << "PASS · remembered identity, authenticated bond, weather-only "
               "gates and bounded windows"
            << std::endl;
  using Phase = PairWindow::Phase;
  static_assert(!PairWindow::secure(false, true, 16));
  static_assert(!PairWindow::secure(true, false, 16));
  static_assert(!PairWindow::secure(true, true, 15));
  static_assert(PairWindow::secure(true, true, 16));
  static_assert(PairWindow::onRead(Phase::Connecting, false) == Phase::Connecting);
  static_assert(PairWindow::onDisplay(Phase::Connecting) == Phase::Verify);
  static_assert(PairWindow::onRead(Phase::Failed, false) == Phase::Failed);
  static_assert(PairWindow::onDisplay(Phase::Failed) == Phase::Verify);
  static_assert(PairWindow::onRead(Phase::Verify, true) == Phase::Compare);
  static_assert(PairWindow::onRead(Phase::Ready, true) == Phase::Ready);
  static_assert(PairWindow::onRead(Phase::Lost, true) == Phase::Lost);
  static_assert(PairWindow::onDisplay(Phase::Lost) == Phase::Lost);
  PairTrace trace;
  using Event = PairTrace::Event;
  PairTrace::Record record{};
  char line[80];
  assert(!trace.pop(record));
  trace.push(21, Event::DisplayRequested);
  trace.push(101, Event::Encryption, 1027);
  trace.push(305, Event::Disconnect, 531);
  assert(trace.pop(record));
  record.format(line, sizeof(line));
  assert(!strcmp(line, "BLE t=21 event=display_requested value=0"));
  assert(trace.pop(record));
  record.format(line, sizeof(line));
  assert(!strcmp(line, "BLE t=101 event=encryption value=1027"));
  assert(trace.pop(record));
  record.format(line, sizeof(line));
  assert(!strcmp(line, "BLE t=305 event=disconnect value=531"));
  for (unsigned i = 0; i < PairTrace::capacity + 4; ++i) trace.push(i, Event::Connected);
  for (unsigned i = 0; i < PairTrace::capacity; ++i)
    assert(trace.pop(record) && record.at == i && record.event == Event::Connected);
  assert(trace.pop(record) && record.event == Event::Overflow && record.status == 4);
  assert(!trace.pop(record));
  std::cout << "PASS · protected pairing, retries, safe event formatting, "
               "trace wrap and overflow\n";
  PairWindow pairing;
  pairing.begin(UINT32_MAX - 20);
  assert(pairing.restart(40) && !pairing.settled(180) && pairing.settled(450));
  assert(pairing.restart(500) && pairing.stuck(6000));
  assert(pairing.restart(6100) && !pairing.restart(7700));
  assert(pairing.expired(180000));
  Controls keys;
  Press e{};
  uint32_t t = UINT32_MAX - 60;
  auto samples = [&](uint8_t state, int n) {
    int emitted = 0;
    for (int i = 0; i < n; ++i) {
      emitted += keys.sample(state, t, e);
      t += 5;
    }
    return emitted;
  };
  // Boot with power down, start polling before the first refresh, then release.
  assert(!samples(64, 8) && !samples(0, 6));
  for (int i = 0; i < 7; ++i) {
    uint8_t bit = 1 << i;
    assert(!samples(bit, 2) && !samples(0, 1));
    auto started = t;
    assert(samples(bit, 4) == 1 && e.key == K(i) && e.at == started);
    assert(!samples(0, 3) && !samples(bit, 2010));  // release bounce, ten-second hold
    assert(!samples(0, 5));
  }
  assert(!samples(12, 8) && !samples(0, 6));
  assert(samples(8, 5) == 1 && !samples(0, 5) && samples(8, 5) == 1);
  std::cout << "PASS · seven keys, startup, bounce, long hold, rapid taps and "
               "timer wrap\n";
}

static void iconTest() {
  Pixels bytes = frame();
  assert(session.focus() == 0);
  int checked = 0;
  for (auto key : {K::Right, K::Left}) {
    for (int i = 0; i < 7; ++i) {
      int from = session.focus();
      press(key);
      int to = session.focus();
      assert(to == move(from, 7, key));
      if (from / 6 != to / 6) {
        bytes = frame();
        continue;
      }
      auto before = bytes;
      auto w = session.highlight(bytes.data(), from);
      assert(w.x >= 0 && w.y >= 0 && !(w.x % 8) && !(w.w % 8) && w.x + w.w <= 800 && w.y + w.h <= 480);
      assert(bytes != before && bytes == frame());
      for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 800; x += 8)
          if (x < w.x || y < w.y || x >= w.x + w.w || y >= w.y + w.h)
            assert(bytes[y * 100 + x / 8] == before[y * 100 + x / 8]);
      ++checked;
    }
  }
  assert(checked == 10 && session.focus() == 0);
  press(K::Right);
  press(K::Right);
  session.highlight(bytes.data(), 0);
  assert(bytes == frame());
  press(K::Left);
  press(K::Left);
  assert(session.focus() == 0);
  std::cout << "PASS · forward, reverse and combined icon windows match full "
               "renders byte for byte\n";
}
static void briefTest() {
  auto page = [](int n, int pages = 3) {
    const auto* d = session.daily.daybook();
    assert(d && d->pages() == pages && d->pageNumber() == n);
  };
  page(1);
  auto highlights = frame("brief");
  press(K::Right);
  page(2);
  auto events = frame("agenda");
  press(K::Right);
  page(3);
  auto messages = frame("inbox");
  assert(highlights != events && events != messages && messages != highlights);
  press(K::Right);
  page(3);
  press(K::Left);
  page(2);
  assert(frame() == events);
  press(K::Left);
  page(1);
  assert(frame() == highlights);
  press(K::Open);
  page(2);
  press(K::Open);
  page(3);
  assert(frame() == messages);
  press(K::Open);
  page(1);
  press(K::Down);
  page(2);
  press(K::Down);
  page(3);
  press(K::Up);
  page(2);
  press(K::Up);
  page(1);
  // Deliver two separately sampled presses after a blocked refresh.
  Controls input;
  std::vector<Press> pending;
  Press p;
  for (uint32_t t = 0; t < 200; t += 5) {
    uint8_t state = t >= 30 && t < 70 ? 8 : t >= 100 && t < 140 ? 32 : 0;
    if (input.sample(state, t, p)) pending.push_back(p);
  }
  assert(pending.size() == 2 && pending[0].key == K::Right && pending[1].key == K::Down);
  press(pending[0].key);
  page(2);
  assert(frame() == events);
  press(pending[1].key);
  page(3);
  assert(frame() == messages);
  std::cout << "PASS · highlights, calendar, mail and agents via arrows, side "
               "keys and OK\n";
}
static void gamesTest() {
  PocketGames cargo, night;
  assert(cargo.start(1) && night.start(0));
  const char* routes[] = {"RR", "DLDRR", "RDRRUULL", "URRURULLLULD", "URRDLLLRUULLDDD", "DLLUURURDDULLDDRRR"};
  const unsigned patterns[] = {1u << 12, 0x10040, 0x21008, 0x110044, 0x01050101, 0x111411};
  for (unsigned i = 0; i < 6; i++) {
    assert(cargo.level() == i && night.level() == i && !cargo.solved() && !night.solved());
    assert(cargo.key(K::Right) && cargo.key(K::Open));
    for (const char* r = routes[i]; *r; ++r)
      assert(cargo.key(*r == 'L' ? K::Left : *r == 'R' ? K::Right : *r == 'U' ? K::Up : K::Down));
    unsigned cursor = 12;
    for (unsigned t = 0; t < 25; t++)
      if (patterns[i] & (1u << t)) {
        while (cursor % 5 != t % 5) {
          assert(night.key(K::Right));
          cursor = cursor / 5 * 5 + (cursor + 1) % 5;
        }
        while (cursor / 5 != t / 5) {
          assert(night.key(K::Down));
          cursor = (cursor + 5) % 25;
        }
        assert(night.key(K::Open));
      }
    assert(cargo.solved() && night.solved());
    assert(cargo.key(K::Open) && night.key(K::Open));
  }
  assert(!cargo.level() && !night.level());
  std::cout << "PASS · six Cargo Bay routes and six Night Shift switch "
               "patterns, restart and replay\n";
}
static void apps() {
  gamesTest();
  struct Date {
    int year, mon, day, hour, min, sec;
  };
  struct Cert {
    Date valid_from, valid_to;
    const Cert* next;
  };
  Cert ca{{2025, 1, 1, 0, 0, 0}, {2029, 1, 1, 0, 0, 0}, nullptr};
  Cert leaf{{2026, 12, 29, 9, 15, 0}, {2026, 12, 29, 9, 16, 0}, &ca};
  std::tm utc{};
  assert(!currentChain(&leaf, utc));
  utc.tm_year = 126;
  utc.tm_mon = 11;
  utc.tm_mday = 29;
  utc.tm_hour = 9;
  utc.tm_min = 14;
  utc.tm_sec = 59;
  assert(!currentChain(&leaf, utc));
  utc.tm_min = 15;
  utc.tm_sec = 0;
  assert(currentChain(&leaf, utc));
  assert(!currentChain<Cert>(nullptr, utc));
  utc.tm_min = 16;
  assert(currentChain(&leaf, utc));
  utc.tm_sec = 1;
  assert(!currentChain(&leaf, utc));
  utc.tm_sec = 0;
  ca.valid_to.year = 2025;
  assert(!currentChain(&leaf, utc));
  std::cout << "PASS · missing clock and certificate, future, boundary and "
               "expired chain"
            << std::endl;
  PhonePacket phone;
  auto send = [&](uint8_t kind, const std::string& data) {
    phone.reset();
    uint8_t header[] = {kind, uint8_t(data.size() >> 8), uint8_t(data.size())};
    assert(phone.accept(header, 3));
    for (size_t i = 0; i < data.size(); i += 19) {
      assert(!phone.complete());
      auto block = "+" + data.substr(i, 19);
      assert(phone.accept(reinterpret_cast<const uint8_t*>(block.data()), block.size()));
    }
    assert(phone.complete());
  };
  for (std::array<uint8_t, 3> invalid : std::vector<std::array<uint8_t, 3>>{{'P', 0, 2},
                                                                            {'W', 8, 1},
                                                                            {'A', 64, 1},
                                                                            {'N', 16, 1},
                                                                            {'R', 128, 1},
                                                                            {'C', 2, 1},
                                                                            {'D', 128, 1},
                                                                            {'D', 0, 0},
                                                                            {'X', 0, 3},
                                                                            {'+', 1, 1}})
    assert(!phone.accept(invalid.data(), invalid.size()));
  NetworkKey key;
  send('C', R"({"ssid":"Cafe","password":"short","token":"invalid"})");
  assert(!key.parse(phone.bytes.get(), phone.length));
  send('C', R"({"ssid":"Café","password":"testing1","token":")" + std::string(64, 'a') + R"("})");
  assert(key.parse(phone.bytes.get(), phone.length) && !strcmp(key.ssid, "Café"));
  send('D', R"({"format":"folio.day/1","source":"service","date":"2026-12-29","priority":"Library"})");
  DayTransfer publisher;
  assert(publisher.save(phone.bytes.get(), phone.length));
  send('D', R"({"format":"folio.day/1","source":"service","date":"2026-12-28","priority":"Outdated"})");
  assert(!publisher.save(phone.bytes.get(), phone.length));
  send('D',
       R"({"format":"folio.day/1","date":"2026-12-30","source":"service","priority":"Hi","token":"no"})");
  assert(!publisher.save(phone.bytes.get(), phone.length));
  assert(fs::remove(Storage.mount + "/Folio/today.day.json"));
  std::cout << "PASS · bounded Bluetooth messages, credentials and shared card "
               "publisher"
            << std::endl;
  assert(!session.inLibrary());
  buttonsTest();
  iconTest();
  session.daily.sync.linked = true;
  press(K::Open);
  assert(session.daily.failed() && !session.daily.isExample());
  press(K::Back);
  session.daily.sync.linked = false;
  std::tm uk{};
  assert(WallClock::local(1774745999, 1000, uk) && uk.tm_hour == 0);
  assert(WallClock::local(1774746000, 1000, uk) && uk.tm_hour == 2);
  assert(WallClock::local(1792889999, 1000, uk) && uk.tm_hour == 1 && uk.tm_min == 59);
  assert(WallClock::local(1792890000, 1000, uk) && uk.tm_hour == 1 && uk.tm_min == 0);
  assert(WallClock::local(1792890000, 330, uk) && uk.tm_hour == 6 && uk.tm_min == 30);
  int zone{};
  time_t epoch{};
  send('T', R"({"utc":1798536600,"zone":1000})");
  assert(Bundle::timePacket(phone.bytes.get(), phone.length, epoch, zone) && zone == 1000 &&
         epoch == 1798536600);
  send('T', R"({"utc":1798536600,"zone":1001})");
  assert(!Bundle::timePacket(phone.bytes.get(), phone.length, epoch, zone));
  auto& weather = session.daily.weather;
  send('P', "2");
  assert(phone.complete() && phone.kind == 'P' && phone.bytes.get()[0] == '2');
  auto fromPhone = [&](const std::string& value) {
    send('W', value);
    return weather.phone(phone.bytes.get(), phone.length);
  };
  auto sync = [&](std::string sky) {
    send('S', R"({"format":"folio.sync/1","utc":1798536600,"day":null,"sky":)" + sky + "}");
    Bundle b;
    return b.save(phone.bytes.get(), phone.length, weather, publisher);
  };
  DeviceInfo now{2026, 12, 29, 9, 41, 82};
  auto forecast = [&](const char* name, int hour, const std::string& condition) {
    auto payload =
        R"({"town":"Seaport","date":"2026-12-29","rise":494,"set":971,"temp":8,"feels":6,"wind":10,"days":[{"low":5,"high":9,"rain":80,"condition":"Rain"},{"low":4,"high":8,"rain":20,"condition":"Partly cloudy"},{"low":2,"high":6,"rain":10,"condition":"Clear"}],"at":)" +
        std::to_string(hour * 60 + 30) + R"(,"condition":")" + condition + "\"}";
    assert(sync(payload));
    assert(fromPhone(payload));
    assert(weather.latest.recent(2026, 12, 29, hour * 60 + 59));
    assert(!weather.latest.recent(2026, 12, 29, hour * 60 + 60));
    assert(!weather.latest.recent(2026, 12, 28, hour * 60 + 30));
    auto stale = payload;
    stale.replace(stale.find("\"at\":") + 5, std::to_string(hour * 60 + 30).size(), "1");
    assert(!fromPhone(stale));
    assert(!fromPhone(payload.substr(0, payload.size() - 1) + R"(,"day":null})"));
    assert(!fromPhone(R"({"disabled":true,"day":null})"));
    assert(!fromPhone(R"({"day":null})"));
    assert(weather.latest.at == hour * 60 + 30);
    now.hour = hour;
    assert(weather.latest.fresh(now));
    Pixels bytes;
    session.paint(bytes.data(), now);
    std::ofstream(std::string("daily-") + name + ".raw", std::ios::binary)
        .write(reinterpret_cast<char*>(bytes.data()), bytes.size());
    return bytes;
  };
  auto clear = forecast("sun", 12, "Clear");
  assert(forecast("snow", 12, "Snow") != clear);
  assert(forecast("moon", 21, "Clear") != clear);
  assert(forecast("rain", 9, "Rain") != clear);
  assert(!sync(R"({"town":"Seaport"})"));
  assert(sync("null") && weather.latest.fresh(now));
  now.hour = 13;
  assert(!weather.latest.fresh(now));
  Weather reload;
  reload.begin();
  assert(reload.latest.valid() && reload.latest.temp == 8);
  press(K::Right);
  press(K::Right);
  press(K::Open);
  frame("weather");
  assert(session.allowWeather() && !session.canReceive());
  assert(fromPhone(R"({"disabled":true})") && !weather.latest.valid());
  frame("weather-disabled");
  press(K::Back);
  press(K::Left);
  press(K::Left);
  assert(fromPhone(R"({"disabled":true})") && !weather.latest.valid());
  assert(sync(R"({"disabled":true})") && !weather.latest.valid());
  std::cout << "PASS · London clock changes, offset, forecast before "
               "publication, cached/stale/off and sky "
               "changes\n";
  auto appsHome = frame("launcher");
  usbTest(appsHome, "apps");
  press(K::Down);
  assert(session.inLibrary());
  auto reading = frame("reading");
  assert(tabsMatchSelection(appsHome, reading));
  press(K::Up);
  assert(frame() == appsHome);
  press(K::Open);
  assert(session.daily.isExample());
  briefTest();
  press(K::Back);
  file(
      "/Folio/today.day.json",
      R"({"format":"folio.day/1","source":"manual","date":"2026-12-29","priority":"Only a priority","partial":true})");
  press(K::Open);
  assert(session.daily.daybook()->pages() == 1);
  auto shortBrief = frame("short");
  press(K::Right);
  assert(frame() == shortBrief);
  press(K::Back);
  std::string longDay = R"({"format":"folio.day/1","source":"agent","date":"2026-12-29","priority":")";
  longDay += std::string(110, 'W') + R"(","weather":")" + std::string(70, 'W') + R"(","events":[)";
  for (int i = 0; i < 6; ++i) {
    if (i) longDay += ",";
    longDay += R"({"time":"12:00","name":")" + std::string(90, 'W') + R"(","detail":")" +
               std::string(200, 'W') + R"("})";
  }
  longDay += R"(],"agents":[{"name":"Test agent"}],"emails":[{"name":"An email"}]})";
  file("/Folio/today.day.json", longDay);
  press(K::Open);
  auto* details = session.daily.daybook();
  assert(details && details->pages() > 3);
  auto previous = frame("long-brief");
  for (int n = 2; n <= details->pages(); n++) {
    press(K::Down);
    assert(details->pageNumber() == n);
    auto rendered = frame();
    assert(rendered != previous);
    previous = rendered;
  }
  press(K::Back);
  file("/Folio/today.day.json", "{}");
  press(K::Open);
  assert(session.daily.failed());
  frame("unavailable");
  press(K::Back);
  file("/Folio/today.day.json",
       R"({"format":"folio.day/1","source":"agent","date":"2026-12-29","partial":true,
    "agents":[{"name":"Tomorrow’s agenda is ready","time":"Assistant","detail":"Two calls and a morning set aside for reading."}]})");
  for (int i = 0; i < 4; ++i) press(K::Right);
  press(K::Open);
  assert(!session.daily.isExample() && !session.daily.failed());
  auto originalAgents = frame("agents");
  press(K::Back);
  std::string note =
      R"({"format":"folio.agent/1","date":"2026-12-29","agents":[{"name":"Choose a cover","time":"Design assistant","detail":"The harbour and forest designs are ready. Which one should I use?"}]})";
  assert(receive('N', note) == "updated" && receive('N', note) == "updated");
  assert(receive('N', "{}") == "invalid");
  press(K::Open);
  assert(session.daily.daybook()->pages() == 2);
  assert(originalAgents != frame("personal"));
  press(K::Right);
  frame("original");
  assert(session.daily.daybook()->pageNumber() == 2);
  press(K::Back);
  fs::remove(Storage.mount + "/Folio/agents.json");
  press(K::Open);
  assert(originalAgents == frame());
  press(K::Back);
  press(K::Right);
  press(K::Open);
  auto shelfFrame = frame("shelf");
  auto shelf = session.daily.shelfView();
  assert(shelf && !shelf->isCompact() && shelf->selection() == 0);
  press(K::Left);
  assert(shelf->selection() == 3 + PocketGames::count);
  frame("shelf-more");
  press(K::Down);
  assert(shelf->selection() == 3 + PocketGames::count && shelf->isCompact());
  frame("shelf-list");
  press(K::Back);
  press(K::Open);
  assert(session.daily.shelfView()->isCompact());
  press(K::Down);
  assert(frame() == shelfFrame);
  std::cout << "PASS · 3 and 6 app views, page wrap, row retention and view "
               "setting\n";
  for (int i=0; i<PocketGames::count-1; ++i) press(K::Left);
  press(K::Up);
  assert(session.daily.pins.index("#cargo") == 0);
  Pins restoredPins;
  restoredPins.begin();
  assert(restoredPins.index("#cargo") == 0);
  press(K::Back);
  press(K::Right);
  press(K::Right);
  press(K::Right);
  assert(session.daily.focus() == 1);
  frame("pinned");
  press(K::Open);
  assert(!session.daily.failed() && !session.daily.atHome());
  frame("direct");
  press(K::Back);
  assert(session.daily.atHome());
  press(K::Back);
  assert(!session.daily.pins.list.count);
  press(K::Left);
  press(K::Left);
  press(K::Open);
  assert(frame() == shelfFrame);
  for (int i=0; i<PocketGames::count-1; ++i) press(K::Left);
  press(K::Open);
  auto bay = frame("cargo");
  press(K::Right);
  assert(frame() != bay);
  press(K::Right);
  auto solved = frame("cargo-win");
  press(K::Back);
  press(K::Open);
  assert(frame() == solved);
  press(K::Back);
  press(K::Left);
  press(K::Open);
  auto town = frame("night");
  press(K::Open);
  assert(frame("night-win") != town);
  press(K::Open);
  auto second = frame("night-two");
  press(K::Back);
  press(K::Open);
  assert(frame() == second);
  press(K::Back);
  for (int i=0; i<PocketGames::count; ++i) press(K::Right);
  assert(frame() == shelfFrame);
  press(K::Open);
  auto before = frame("recipe");
  press(K::Open);
  auto after = frame("recipe2");
  assert(before != after && !session.daily.failed());
  press(K::Back);
  press(K::Back);
  press(K::Open);
  press(K::Open);
  assert(frame() == after);
  press(K::Back);
  press(K::Back);
  const std::string app =
      R"({"format":"folio.app/1","id":"match","name":"Practice","description":"Count your practice sessions.","icon":"flag","fields":[{"id":"n","min":0,"max":9,"start":0}],"screens":[{"id":"play","heading":"Sessions {n}","caption":"Practice makes perfect","actions":[{"label":"Done","changes":[{"field":"n","op":"add","value":1}]}]}]})";
  assert(receive('A', app) == "installed" && receive('A', app) == "installed");
  assert(receive('A', std::string(app).replace(app.find("Practice"), 8, "Changed")) == "duplicate");
  assert(receive('A', std::string(app).replace(app.find("match"), 5, "../bad")) == "invalid");
  press(K::Open);
  press(K::Open);
  assert(frame() == after);
  press(K::Back);
  for (int i = 0; i < 4; i++) press(K::Right);
  frame("installed-list");
  press(K::Open);
  const auto fresh = frame();
  press(K::Open);
  const auto changed = frame("installed-app");
  assert(fresh != changed);
  press(K::Back);
  press(K::Back);
  assert(receive('A', app) == "installed");
  press(K::Open);
  for (int i = 0; i < 4; i++) press(K::Right);
  press(K::Open);
  assert(frame() == changed);
  press(K::Back);
  press(K::Back);
  for (int i = 1; i <= 8; i++)
    assert(receive('A', std::string(app).replace(app.find("match"), 5, "app_" + std::to_string(i))) ==
           (i == 8 ? "full" : "installed"));
  file("/Folio/apps.json", "bad shelf");
  assert(receive('A', app) == "card");
  press(K::Open);
  assert(session.daily.failed());
  press(K::Back);
  file("/Folio/apps.json", folio::SHELF);
  press(K::Open);
  assert(!session.daily.failed());
  press(K::Back);
  press(K::Right);
  press(K::Open);
  frame("about");
  auto& display = session.daily.display;
  Pixels motion;
  assert(!session.motionFrame(motion.data(), 0));
  press(K::Right);
  press(K::Right);
  press(K::Down);
  frame("display");
  press(K::Back);
  assert(!display.saved.motion && !display.visible);
  press(K::Left);
  press(K::Up);
  press(K::Open);
  SleepArt savedArt;
  savedArt.begin();
  assert(savedArt.saved.motion == 1);
  for (const char* theme : {"waves", "clouds", "vista"}) {
    session.prepareSleep();
    Pixels previous{};
    for (int i = 0; i < 3; i++) {
      if (i < 2)
        assert(session.motionFrame(motion.data(), i));
      else
        session.sleep(motion.data());
      assert(previous != motion);
      std::ofstream(std::string("daily-") + theme + std::to_string(i) + ".raw", std::ios::binary)
          .write(reinterpret_cast<char*>(motion.data()), motion.size());
      previous = motion;
    }
    SleepArt rebootArt;
    rebootArt.begin();
    assert(rebootArt.saved.next == display.saved.next);
  }
  assert(!display.saved.next);
  press(K::Right);
  press(K::Right);
  press(K::Down);
  press(K::Open);
  assert(!session.motionFrame(motion.data(), 0) && display.saved.choice == SleepArt::Waves);
  std::cout << "PASS · pinned game, direct open and removal, sleep settings, "
               "rotation, cancel and two "
               "transition frames\n";
  press(K::Open);
  auto& panel = session.daily.sync;
  assert(panel.visible && !session.canReceive());
  panel.pairAfterFetch = true;
  press(K::Right);
  assert(panel.pairAfterFetch && panel.row == 0);
  press(K::Back);
  assert(panel.visible && !panel.pairAfterFetch && panel.action == SyncPanel::Action::None);
  panel.message = "Open Folio on your Android phone.";
  auto footer = frame("sync");
  assert(ink(footer, 32, 764) && ink(footer, 137, 778));
  assert(!ink(footer, 148, 764));
  press(session.map(bottomKeys[0]));
  assert(!panel.visible);
  press(session.map(bottomKeys[1]));
  assert(panel.visible);
  press(K::Open);
  assert(panel.action == SyncPanel::Action::Pair);
  panel.action = SyncPanel::Action::None;
  panel.pairing = true;
  strcpy(panel.code, "467195");
  strcpy(panel.match, "3842");
  panel.message = "Can’t find Folio? Press Retry.";
  const auto pairingScreen = frame("pair");
  panel.remembered = true;
  assert(frame("remembered-phone") != pairingScreen);
  panel.remembered = false;
  panel.recovering = true;
  frame("recovery");
  panel.recovering = false;
  press(K::Open);
  assert(panel.action == SyncPanel::Action::Retry);
  panel.action = SyncPanel::Action::None;
  panel.phase = SyncPanel::Phase::Connecting;
  const auto finding = frame("connecting");
  strcpy(panel.code, "299989");
  assert(finding == frame());
  panel.phase = SyncPanel::Phase::Failed;
  const auto paused = frame("paused");
  strcpy(panel.code, "467195");
  assert(paused == frame() && paused != finding);
  press(K::Open);
  assert(panel.action == SyncPanel::Action::Retry);
  panel.action = SyncPanel::Action::None;
  panel.phase = SyncPanel::Phase::Verify;
  panel.message = "Only enter this code on your own phone.";
  const auto challenge = frame("verify");
  strcpy(panel.code, "299989");
  assert(challenge != frame());
  strcpy(panel.code, "467195");
  panel.phase = SyncPanel::Phase::Compare;
  frame("compare");
  panel.phase = SyncPanel::Phase::Ready;
  panel.relayReview.pending = true;
  strcpy(panel.relayReview.host, "relay.example.org");
  frame("relay-confirm");
  press(K::Open);
  assert(panel.action == SyncPanel::Action::None);
  panel.relayReview.shown(200);
  press(K::Open);
  assert(panel.action == SyncPanel::Action::RelayApprove && panel.visible);
  panel.action = SyncPanel::Action::None;
  memset(panel.relayReview.host, 'W', 253);
  panel.relayReview.host[63] = panel.relayReview.host[127] = panel.relayReview.host[191] = '.';
  strcpy(panel.relayReview.host + 249, ".org");
  panel.relayStored = true;
  frame("relay-replace");
  press(K::Back);
  assert(panel.action == SyncPanel::Action::RelayDecline && panel.visible);
  panel.relayReview = {};
  panel.relayStored = false;
  panel.action = SyncPanel::Action::None;
  panel.notice = PhoneNotice::receipt('T', true);
  assert(!strcmp(panel.notice.title, "Phone connected"));
  panel.message = "Clock set from phone.";
  press(K::Back);
  assert(!panel.visible && panel.pairing);
  panel.visible = true;
  assert(panel.action == SyncPanel::Action::None);
  DeviceInfo linked{2026, 12, 29, 9, 41, 82};
  linked.bluetooth = linked.usb = true;
  session.paint(motion.data(), linked);
  std::ofstream("daily-connected.raw", std::ios::binary)
      .write(reinterpret_cast<char*>(motion.data()), motion.size());
  press(K::Open);
  assert(panel.action == SyncPanel::Action::Stop);
  panel.notice.end(false, false);
  assert(!strcmp(panel.notice.title, "Clock set"));
  panel.notice = PhoneNotice::receipt('C', true);
  assert(panel.notice.network && !strcmp(panel.notice.title, "Wi-Fi saved"));
  frame("wifi-saved");
  panel.receiving = true;
  frame("receiving");
  panel.receiving = false;
  panel.notice = PhoneNotice::receipt('A', true);
  frame("installed");
  panel.notice = PhoneNotice::receipt('N', true);
  frame("agent-saved");
  panel.notice = PhoneNotice::receipt('R', true);
  frame("shared");
  panel.notice.end(true, false);
  assert(panel.notice.problem);
  frame("interrupted");
  panel.notice = PhoneNotice::receipt('S', true, true, true);
  panel.notice.end(false, false);
  assert(!panel.notice.problem && !strcmp(panel.notice.title, "Sync complete"));
  frame("synced");
  panel.pairing = false;
  frame("finished");
  panel.notice = {};
  panel.linked = true;
  press(K::Right);
  press(K::Open);
  assert(panel.action == SyncPanel::Action::Pull);
  panel.action = SyncPanel::Action::None;
  press(K::Right);
  press(K::Open);
  assert(panel.wifi.view == WifiPanel::Scanning);
  panel.wifi.scanned(WifiSurvey{}, true);
  press(K::Back);
  assert(!panel.wifi.showing() && panel.visible && panel.action == SyncPanel::Action::None);
  panel = SyncPanel{};
  assert(!panel.visible);
  // An intentionally long synthetic timeout exercises the diagnostic line.
  DeviceInfo sample{2026, 12, 29, 9, 41, 82, {10001, 10002, 30003, 8}, "Right", 2};
  Pixels check;
  session.paint(check.data(), sample);
  std::ofstream("daily-test-timing.raw", std::ios::binary)
      .write(reinterpret_cast<char*>(check.data()), check.size());
  assert(session.map(K::Open) == K::Open);
  press(K::Down);
  press(K::Back);
  assert(session.map(K::Back) == K::Back && !session.daily.atHome());
  press(K::Down);
  press(K::Open);
  assert(session.map(K::Open) == K::Back && session.map(K::Back) == K::Open);
  for (auto key : {K::Left, K::Right, K::Up, K::Down, K::Power}) assert(session.map(key) == key);
  press(session.map(bottomKeys[0]));
  auto reversed = frame("sync-swapped");
  assert(panel.visible && ink(reversed, 148, 764) && !ink(reversed, 32, 764));
  press(session.map(bottomKeys[1]));
  assert(!panel.visible);
  Daily reboot;
  reboot.begin();
  assert(reboot.map(K::Open) == K::Back);
  press(K::Down);
  press(session.map(K::Back));
  assert(session.map(K::Open) == K::Open);
  Daily restored;
  restored.begin();
  assert(restored.map(K::Open) == K::Open);
  file("/Folio/core/buttons.1", "incomplete");
  file("/Folio/core/buttons.0", "also incomplete");
  Daily damaged;
  damaged.begin();
  assert(damaged.map(K::Open) == K::Open);
  std::cout << "PASS · OK and Back swap, cancellation, persistence, "
               "restoration and corrupt record\n";
  press(K::Back);
  press(K::Down);
  assert(session.inLibrary());
  auto clip = [](int n, const std::string& body) {
    return R"({"format":"folio.clip/1","title":"A morning by the harbour","at":)" + std::to_string(n) + "," +
           body + "}";
  };
  assert(receive('R', clip(1, R"("pixels":"abc")")) == "invalid");
  std::string article =
      "The water was still when we reached the quay. Beyond "
      "the bridge, a lone gull turned over the rooftops. ";
  for (int i = 0; i < 5; i++) article += article;
  assert(receive('R', clip(1, "\"text\":\"" + article + "\"")) == "shared");
  assert(receive('R', clip(2, "\"text\":\"" + article + "\"")) == "shared");
  assert(!Storage.exists("/Folio/inbox-1.json"));
  std::string pattern;
  for (int y = 0; y < 480; y++)
    for (int x = 0; x < 360; x += 6) pattern += ((x / 30 + y / 30) % 2) ? 'A' : '/';
  assert(receive('R', clip(3, "\"pixels\":\"" + pattern + "\"")) == "shared");
  press(K::Left);
  frame("reading-inbox");
  press(K::Open);
  assert(!session.home.atHome());
  frame("clips");
  press(K::Open);
  auto photo = frame("photo");
  press(K::Open);
  frame("cover-check");
  press(K::Back);
  assert(display.saved.choice != SleepArt::Photo && !Storage.exists(Picture::cover));
  press(K::Open);
  press(K::Open);
  assert(display.saved.choice == SleepArt::Photo && !session.motionFrame(motion.data(), 0));
  SleepArt cover;
  cover.begin();
  assert(cover.saved.choice == SleepArt::Photo);
  session.sleep(motion.data());
  assert(ink(motion, 60, 160) && !ink(motion, 90, 160));
  cover.open();
  cover.key(K::Left);
  cover.key(K::Open);
  display.begin();
  assert(display.saved.choice == SleepArt::Minimal);
  assert(ink(photo, 60, 210) && !ink(photo, 90, 210) && ink(photo, 419, 689));
  press(K::Back);
  press(K::Right);
  press(K::Open);
  auto first = frame("article");
  press(K::Right);
  assert(frame() != first);
  press(K::Left);
  assert(frame() == first);
  press(K::Back);
  press(K::Back);
  assert(session.home.atHome());
  press(K::Right);
  for (int i = 4; i <= 10; i++)
    assert(receive('R', clip(i, "\"text\":\"item " + std::to_string(i) + "\"")) == "shared");
  folio::Packet newest;
  const std::string extra = R"({"format":"folio.clip/1","title":"Overflow","at":101,"text":"Stay queued."})";
  assert(!strcmp(saveArticle(reinterpret_cast<const uint8_t*>(extra.data()), extra.size()), "full"));
  assert(newest.file("/Folio/inbox-0.json", 32768) && newest.root()["at"] == 10 &&
         !Storage.exists("/Folio/inbox-8.json"));
  std::cout << "PASS · app install, progress, duplicate ID, shelf full, agent "
               "updates, Inbox paging, image pixels and retention\n";
  std::cout << "PASS · Example and card agent data, corrupt inputs, bundled "
               "and imported shelf, app state\n";
}
#include "wifi.h"
#include "game-log.h"
static void homesTest(const std::vector<uint8_t>& font, const std::vector<uint8_t>& serif) {
  fs::create_directory(Storage.mount + "/Folio");
  auto boot = [&](Session& s) {
    assert(s.begin(font.data(), font.size(), true) && s.addSerif(serif.data(), serif.size()));
  };
  auto sequence = [](std::initializer_list<K> keys) {
    for (K k : keys) press(k);
  };
  wifiTests();
  gameLogTest();
  // A reader without an account, Wi-Fi, books or a brief.
  Session empty;
  boot(empty);
  Pixels pixels;
  empty.paint(pixels.data(), {2026, 12, 29, 9, 41, 82});
  assert(hasMark(pixels) && empty.inLibrary() && empty.canReceive());
  std::ofstream("daily-read-empty.raw", std::ios::binary)
      .write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
  empty.key(K::Open);
  assert(!empty.canReceive() && !empty.library.current());
  empty.key(K::Back);
  auto& delivery = empty.daily.sync;
  delivery.relayStored = delivery.relayReady = delivery.linked = true;
  empty.key(K::Right);
  empty.paint(pixels.data(), {2026, 12, 29, 9, 41, 82});
  std::ofstream("daily-relay-read.raw", std::ios::binary)
      .write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
  empty.key(K::Open);
  assert(empty.homes.inTools() && delivery.downloadsVisible);
  empty.key(K::Open);
  assert(delivery.action == SyncPanel::Action::RelayNow);
  delivery.action = SyncPanel::Action::None;
  empty.key(K::Back);
  empty.key(K::Back);
  delivery.relayStored = delivery.relayReady = delivery.linked = false;
  empty.key(K::Left);
  empty.key(K::Down);
  empty.key(K::Open);
  assert(empty.daily.sync.action == SyncPanel::Action::Pair && !empty.daily.isExample());
  // Phone notes must be reachable without enabling the Daily Brief service.
  assert(
      receive(
          'N',
          R"({"format":"folio.agent/1","date":"2026-12-28","agents":[{"name":"Map ready","time":"Walks","detail":"The footbridge is open."}]})") ==
      "updated");
  empty.daily.sync.action = SyncPanel::Action::None;
  empty.key(K::Back);
  empty.paint(pixels.data(), {2026, 12, 29, 9, 41, 82});
  std::ofstream("daily-today-standalone.raw", std::ios::binary)
      .write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
  empty.key(K::Right);
  empty.key(K::Open);
  assert(empty.daily.daybook() && empty.daily.daybook()->fromPhone() && !empty.daily.isExample());
  empty.key(K::Back);

  auto& lib = session.library;
  lib.add("/Low-Water.epub");
  boot(session);
  assert(session.inLibrary() && session.canReceive() && session.focus() == 0);
  auto first = frame("read-first");
  sequence({K::Open, K::Down});
  assert(lib.current() && !session.canReceive());
  auto pos = lib.current()->position();
  press(K::Back);
  assert(!lib.current() && frame() != first && session.home.hasBook());
  press(K::Down);
  assert(session.showingToday());
  auto blank = frame("today-empty");
  DayTransfer publish;
  std::string day =
      R"({"format":"folio.day/1","date":"2026-12-29","source":"manual",
      "priority":"Choose two prints for the winter exhibition.",
      "calls":[{"name":"Framing studio","time":"11:30","detail":"Bring the two small proofs. The oak frame is ready to collect."}],
      "emails":[{"name":"Proofs ready for review","time":"Print room","detail":"The lab sent three new proofs. Choose a pair by Thursday to keep the January slot."}],
      "agents":[{"name":"Travel plan ready","time":"Trip planner","detail":"The 10:15 train leaves time for lunch before the gallery opens. Review the route on your phone. No tickets booked."}]})";
  assert(publish.save(reinterpret_cast<const uint8_t*>(day.data()), day.size()));
  auto& weather = session.daily.weather.latest;
  strcpy(weather.town, "Seaport");
  strcpy(weather.date, "2026-12-29");
  weather.at = 570;
  weather.rise = 494;
  weather.set = 971;
  weather.temp = 8;
  weather.code = 1;
  weather.feels = 6;
  weather.wind = 9;
  weather.days[0] = {5, 9, 30, 1};
  weather.days[1] = {4, 8, 20, 1};
  weather.days[2] = {2, 7, 10, 0};
  assert(blank != frame("today"));
  session.paint(pixels.data(), {2026, 12, 30, 9, 41, 82});
  std::ofstream("daily-today-stale.raw", std::ios::binary)
      .write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
  assert(frame() != pixels);
  auto testHighlights = [](int n) {
    auto pixels = frame();
    for (int i = 0; i < n; ++i) {
      assert(session.focus() == i);
      press(K::Right);
      auto before = pixels;
      auto w = session.highlight(pixels.data(), i);
      assert(session.sameHints(i) && session.focus() == (i + 1) % n);
      assert(w.x >= 0 && w.y >= 0 && !(w.x % 8) && !(w.w % 8) && w.x + w.w <= 800 && w.y + w.h <= 480);
      assert(pixels != before && pixels == frame());
      for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 800; x += 8)
          if (x < w.x || y < w.y || x >= w.x + w.w || y >= w.y + w.h)
            assert(pixels[y * 100 + x / 8] == before[y * 100 + x / 8]);
    }
  };
  testHighlights(5);
  auto& phoneUI = session.daily.sync;
  phoneUI.mask = 15;
  phoneUI.counts = {1798536600, {"Messages", "Calendar", "Rail"}, {3, 2, 1}, 3};
  strcpy(phoneUI.observed, "09:30");
  frame("today-phone");
  testHighlights(6);
  sequence({K::Left, K::Open});
  assert(phoneUI.countsView && !session.canReceive());
  frame("phone-counts");
  sequence({K::Back, K::Right});
  phoneUI.mask = 0;
  const char* pages[] = {"today-brief", "today-calendar", "today-mail", "today-agents", "today-weather"};
  for (auto name : pages) {
    press(K::Open);
    assert(!session.canReceive() && !session.daily.isExample() && !session.daily.failed());
    frame(name);
    if (!strcmp(name, "today-agents")) {
      auto* page = session.daily.daybook();
      assert(page && page->pages() == 2 && !page->fromPhone());
      press(K::Right);
      assert(page->fromPhone());
      frame("today-older-update");
    }
    sequence({K::Back, K::Right});
  }
  press(K::Down);  // Today -> Apps. Installed apps launch directly from home.
  auto appTab = frame("apps-tab");
  testHighlights(4);
  press(K::Open);
  assert(session.daily.shelfView() && session.daily.shelfView()->inApp() && !session.canReceive());
  frame("apps-direct");
  press(K::Back);
  assert(session.canReceive() && session.focus() == 0 && frame() == appTab);
  press(K::Down);
  auto withoutCard = [](auto action) {
    const auto card = Storage.mount;
    file("/unavailable", "not a directory");
    Storage.mount += "/unavailable";
    action();
    Storage.mount = card;
    assert(fs::remove(card + "/unavailable"));
  };
  const auto gamesTab = frame("games-tab");
  testHighlights(PocketGames::count);
  for (int i = 2; i < PocketGames::count; ++i) {
    int marks = 0;
    for (int x = 38; x < 80; ++x)
      for (int v = 0; v < 42; ++v) marks += ink(gamesTab, x, AppsTab::top(i) + 21 + v);
    assert(marks > 100);  // Starboard sits below the arcade playfield’s 512 px clip.
    for (int j=0; j<i; ++j) press(K::Right);
    press(K::Open);
    assert(session.daily.inGame());
    assert(session.daily.timedGame() == i - 2);
    const auto initial = frame();
    assert(initial == frame()); // A redraw cannot move the ball or ship.
    sequence({K::Open, K::Right, K::Up, K::Left, K::Down});
    auto moved = frame(i == 2 ? "orbit" : i == 3 ? "wall" : "table");
    assert(initial != moved);
    press(K::Back);
    const auto guide = frame(i == 2 ? "orbit-help" : i == 3 ? "wall-help" : "table-help");
    assert(guide != moved && session.daily.inGame() && session.daily.timedGame() == -1);
    press(K::Right);
    assert(frame("game-restart") != guide);
    press(K::Back);
    assert(frame() == guide);
    press(K::Open);
    assert(frame() == moved);
    if (i == 2) {
      session.prepareSleep();
      assert(fs::exists(Storage.mount + "/Folio/core/arc-orbit.1"));
      session.prepareSleep();
      assert(!fs::exists(Storage.mount + "/Folio/core/arc-orbit.0"));  // No extra write.
    }
    if (i == 3) {
      // A temporary write failure must leave the board intact until Retry succeeds.
      withoutCard([&] { sequence({K::Back, K::Back}); });
      assert(session.daily.inGame() && !session.canReceive());
      auto failed = frame("game-save-failed");
      assert(failed != moved);
      press(K::Back);
      assert(frame() == moved);
      withoutCard([&] { sequence({K::Back, K::Back}); });
      press(K::Right);
      assert(frame("game-discard") != failed);
      press(K::Back);
      assert(frame() == failed);
      press(K::Open);
    } else sequence({K::Back, K::Back});
    assert(session.canReceive());
    press(K::Open);
    assert(moved == frame()); // Includes trails and remaining ammunition.
    if (i == 3) {
      // A blocked second slot cannot prevent sleep or replace the last good save.
      const auto blocked = Storage.mount + "/Folio/core/arc-wall.0";
      assert(fs::create_directory(blocked));
      press(K::Open);
      assert(frame() != moved);
      const auto style = session.daily.display.saved;
      session.daily.display.saved = {SleepArt::Waves, 0, 1};
      assert(session.motionFrame(pixels.data(), 0));
      const auto warning = frame("game-save-sleep", true);
      assert(!session.motionFrame(pixels.data(), 0));
      sequence({K::Back, K::Back, K::Open});  // Retry fails again.
      assert(session.daily.inGame());
      sequence({K::Right, K::Open});  // Explicitly leave unsaved.
      assert(session.canReceive());
      assert(fs::remove(blocked));
      session.prepareSleep();
      assert(session.motionFrame(pixels.data(), 0));
      session.sleep(pixels.data());
      assert(pixels != warning);
      session.daily.display.saved = style;
      press(K::Open);
      assert(frame() == moved);
    }
    if (i == 4) {
      sequence({K::Back, K::Right, K::Open});
      assert(frame() == initial);
    }
    sequence({K::Back, K::Back});
    for (int j=0; j<i; ++j) press(K::Left);
  }
  // The Classic layout opens pinned games through Shelf instead of Daily.
  for (const char* id : {"#orbit", "#cargo"}) {
    Shelf shelf;
    assert(!shelf.open(nullptr, id) && shelf.inApp());
    assert(shelf.timedGame() == (!strcmp(id, "#orbit") ? 0 : -1));
    assert(!shelf.key(K::Right));
    if (!strcmp(id, "#orbit")) assert(!shelf.key(K::Back) && shelf.inApp());
    withoutCard([&] { assert(!shelf.key(K::Back) && shelf.inApp()); });
    assert(!shelf.key(K::Open) && !shelf.inApp());
  }
  std::cout << "PASS · arcade icons, resume, retry, confirmed discard and sleep on save failure\n";
  press(K::Open);
  assert(session.daily.inGame());
  press(K::Back);
  assert(session.canReceive());
  press(K::Down);
  assert(session.inLibrary());
  // Passive arrival refreshes Apps without moving the cursor or restarting the view.
  assert(!session.homes.appInstalled());
  sequence({K::Up, K::Up});
  assert(frame() == appTab);
  const std::string app =
      R"({"format":"folio.app/1","id":"match","name":"Practice","description":"Count your practice sessions.","icon":"flag","fields":[{"id":"n","min":0,"max":9,"start":0}],"screens":[{"id":"play","heading":"Sessions {n}","caption":"Practice makes perfect","actions":[{"label":"Done","changes":[{"field":"n","op":"add","value":1}]}]}]})";
  for (int i = 0; i < 3; i++) {
    auto def = std::string(app).replace(app.find("match"), 5, "practice" + std::to_string(i));
    assert(receive('A', def) == "installed");
  }
  assert(session.homes.appInstalled() && session.focus() == 0 && frame() != appTab);
  press(K::Left);
  assert(session.focus() == 6);
  auto last = frame("apps-last");
  press(K::Open);
  assert(session.daily.shelfView() && session.daily.shelfView()->inApp() &&
         session.daily.shelfView()->selection() == 6);
  press(K::Back);
  assert(!*PhoneInstall::arrival && session.focus() == 6 && last != frame());
  last = frame();
  sequence({K::Back, K::Back});
  assert(last == frame());
  sequence({K::Right, K::Up, K::Up});
  assert(session.inLibrary());
  testHighlights(5);
  press(K::Back);
  auto mainMenu = frame("menu");
  sequence({K::Right, K::Open});
  assert(session.homes.inTools());
  frame("menu-relay");
  sequence({K::Back, K::Left});
  assert(!session.homes.inTools() && frame() == mainMenu);
  sequence({K::Right, K::Right, K::Open});
  auto& picker = phoneUI.wifi;
  assert(picker.view == WifiPanel::Scanning);
  frame("wifi-scan");
  WifiProfiles profiles;
  assert(profiles.put({"Garden studio", "fixture-L1"}) && profiles.put({"Apartment", "fixture-F4"}));
  picker.sync(profiles);
  WifiSurvey survey;
  survey.add(profiles, "Apartment", -60, 6, WifiSurvey::Personal);
  survey.add(profiles, "Garden studio", -72, 11, WifiSurvey::Personal);
  survey.add(profiles, "Mobile hotspot", -68, 11, WifiSurvey::Personal);
  survey.add(profiles, "Station guest", -43, 1, WifiSurvey::Open);
  picker.scanned(survey, true);
  frame("wifi-nearby");
  press(K::Down);
  frame("wifi-saved-list");
  press(K::Open);
  frame("wifi-detail");
  sequence({K::Left, K::Open});
  assert(picker.view == WifiPanel::Forget && !picker.removing);
  frame("wifi-forget");
  sequence({K::Back, K::Back, K::Up, K::Right, K::Right, K::Open, K::Open});
  assert(picker.view == WifiPanel::Phone && phoneUI.action == SyncPanel::Action::Pair);
  phoneUI.action = SyncPanel::Action::None;
  phoneUI.pairing = true;
  phoneUI.phase = SyncPanel::Phase::Waiting;
  frame("wifi-phone");
  phoneUI.phase = SyncPanel::Phase::Ready;
  frame("wifi-phone-ready");
  press(K::Back);
  assert(phoneUI.action == SyncPanel::Action::Stop);
  phoneUI.action = SyncPanel::Action::None;
  phoneUI.pairing = false;
  phoneUI.phase = SyncPanel::Phase::Waiting;
  picker.view = WifiPanel::Detail;
  frame("wifi-new");
  sequence({K::Right, K::Open});
  assert(picker.view == WifiPanel::Typing);
  for (int i = 0; i < 16; ++i) press(K::Open);
  frame("wifi-keys");
  sequence({K::Up, K::Up, K::Open});
  frame("wifi-caps");
  sequence({K::Down});
  frame("wifi-numbers");
  sequence({K::Left, K::Open});
  assert(picker.view == WifiPanel::Joining && !strcmp(picker.input.password, "aaaaaaaa"));
  picker.finish("Joined and saved as first choice. Folio will reconnect for sync.");
  assert(!*picker.input.password);
  frame("wifi-joined");
  sequence({K::Open, K::Right, K::Open});
  assert(picker.view == WifiPanel::Result && !picker.known());
  sequence({K::Back, K::Back});
  assert(!picker.showing() && !phoneUI.visible);
  picker = WifiPanel{};
  sequence({K::Left, K::Left, K::Left, K::Open});
  assert(phoneUI.updates && phoneUI.plan.mode() == 'W');
  frame("on-wake");
  sequence({K::Left, K::Open});
  assert(phoneUI.action == SyncPanel::Action::SetOff);
  phoneUI.action = SyncPanel::Action::None;
  phoneUI.plan.automatic = 0;
  frame("updates-off");
  sequence({K::Right, K::Open});
  assert(phoneUI.action == SyncPanel::Action::SetWake);
  phoneUI.plan.automatic = 1;
  sequence({K::Right, K::Open});
  assert(phoneUI.action == SyncPanel::Action::Pocket);
  phoneUI.action = SyncPanel::Action::None;
  assert(phoneUI.plan.start(1798536600, 80, true));
  strcpy(phoneUI.last, "29 Dec  09:31");
  strcpy(phoneUI.expiry, "13:30");
  strcpy(phoneUI.nextCheck, "10:00");
  phoneUI.message = "Pocket is on. Leave phone sync on.";
  frame("pocket");
  phoneUI.plan.end();
  sequence({K::Back, K::Right});
  assert(!session.canReceive());
  press(K::Open);
  auto& panel = session.daily.sync;
  assert(panel.visible && panel.action == SyncPanel::Action::Pair);
  panel.action = SyncPanel::Action::None;
  panel.pairing = true;
  frame("sync-phone");
  const auto previousPhase = panel.phase;
  panel.phase = SyncPanel::Phase::Ready;
  panel.notice = PhoneNotice::receipt('A', true);
  frame("modern-installed");
  panel.notice = PhoneNotice::receipt('N', true);
  frame("modern-agent-saved");
  panel.notice = PhoneNotice::receipt('R', true);
  frame("modern-shared");
  panel.notice = {};
  panel.phase = previousPhase;
  press(K::Back);
  assert(panel.action == SyncPanel::Action::Stop);
  panel.action = SyncPanel::Action::None;
  panel.pairing = false;
  panel.remembered = panel.nearby = true;
  panel.row = 4;
  panel.message = "Select Connect phone for manual sync.";
  const auto paired = frame("remembered");
  panel.linked = true;
  assert(paired != frame("paired-wifi"));
  panel.linked = false;
  panel.key(K::Open);
  assert(panel.updates && panel.fromSync);
  panel.key(K::Back);
  assert(panel.visible && !panel.updates);
  panel.row = 4;
  panel.action = SyncPanel::Action::None;
  panel.key(K::Left);
  panel.key(K::Open);
  assert(panel.row == 3 && panel.confirm && panel.action == SyncPanel::Action::None);
  frame("forget-phones");
  panel.key(K::Back);
  assert(!panel.confirm && panel.action == SyncPanel::Action::None);
  panel.key(K::Open);
  panel.key(K::Open);
  assert(!panel.confirm && panel.action == SyncPanel::Action::ForgetPhones);
  panel.action = SyncPanel::Action::None;
  panel.remembered = panel.nearby = false;
  panel.row = 0;
  auto shared = PhoneNotice::receipt('R', true);
  assert(!strcmp(shared.forReader(false).title, "Saved to Inbox"));
  assert(!strcmp(shared.forReader(true).title, "Saved to Read"));
  assert(strstr(PhoneNotice::receipt('A', true).forReader(true).detail, "Apps or Games"));

  std::string text =
      "The tide carries the sound of the city out beyond the harbour. Under the bridge, a strip of silver "
      "opens between the stone steps and the water. On the far bank a man in a yellow coat is leaning over "
      "a bicycle. He lifts one hand as we pass. We haven’t seen each other since the long evenings of June, "
      "when the river was low enough to walk across in boots. He knows what we’ve come to see. "
      "At the landing we turn the boat over. Two field mice run out from the shelter of the bow. In the "
      "mud beneath the stern a perfect impression of a feather has survived the night. We stand and look "
      "until the river reaches us. ";
  text +=
      "Below the gate the water runs in two directions at once. Each tide writes a new line on the wall. "
      "At the far end of the jetty we wait for the pilot, who arrives with a bag of apples and a folded "
      "sheet of blue paper in his coat pocket. He kneels beside the gunwale and traces the course of a "
      "channel with a weathered thumb. Out here, he says, the river can change its mind in an hour. "
      "He has come down from the head of the estuary to show us the island his father remembered. "
      "A few miles offshore, between a sandbank and the deep water, an orchard once stood. This morning "
      "will be our only chance all winter to see the last of it. The forecast gives us twenty minutes. "
      "I take the bow seat, holding my bag of dry clothes between my knees, and we push away from the wall. "
      "Soon the harbour is a few squares of light behind us. The pilot watches the water. He calls for "
      "six strokes, then two, then asks us to lift our oars. A branch is moving just under the surface. "
      "For a long time we see only our own boat reflected in the swell. Then a dark knot rises out of the "
      "silver, and a line of wet black stumps appears beside it, each one the same distance from the next. "
      "There are fourteen of them. The pilot takes an apple from his bag and cuts it into three. It came "
      "from a tree in his garden, he tells us, grown from a cutting brought ashore on the day the last "
      "family left the island. We eat in silence, each of us saving the seeds.";
  auto clip = [](int at, const std::string& title, const std::string& body) {
    return receive('R', R"({"format":"folio.clip/1","title":")" + title + R"(","at":)" + std::to_string(at) +
                            "," + body + "}");
  };
  assert(clip(1, "Where the tide turns", "\"text\":\"" + text + "\"") == "shared");
  assert(clip(2, "At the water’s edge", "\"pixels\":\"" + std::string(28800, 'A') + "\"") == "shared");
  sequence({K::Back, K::Back});
  frame("read");
  session.daily.sync.relayCard = session.daily.sync.relayReady = session.daily.sync.relayOwnWifi = true;
  session.daily.sync.relayArticle = session.daily.sync.relayBook = true;
  frame("read-delivered");
  session.daily.sync.relayCard = session.daily.sync.relayReady = session.daily.sync.relayOwnWifi = false;
  session.daily.sync.relayArticle = session.daily.sync.relayBook = false;
  assert(session.home.inbox.size(false) == 1 && session.home.inbox.size(true) == 1);
  testHighlights(6);
  press(K::Open);
  assert(lib.current() && lib.current()->position() == pos);
  sequence({K::Back, K::Right, K::Open});
  assert(session.home.inbox.reading());
  frame("story");
  press(K::Down);
  assert(session.home.inbox.position() == 1);
  auto second = frame();
  press(K::Back);
  assert(session.canReceive() && session.focus() == 0);
  frame("read-article");
  press(K::Open);
  assert(frame() == second);
  press(K::Down);
  session.prepareSleep();
  Session reboot;
  reboot.library.add("/Low-Water.epub");
  boot(reboot);
  reboot.key(K::Open);
  assert(reboot.home.inbox.reading() && reboot.home.inbox.position() == 2);
  sequence({K::Back, K::Left, K::Left, K::Open});
  frame("photos");
  press(K::Open);
  assert(session.home.inbox.reading());
  sequence({K::Back, K::Back, K::Left, K::Left, K::Left, K::Open});
  frame("articles");
  press(K::Open);
  assert(session.home.inbox.position() == 2);
  frame("article-from-list");
  sequence({K::Back, K::Back, K::Right, K::Open});
  assert(lib.current() && lib.current()->position() == pos);
  press(K::Back);
  assert(!session.home.inbox.article(true));

  sequence({K::Back, K::Right, K::Right, K::Right, K::Open});
  assert(session.daily.shelfView());
  frame("apps");
  press(K::Up);
  press(K::Back);
  assert(session.daily.pins.list.count == 1);
  frame("menu-pinned");
  sequence({K::Back, K::Back, K::Left, K::Open});
  assert(session.daily.shelfView() && session.daily.shelfView()->inApp());
  sequence({K::Back, K::Back, K::Back, K::Right, K::Right, K::Right, K::Right, K::Open});
  frame("games-list");
  sequence({K::Open, K::Back, K::Right, K::Open});
  assert(session.daily.inGame());
  sequence({K::Back, K::Back, K::Right, K::Open});
  frame("customise");
  sequence({K::Open, K::Right, K::Open});
  frame("customise-games");
  assert(!lib.listView());
  sequence({K::Right, K::Open});
  assert(lib.listView());
  frame("customise-books-list");
  Session personalised;
  boot(personalised);
  assert(personalised.library.listView());
  press(K::Open);
  assert(!lib.listView());
  assert(personalised.showingToday() && personalised.daily.pins.list.count == 1);
  sequence({K::Back, K::Right, K::Open});
  frame("settings");
  press(K::Left);
  assert(session.daily.display.visible);
  press(K::Back);
  press(K::Right);
  auto& developer = session.daily.developer;
  assert(developer.active() && !developer.log.enabled() && session.daily.timedGame() == -1);
  frame("developer");
  withoutCard([&] { press(K::Open); });
  assert(!developer.log.enabled());
  frame("developer-failed");
  press(K::Open);
  assert(developer.log.enabled());
  developer.log.afterFrame(0, 0, K::Left, 100, 15, 12, 240, false, 0);
  frame("developer-on");
  session.prepareSleep();
  GameLog reopened;
  reopened.begin();
  assert(reopened.enabled() && reopened.count() == 1 && reopened.get(0)->panel == 240);
  press(K::Right);
  frame("developer-clear");
  press(K::Back);
  assert(developer.active() && developer.log.count() == 1);
  withoutCard([&] { sequence({K::Right, K::Open}); });
  assert(developer.log.enabled() && developer.log.count() == 1);
  sequence({K::Right, K::Open});
  assert(!developer.log.enabled() && !developer.log.count());
  press(K::Back);
  assert(!developer.active());
  press(K::Up);
  assert(session.daily.software.active());
  frame("software-update");
  press(K::Open);
#if FOLIO_AB_LAB
  using View = core::SoftwareUpdate::View;
  auto& software = session.daily.software;
  assert(software.view == View::Checking);
  frame("update-check");
  strcpy(software.release.version, "1.6.1");
  software.release.bytes = 3183248;
  software.finish(ota::Result::Available);
  assert(software.view == View::Offer);
  frame("update-offer");
  press(K::Open);
  assert(software.view == View::Confirm && !software.work());
  frame("update-review");
  press(K::Back);
  assert(!software.active() && !software.work());
  press(K::Up);
  press(K::Open);
  software.finish(ota::Result::Available);
  sequence({K::Open,K::Open});
  assert(software.view == View::Downloading);
  frame("update-download");
  software.finish(ota::Result::Power);
  frame("update-power");
  software.finish(ota::Result::Invalid);
  frame("update-rejected");
#else
  assert(session.daily.software.view == core::SoftwareUpdate::View::Ready);
#endif
  press(K::Back);
  assert(!session.daily.software.active() && !session.daily.atHome());
  sequence({K::Back, K::Back, K::Up});
  // Hiding Games leaves the Apps tab, and the games stay in Menu.
  assert(session.canReceive() && !session.inLibrary());
  frame("apps-three-tabs");
  press(K::Down);
  assert(session.inLibrary());
  sequence({K::Back, K::Right, K::Right, K::Right, K::Right, K::Right, K::Open, K::Right, K::Open, K::Back, K::Back, K::Up});
  frame("games");
  testHighlights(PocketGames::count);
  press(K::Open);
  assert(session.daily.inGame());
  sequence({K::Back, K::Back, K::Right, K::Right, K::Right, K::Right, K::Right, K::Open, K::Left, K::Open});
  assert(session.homes.classic() && session.daily.pins.list.count == 1);
  Session classic;
  boot(classic);
  assert(classic.homes.classic() && !classic.library.listView());
  sequence({K::Left, K::Open});
  assert(session.daily.canRestore());
  press(K::Up);
  assert(session.inLibrary() && !session.homes.classic() && session.daily.pins.list.count == 1);
  press(K::Open);
  assert(lib.current() && lib.current()->position() == pos);
  // The next article to rotate into slot 0 must start at its own page 1.
  sequence({K::Back, K::Right, K::Open, K::Back});
  for (int i = 3; i <= 9; ++i)
    assert(clip(i, "New article " + std::to_string(i), "\"text\":\"" + text + "\"") == "shared");
  frame();
  assert(!session.home.inbox.article(true));
  sequence({K::Right, K::Open});
  assert(session.home.inbox.reading() && session.home.inbox.position() == 0);
  std::cout << "PASS · Read, Today, Apps, direct launch, paging, offline article resume, Games, Menu, sync, "
               "pins, Classic "
               "and partial redraws\n";
}

// Frame comparisons retain a full 48K bitmap each. Keep this stack frame separate.
static int testGroupedDay(char** argv) {
  Storage.mount = argv[1];
  std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
  std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
      serif(std::istreambuf_iterator<char>{body}, {});
  std::string json(std::istreambuf_iterator<char>{std::cin}, {});
  DayTransfer day;
  auto save = [&](const std::string& v) {
    return day.save(reinterpret_cast<const uint8_t*>(v.data()), v.size());
  };
  assert(save(json));
  auto broken = json;
  broken.insert(broken.find("{", broken.find("\"rows\"")) + 1, "\"secret\":42,");
  assert(!save(broken));
  assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
  press(K::Down);
  press(K::Open);
  auto* book = session.daily.daybook();
  assert(book && book->pages() > 6);
  auto first = frame();
  press(K::Open);
  assert(book->choosing());
  press(K::Right);
  press(K::Right);
  frame("brief-groups");
  press(K::Open);
  const auto start = book->pageNumber();
  auto review = frame("brief-review");
  press(K::Right);
  assert(book->pageNumber() == start + 1 && frame() != review);
  press(K::Down);
  assert(book->pageNumber() > start + 1);
  press(K::Up);
  assert(frame() == review);
  press(K::Open);
  press(K::Back);
  assert(frame() == review);
  press(K::Up);
  press(K::Up);
  assert(frame() == first);
  for (int i = 2; i <= book->pages(); i++) {
    press(K::Right);
    assert(book->pageNumber() == i);
  }
  press(K::Down);
  assert(frame() == first);
  press(K::Back);
  assert(session.showingToday());
  auto send = [&](const std::string& v) {
    return std::string(PhoneInstall::save('A', reinterpret_cast<const uint8_t*>(v.data()), v.size()));
  };
  std::string live =
      R"({"format":"folio.live/1","name":"Weekend field notes","source":"Harbour journal","at":"Sat 09:40","rows":[
        {"time":"09:50","name":"Through the old locks","detail":"Look for a heron on the steps. Take the towpath from the landing."},
        {"time":"10:30","name":"The long way back","detail":"Follow the water towards the little stone bridge."},
        {"time":"11:00","name":"From the footbridge","detail":"Head east across the common."},
        {"time":"11:45","name":"At the oak","detail":"Turn left and stop for a picnic."},
        {"time":"13:00","name":"Take the ferry","detail":"Look out for the old lighthouse."}
      ]})";
  assert(send(live) == "installed");
  assert(session.homes.appInstalled() && session.showingToday());
  frame("live-today");
  press(K::Down);
  frame("live-arrival");
  press(K::Open);
  assert(!session.homes.home());
  auto original = frame("live-page");
  press(K::Right);
  assert(frame() != original);
  press(K::Left);
  assert(frame() == original);
  auto bad = live;
  bad.insert(bad.find("\"time\""), "\"command\":true,");
  assert(send(bad) == "invalid");
  press(K::Back);
  press(K::Open);
  assert(frame() == original);
  live.replace(live.find("Weekend"), 7, "Tuesday");
  assert(send(live) == "installed" && !session.homes.appInstalled());
  assert(frame() == original);
  press(K::Back);
  press(K::Open);
  assert(frame() != original);
  std::cout << "PASS · offline editions, arrival, paging, failed transfer and refresh without interruption\n";
  std::cout
      << "PASS · brief groups, task paging, jumps, malformed data, full traversal and return to Today\n";
  return 0;
}
#endif
int main(int argc, char** argv) {
#if FOLIO_DAILY
  testTlsMemory();
  if (argc == 5) {
    if (!strcmp(argv[4], "--grouped-day")) return testGroupedDay(argv);
    if (!strcmp(argv[4], "--grid-game")) {
      Storage.mount = argv[1];
      std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
      std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
          serif(std::istreambuf_iterator<char>{body}, {});
      assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
      std::string app(std::istreambuf_iterator<char>{std::cin}, {});
      auto broken = app;
      broken[broken.find('@')] = '.';
      assert(receive('A', broken) == "invalid");
      press(K::Up);
      auto before = frame();
      assert(receive('A', app) == "installed" && session.homes.appInstalled());
      assert(before != frame("games-custom"));
      press(K::Left);
      assert(session.focus() == PocketGames::count);
      press(K::Open);
      auto first = frame("ice-start");
      assert(session.daily.shelfView() && session.daily.shelfView()->inApp());
      press(K::Right);  // rock
      assert(first == frame());
      press(K::Left);
      auto moved = frame("ice-slide");
      assert(first != moved);
      press(K::Back);
      assert(session.focus() == PocketGames::count);
      press(K::Open);
      assert(frame() == moved);
      press(K::Open);
      assert(frame() == first);
      for (K key : {K::Left, K::Down, K::Right, K::Up, K::Right, K::Down, K::Left}) press(key);
      auto won = frame("ice-win");
      assert(first != won);
      press(K::Open);
      assert(frame() == first);
      press(K::Back);
      press(K::Up);
      press(K::Left);
      assert(session.focus() == 3);  // no duplicate game under Apps
      std::cout << "PASS · game install, collision, save, resume, reset, seven slides and replay\n";
      return 0;
    }
    if (!strcmp(argv[4], "--homes")) {
      Storage.mount = argv[1];
      std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
      std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
          serif(std::istreambuf_iterator<char>{body}, {});
      homesTest(font, serif);
      return 0;
    }
    if (!strcmp(argv[4], "--library07")) {
      Storage.mount = argv[1];
      assert(Storage.ensureDirectoryExists("/Folio"));
      std::vector<uint8_t> data(std::istreambuf_iterator<char>{std::cin}, {});
      NetworkKey oldKey{};
      assert(!oldKey.valid());
      PhonePacket incoming;
      const uint8_t header[] = {'K', uint8_t(data.size() >> 8), uint8_t(data.size())};
      assert(Delivery::permits(true, true, Delivery::option('d'), 0, 'K'));
      assert(!Delivery::permits(true, true, Delivery::option('a'), 0, 'K'));
      assert(incoming.accept(header, 3));
      for (size_t offset = 0; offset < data.size(); offset += 19) {
        uint8_t chunk[20] = {'+'};
        size_t n = std::min<size_t>(19, data.size() - offset);
        memcpy(chunk + 1, data.data() + offset, n);
        assert(incoming.accept(chunk, n + 1));
      }
      assert(incoming.received == data.size());
      BookJobs first;
      first.begin();
      assert(!strcmp(first.accept(incoming.bytes.get(), incoming.received), "queued"));
      assert(!strcmp(first.accept(data.data(), data.size()), "queued") && first.count() == 1);
      BookJobs downloads;
      downloads.begin();
      assert(downloads.count() == 1 && downloads.take());
      assert(!downloads.clear(0));
      BookJob job = downloads.active;
      assert(job.valid());
      assert(!BookJob::address("http://example.org/file.epub", false));
      assert(!BookJob::address("https://192.168.0.1/file.epub", false));
      assert(!BookJob::address("https://example.org@private/file.epub", false));
      assert(!BookJob::address("http://10.2.3.4:2048/path", true));
      assert(!BookJob::address("http://10.2.3.4:2048/path", false));
      downloads.finish(false, "retry");
      assert(downloads.take() && downloads.active.attempts == 1);
      {
        std::ifstream fixture(Storage.mount + "/Low-Water.epub", std::ios::binary);
        std::vector<uint8_t> book(std::istreambuf_iterator<char>{fixture}, {});
        assert(book.size() == job.bytes && book.size() > 256);
        auto frame = [&](unsigned offset, unsigned count) {
          std::vector<uint8_t> command(85 + count);
          memcpy(command.data(), "!B1", 3);
          memcpy(command.data() + 3, job.digest, 64);
          for (int i = 0; i < 4; ++i) {
            command[67 + i] = job.bytes >> (24 - i * 8);
            command[71 + i] = offset >> (24 - i * 8);
          }
          command[75] = 9;
          memcpy(command.data() + 76, "Night Sky", 9);
          if (count) memcpy(command.data() + 85, book.data() + offset, count);
          return command;
        };
        Library card;
        auto send = [&](std::vector<uint8_t> f) {
          NearbyBook fresh;
          return std::string(fresh.receive(f.data(), f.size(), card));
        };
        assert(send(frame(0, 0)) == "b1:0");
        auto bad = frame(0, 0);
        bad[76] = '/';
        assert(send(bad) == "invalid");
        assert(send(frame(0, 247)) == "b1:247");
        assert(send(frame(0, 247)) == "retry");
        assert(send(frame(0, 0)) == "b1:247");
        for (unsigned pos = 247; pos < job.bytes;) {
          auto n = std::min<unsigned>(16384, job.bytes - pos);
          auto result = send(frame(pos, n));
          pos += n;
          assert(result == (pos == job.bytes ? "book" : "b1:" + std::to_string(pos)));
        }
        assert(send(frame(0, 0)) == "book");
        BookJob direct = job;
        strcpy(direct.title, "Night Sky");
        char file[144];
        direct.destination(file);
        assert(BookJob::verified(file, job.digest, job.bytes));
        assert(std::filesystem::remove(Storage.mount + file));
        assert(send(frame(0, 0)) == "b1:0");
        for (unsigned pos = 0; pos < job.bytes;) {
          auto n = std::min<unsigned>(16384, job.bytes - pos);
          auto invalid = frame(pos, n);
          invalid.back() ^= 1;
          auto result = send(invalid);
          pos += n;
          if (pos == job.bytes) assert(result == "card");
        }
        assert(!Storage.exists(file) && send(frame(0, 0)) == "b1:0");
      }
      auto fake = job;
      fake.digest[0] = fake.digest[0] == '1' ? '0' : '1';
      assert(!fake.commit("/Low-Water.epub"));
      assert(job.commit("/Low-Water.epub"));
      downloads.finish(true, "saved");
      assert(downloads.scan && !downloads.count());
      char path[144];
      job.destination(path);
      assert(Storage.exists(path));
      auto& library = session.library;
      library.add(path);
      BookReturn receipt;
      assert(!strcmp(receipt.begin(7, 0x12ff, 0), "fetch:000012ff"));
      assert(!receipt.canSwitch(300, false, 250));
      assert(receipt.canSwitch(370, false, 250));
      assert(receipt.canSwitch(2, true, 0));
      assert(!receipt.canSwitch(4499, false, 0));
      assert(receipt.canSwitch(4500, false, 0));
      assert(!receipt.canSwitch(4500, false, 4499));
      assert(receipt.canSwitch(4619, false, 4499));
      receipt.begin(7, 0x12ff, 0xffffffb0u);
      assert(!receipt.canSwitch(0x20, false, 0xffffffc0u));
      assert(receipt.canSwitch(0x40, false, 0xffffffc0u));
      receipt.finish('s', 45);
      assert(!receipt.canSwitch(5000, true, 1));
      assert(receipt.returning && !strcmp(receipt.reply, "timed:000012ff:s"));
      BookShelf shared;
      auto request = [&](std::string q, bool editable = true) {
        return shared.request(library, downloads, (const uint8_t*)q.data(), q.size(), editable);
      };
      auto sha = std::string(job.digest);
      assert(!strcmp(request("?" + sha + std::string(fake.digest)), "s:bp"));
      assert(!strcmp(request("-../../book"), "invalid"));
      assert(!strcmp(request("-" + sha, false), "busy"));
      auto wrong = sha;
      wrong[61] = wrong[61] == '0' ? '1' : '0';
      assert(!strcmp(request("-" + wrong), "changed") && Storage.exists(path));
      std::string json(data.begin(), data.end());
      json.insert(json.find('{') + 1, "\"handoff\":true,");
      auto other = json;
      other.replace(other.find(sha), sha.size(), fake.digest);
      assert(!strcmp(downloads.accept((const uint8_t*)other.data(), other.size()), "queued"));
      unsigned ticket = 0;
      assert(!strcmp(downloads.accept((const uint8_t*)json.data(), json.size(), &ticket), "queued"));
      assert(ticket && downloads.take(ticket) && sha == downloads.active.digest);
      downloads.finish(true, "saved");
      assert(!downloads.take(ticket));
      assert(!strcmp(request("?" + sha + std::string(fake.digest)), "s:bq"));
      assert(!strcmp(request("-" + std::string(fake.digest)), "removed") && !downloads.count());
      fs::copy_file(Storage.mount + path, Storage.mount + "/restore.epub");
      assert(!strcmp(request("-" + sha), "removed") && !Storage.exists(path));
      assert(!strcmp(request("?" + sha), "s:p"));
      assert(job.commit("/restore.epub"));
      library.add(path);
      for (int i = 0; i < 101; i++) {
        const char* samples[] = {"A Room with a View", "Dubliners", "Frankenstein", "Persuasion",
                                 "The Time Machine"};
        std::string entry =
            "/Shelf/" + (i < 5 ? std::string(samples[i]) : "Volume " + std::to_string(i)) + ".epub";
        library.add(entry.c_str());
      }
      assert(library.count() == 102);
      const bool syntheticCover = sha.size() == 64 && !strcmp(job.title, "Low Water");
      if (syntheticCover) {
        fs::create_directories(Storage.mount + "/Shelf");
        fs::copy_file(Storage.mount + path, Storage.mount + "/Shelf/Dubliners.epub");
      }
      // A projection may change order without changing the slots used by
      // the reader, recent-book card and deletion prompts.
      struct Probe {
        const char* path;
        uint32_t opened = 0;
      };
      Probe files[] = {{"/A.epub"}, {"/B.txt"}, {"/C.epub"}};
      BookOrder order;
      int at = 0;
      order.begin(files, 3, -1);
      order.rebuild(files, 3, at, true);
      assert(order.count == 3 && at == 0 && !strcmp(order.label(), "Recently opened"));
      assert(order.opened(files, 3, 2) && order.opened(files, 3, 0));
      Probe after[] = {{"/A.epub"}, {"/B.txt"}, {"/C.epub"}};
      BookOrder loaded;
      loaded.begin(after, 3, -1);
      loaded.rebuild(after, 3, at, true);
      assert(loaded.count == 3 && at == 0 && loaded.index(2) == 1);
      loaded.navigate(after, 3, at, K::Right);
      assert(at == 2);
      assert(loaded.opened(after, 3, at));
      loaded.rebuild(after, 3, at);
      assert(loaded.cursor() == 0 && loaded.index(0) == 2);
      loaded.navigate(after, 3, at, K::Down);
      assert(loaded.count == 2 && at == 0);
      loaded.navigate(after, 3, at, K::Down);
      assert(loaded.count == 1 && at == 1);
      loaded.forget(after, 3, 0);
      loaded.navigate(after, 3, at, K::Up);
      loaded.navigate(after, 3, at, K::Up);
      assert(loaded.count == 3 && at == 2);
      loaded.navigate(after, 3, at, K::Up);
      assert(loaded.count == 3 && at == 0);
      loaded.resetView();
      loaded.rebuild(after, 3, at, true);
      assert(at == 2);
      Probe oldShelf[] = {{"/Old.epub"}, {"/New.epub"}};
      BookOrder fromOld;
      fromOld.begin(oldShelf, 2, 1);
      fromOld.rebuild(oldShelf, 2, at, true);
      assert(fromOld.count == 2 && at == 1);
      assert(fromOld.opened(oldShelf, 2, 0));
      fromOld.rebuild(oldShelf, 2, at, true);
      assert(fromOld.count == 2 && at == 0 && fromOld.index(1) == 1);
      BookCover cover;
      BookFile src;
      assert(src.open(path));
      const bool declared = cover.load(path, &src);
      if (sha.size() == 64 && !strcmp(job.title, "Low Water")) {
        assert(declared);
        BookCover cached;
        assert(cached.load(path, nullptr, nullptr, nullptr, true, true));
        assert(!strcmp(cached.title(), "Low Water") && !strcmp(cached.author(), "Folio"));
        // A stale/missing thumbnail can be restored directly from the book.
        BookCover::forget(path);
        cached.reset();
        assert(!cached.load(path, nullptr, nullptr, nullptr, true, true));
        assert(!cached.hasDetails());
        assert(cached.load(path));
      }
      std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
      std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
          serif(std::istreambuf_iterator<char>{body}, {});
      assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
      frame();
      int actual = 0;
      while (actual < library.count() && strcmp(library.path(actual), path)) ++actual;
      assert(actual < library.count() && !strcmp(library.name(actual), job.title));
      library.select(actual);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      library.select(actual);
      session.key(K::Open);
      assert(library.current());
      const auto start = library.current()->position();
      auto contents = [&]() {
        session.key(K::Open);
        session.key(K::Left);
        frame("book-menu");
        session.key(K::Open);
      };
      contents();
      frame("chapters");
      session.key(K::Right);
      session.key(K::Back);
      assert(library.current()->position() == start);
      if (!strcmp(job.title, "Low Water")) {
        auto* current = library.current();
        assert(current->sections() == 4 && current->heading(0).entry &&
               !strcmp(current->heading(0).entry->title, "The last boat"));
        contents();
        session.key(K::Right);
        session.key(K::Open);
        assert(current->position().spine == 0 && current->position().page > 0);
        contents();
        session.key(K::Right);
        session.key(K::Open);
        assert(current->position().spine == 1 && current->position().page == 0);
        assert(!library.jump(9999) && current->position().spine == 1);
        assert(library.jump(0) && current->position() == start);
      }
      // A stray Select cannot remove the current book. Confirming once
      // explicitly removes only this card file and returns to Books.
      auto removeMenu = [&]() {
        session.key(K::Open);
        session.key(K::Left);
        session.key(K::Left);
        session.key(K::Open);
      };
      removeMenu();
      frame("book-remove");
      session.key(K::Open);
      session.key(K::Back);
      assert(library.current() && Storage.exists(path));
      auto size = library.current()->position().size;
      session.key(K::Open);
      session.key(K::Open);
      session.key(K::Back);
      assert(library.current() && library.current()->position().size != size);
      if (Storage.exists(BookJob::faceFile(1))) {
        for (int i = 0; i < 3; i++) {
          session.key(K::Open);
          session.key(K::Right);
          session.key(K::Right);
          session.key(K::Open);
          session.key(K::Back);
          assert(library.current());
          frame();
        }
      }
      frame();
      session.key(K::Back);
      assert(session.shelfVisible() && library.selection() == actual);
      assert(!strcmp(request("?r" + sha + std::string(fake.digest)), "r:b00000001p00000000"));
      assert(!strcmp(request("?r" + sha + "!"), "invalid"));
      std::string maxRanked = "?r", expectedRanks = "r:";
      for (int i = 0; i < 16; i++) {
        maxRanked += sha;
        expectedRanks += "b00000001";
      }
      assert(request(maxRanked) == expectedRanks);
      assert(!strcmp(request(maxRanked + sha), "invalid"));
      assert(!strcmp(request("?" + sha), "s:b"));
      frame("books-recent");
      int repaints = 0;
      for (int i = 0; i < 8; ++i) repaints += library.loadNextCover();
      if (syntheticCover) {
        assert(repaints == 1);
        BookCover tile;
        assert(tile.load("/Shelf/Dubliners.epub", nullptr, nullptr, nullptr, true, true));
        assert(!strcmp(tile.title(), "Low Water") && !strcmp(tile.author(), "Folio"));
      }
      frame("shelf");
      assert(!library.listView() && library.toggleView());
      frame();
      for (int i = 0; i < 7; i++) library.loadNextCover();
      frame("shelf-list");
      assert(library.selection() == actual);
      session.key(K::Left);
      assert(library.selection() != actual);
      frame("shelf-list-last");
      session.key(K::Right);
      assert(library.selection() == actual);
      assert(library.toggleView() && !library.listView());
      frame();
      session.key(K::Left);
      assert(library.selection() != actual);
      frame("shelf-last");
      session.key(K::Right);
      assert(library.selection() == actual);
      session.key(K::Down);
      session.key(K::Down);
      frame("shelf-empty");
      session.key(K::Open);
      assert(!library.current());
      session.key(K::Back);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      assert(session.shelfVisible() && library.selection() == actual);
      session.key(K::Back);
      frame("epub-cover");
      session.key(K::Left);
      session.key(K::Open);
      assert(session.homes.inTools());
      // Explicit manual collection can work without a phone or On wake.
      auto& panel = session.daily.sync;
      panel.relayReady = panel.relayCard = true;
      panel.relayOwnWifi = true;
      panel.plan.automatic = 0;
      session.key(K::Open);
      assert(panel.collect && !panel.pairing && !panel.linked);
      panel.collect = false;
      strcpy(panel.downloads.message, "Relay saved an article. Open Read > Articles.");
      frame("relay-tools");
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.collect && panel.downloadsVisible);
      frame("relay-downloads");
      session.key(K::Back);
      panel.collect = false;
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      assert(session.homes.inTools() && panel.downloadsVisible);
      panel.relayResult = panel.downloads.message;
      frame("relay-link");
      panel.deliveryOnly = true;
      session.key(K::Left);
      frame("relay-delivery-only");
      session.key(K::Right);
      panel.deliveryOnly = false;
      panel.relaySuspended = true;
      panel.relayResult = "Delivery suspended. Check your Relay plan in Folio.";
      assert(!strcmp(panel.relayState(), "Suspended") && panel.relayEnabled());
      frame("relay-suspended");
      panel.relaySuspended = panel.relayOwnWifi = false;
      panel.relayResult = nullptr;
      assert(!strcmp(panel.relayState(), "Needs Wi-Fi") && strstr(SyncPanel::WifiHelp, "phone or web"));
      frame("relay-wifi");
      panel.relayOwnWifi = true;
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayNow);
      panel.action = SyncPanel::Action::None;
      session.key(K::Left);
      session.key(K::Left);
      session.key(K::Open);
      assert(!panel.reading.consent && panel.downloadsVisible);
      frame("reading-sync");
      session.key(K::Open);
      frame("reading-allow-articles");
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::ToggleArticles);
      panel.reading.consent = ReadingState::Articles;
      panel.action = SyncPanel::Action::None;
      session.key(K::Right);
      session.key(K::Open);
      frame("reading-allow-places");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::TogglePlaces);
      panel.reading.consent |= ReadingState::Progress;
      panel.action = SyncPanel::Action::None;
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SyncReading);
      panel.action = SyncPanel::Action::None;
      auto& conflict = panel.reading.conflict;
      conflict.kind = 'A';
      strcpy(conflict.title, "Along the harbour");
      conflict.local = {1, 3, 2400};
      conflict.remote = {1, 0, 5012};
      conflict.extent = 8900;
      panel.reading.result = "Two places saved. Choose Review changes.";
      session.key(K::Right);
      frame("reading-changes");
      session.key(K::Open);
      frame("reading-review");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::None && conflict.decision == ReadingState::Undecided);
      session.key(K::Left);
      session.key(K::Open);
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SyncReading && conflict.decision == ReadingState::Classic);
      panel.action = SyncPanel::Action::None;
      panel.reading = {};
      session.key(K::Back);
      session.key(K::Left);
      session.key(K::Open);
      panel.bookSync.remote = {1, BookMode::All, BookMode::All};
      assert(panel.bookSync.needsReview());
      session.key(K::Back);
      panel.relayResult = "Review Book sync to allow this change.";
      frame("relay-review-needed");
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Right);
      session.key(K::Open);
      frame("relay-book-sync");
      session.key(K::Open);
      frame("relay-book-confirm");
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SetBookSync && panel.bookChoice == BookMode::All);
      panel.action = SyncPanel::Action::None;
      panel.bookSync.consent = BookMode::All;
      frame("relay-book-on");
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SetBookSync && panel.bookChoice == BookMode::Selected);
      panel.action = SyncPanel::Action::None;
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SetBookSync && panel.bookChoice == BookMode::Off);
      panel.action = SyncPanel::Action::None;
      panel.bookSync = {};
      session.key(K::Left);
      session.key(K::Open);
      frame("relay-share");
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.backupBytes == job.bytes && !strcmp(panel.backupPath, path));
      session.key(K::Right);
      frame("relay-backup-review");
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Open);
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::QueueBook);
      panel.action = SyncPanel::Action::None;
      panel.backups.checking = true;
      frame("relay-backup-check");
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::CancelCheck);
      panel.action = SyncPanel::Action::None;
      panel.backups.checking = false;
      panel.backups.count = 1;
      panel.backups.bytes = SyncPanel::BackupStatus::cost(job.bytes);
      strcpy(panel.backups.titles[0], job.title);
      session.key(K::Left);
      session.key(K::Open);
      session.key(K::Left);
      session.key(K::Open);
      frame("relay-backup-queue");
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::DropBackup);
      panel.action = SyncPanel::Action::None;
      panel.backups = {};
      session.key(K::Left);
      session.key(K::Open);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action==SyncPanel::Action::BrowseRelay);
      panel.action=SyncPanel::Action::None;
      panel.catalogue.data=HalMemory::allocatePsram(2*sizeof(RelayCatalogue::Row));
      panel.catalogue.count=2;
      for(int i=0;i<2;++i){
        auto& item=panel.catalogue.at(i);
        strcpy(item.title,i?"The last crossing":"Low Water");
        strcpy(item.author,i?"R. West":"Finch");
        strcpy(item.id,i?"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
      }
      panel.showCatalogue=true;
      frame("relay-browse");
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action==SyncPanel::Action::ChooseRelay && panel.chosenBook[0]=='b');
      panel.action=SyncPanel::Action::None;
      panel.catalogue.reset();
      session.key(K::Left);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::ShareTitles);
      panel.action = SyncPanel::Action::None;
      panel.relayCanSkip = true;
      panel.relayResult = "Check card space or file format. Retry sync.";
      session.key(K::Left);
      frame("relay-skip");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayNext);
      panel.action = SyncPanel::Action::None;
      panel.relayCanSkip = false;
      frame();
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayPause);
      panel.action = SyncPanel::Action::None;
      panel.relayPaused = true;
      panel.relayResult = "Relay paused. Local copies stay here.";
      frame("relay-paused");
      session.key(K::Right);
      session.key(K::Open);
      frame("relay-disconnect");
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::None);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayForget);
      panel.action = SyncPanel::Action::None;
      panel.relayResult = nullptr;
      panel.relayReady = panel.relayCard = panel.relayOwnWifi = panel.relayPaused = false;
      frame("relay-setup");
      // Guided Wi-Fi setup first, then a single-use hosted sign-in.
      session.key(K::Open);
      assert(panel.visible && panel.relayWifiSetup && panel.action == SyncPanel::Action::Pair);
      panel.action = SyncPanel::Action::None;
      panel.pairing = true;
      panel.phase = SyncPanel::Phase::Waiting;
      frame("activation-wifi");
      panel.linked = true;
      frame("activation-ready");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::Stop);
      panel.action = SyncPanel::Action::None;
      panel.pairing = false;
      assert(session.homes.finishRelaySetup() && !panel.relayWifiSetup);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SignIn && !panel.pairing);
      panel.action = SyncPanel::Action::None;
      auto& login = panel.activation;
      assert(login.phase == Activation::Joining);
      frame("activation-joining");
      login.show(Activation::Scan);
      strcpy(login.code.manual, "NENTQAXBNE");
      frame("activation-manual");
      std::ifstream fixture("activation.txt");
      auto& qr = login.code;
      assert(fixture >> qr.side && qr.side > 0 && qr.side <= ActivationCode::Max);
      for (int y = 0; y < qr.side; ++y)
        for (int x = 0; x < qr.side; ++x) {
          int black;
          assert(fixture >> black);
          if (black) qr.rows[y] |= uint64_t{1} << x;
        }
      frame("activation-scan");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::None);
      login.review("12FF20", UINT32_MAX - 80);
      frame("activation-confirm");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::None && !login.accepts(30));
      login.shown(42);
      assert(!login.accepts(41) && !login.accepts(42) && login.accepts(43) && !login.accepts(300000));
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SignInApprove);
      panel.action = SyncPanel::Action::None;
      panel.relayReady = panel.relayStored = true;
      login.show(Activation::Linked);
      frame("activation-linked");
      session.key(K::Open);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayNow);
      panel.action = SyncPanel::Action::None;
      for (int i = 0; i < 3; i++) session.key(K::Right);
      frame("activation-replace");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SignIn);
      panel.action = SyncPanel::Action::None;
      login.show(Activation::Error, "This code expired. Choose Retry to get a new one.");
      frame("activation-error");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::SignIn && panel.hasRelay());
      panel.action = SyncPanel::Action::None;
      login.review("ABCDEF", 50);
      login.shown(100);
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::SignInCancel && panel.hasRelay());
      panel.action = SyncPanel::Action::None;
      login.show(Activation::Off);
      frame();
      panel.linked = panel.relayReady = panel.relayStored = false;
      panel.relayResult = nullptr;
      session.key(K::Right);
      frame("activation-bluetooth");
      // Setup stays in context. Pairing and setting the clock never count as a link.
      session.key(K::Open);
      assert(panel.visible && panel.relaySetup && panel.action == SyncPanel::Action::Pair);
      assert(!session.homes.finishRelaySetup());
      panel.action = SyncPanel::Action::None;
      panel.pairAfterFetch = true;
      assert(!session.homes.finishRelaySetup());
      panel.pairAfterFetch = false;
      panel.pairing = true;
      panel.phase = SyncPanel::Phase::Waiting;
      frame("relay-connect");
      panel.phase = SyncPanel::Phase::Compare;
      strcpy(panel.match, "4321");
      frame("relay-compare");
      panel.phase = SyncPanel::Phase::Ready;
      panel.notice = {"Phone connected", "Clock set.", false, false, 'T'};
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::None && !panel.hasRelay());
      frame("relay-send");
      session.key(K::Back);
      assert(panel.action == SyncPanel::Action::Stop && !session.homes.finishRelaySetup());
      panel.action = SyncPanel::Action::None;
      panel.pairing = false;
      assert(session.homes.finishRelaySetup() && session.homes.inTools());
      assert(!panel.visible && !panel.hasRelay() && strstr(panel.relayResult, "No link"));
      // Reuse an already connected Classic. Approval requires a displayed server.
      panel.pairing = true;
      session.key(K::Right);
      session.key(K::Open);
      assert(panel.relaySetup && panel.action == SyncPanel::Action::None);
      panel.relayReview.pending = true;
      strcpy(panel.relayReview.host, "library.example.org");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::None);
      panel.relayReview.shown(12);
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayApprove && !panel.hasRelay());
      panel.action = SyncPanel::Action::None;
      panel.relayReview = {};
      panel.linked = panel.relayReady = panel.relayStored = true;
      panel.notice = {"Relay linked", "Approved", false, false, 'G'};
      assert(!session.homes.finishRelaySetup());
      panel.pairing = false;
      assert(session.homes.finishRelaySetup() && !session.homes.finishRelaySetup());
      assert(panel.downloadsVisible && !panel.visible && !panel.relaySetup);
      frame("relay-check");
      session.key(K::Open);
      assert(panel.action == SyncPanel::Action::RelayNow);
      panel.action = SyncPanel::Action::None;
      panel.linked = panel.relayReady = panel.relayStored = false;
      panel.phase = SyncPanel::Phase::Waiting;
      panel.notice = {};
      panel.relayResult = nullptr;
      session.key(K::Back);
      for (int i = 0; i < 3; i++) session.key(K::Right);
      session.key(K::Open);
      assert(!session.homes.inTools());
      frame("reader-style");
      {
        Session disposable;
        fs::copy_file(Storage.mount + path, Storage.mount + "/temporary.epub");
        disposable.library.add("/temporary.epub");
        assert(disposable.begin(font.data(), font.size(), true));
        disposable.key(K::Right);
        disposable.key(K::Right);
        disposable.key(K::Open);
        disposable.key(K::Open);
        assert(disposable.library.current());
        disposable.key(K::Open);
        disposable.key(K::Left);
        disposable.key(K::Left);
        disposable.key(K::Open);
        disposable.key(K::Right);
        disposable.key(K::Open);
        assert(!disposable.library.current() && !disposable.library.count() &&
               !Storage.exists("/temporary.epub") && Storage.exists(path));
      }

      session.key(K::Back);
      panel.plan.automatic = 1;
      session.key(K::Left);
      session.key(K::Left);
      session.key(K::Open);
      for (int i = 0; i < actual + 2; ++i) session.key(K::Right);
      session.key(K::Open);
      for (int i = 0; i < actual + 2; ++i) session.key(K::Left);
      session.key(K::Open);
      assert(Storage.exists(path));
      session.key(K::Back);
      assert(Storage.exists(path));
      session.key(K::Open);
      session.key(K::Open);
      assert(!Storage.exists(path) && library.count() == 101);
      NetworkKey network{};
      const std::string config = R"({"ssid":"test","password":"12345678","token":"books"})";
      assert(network.parse((const uint8_t*)config.data(), config.size()) && network.booksOnly());
      DeviceInfo when{2026, 12, 29, 9, 41, 82};
      ReadingYear log;
      log.record(when, true, 1, 0, 0, 600, false);
      log.record(when, true, 1, 0, 0, 600, false);
      log.record(when, true, 1, 0, 300, 900, true);
      log.record(when, false, 1, 0, 0, 600, false);
      log.record(when, false, 1, 1, 0, 300, true);
      log.record(when, false, 1, 0, 0, 600, false);
      assert(log.words() == 300 && log.flush());
      ReadingYear restart;
      assert(restart.load(2026) && restart.words() == 300);
      when.year = 2027;
      for (int i = 0; i < 70; ++i) restart.record(when, true, i, 0, 0, 60, true);
      assert(restart.words() == 700 && restart.flush());
      assert(restart.clear(2026) && !restart.words());
      assert(restart.load(2027) && restart.words() == 700);

      // Calendar boundaries, dates with a reread, and a title that finishes
      // in a different month from its start.
      using P = ReadingPeriod;
      ReadingYear::Summary totals;
      assert(!P::valid({2023, 2, 29}) && P::valid({2024, 2, 29}) && !P::valid({2100, 2, 29}));
      P period{P::Month, {2024, 3, 31}};
      const DeviceInfo today = period.focus;
      period.navigate(K::Up, today);
      assert(period.focus.day == 29 && period.focus.month == 2);
      restart.record({2024, 2, 28}, false, 1, 0, 0, 120, false);
      restart.record({2024, 2, 29}, false, 1, 0, 60, 180, false);
      restart.record({2024, 2, 29}, false, 1, 0, 60, 180, false);
      restart.record({2024, 3, 1}, false, 1, 0, 180, 360, true);
      assert(restart.summarise(period, totals));
      assert(totals.columns == 29 && totals.days == 2 && totals.words == 30 && totals.bars[27] == 20 &&
             totals.bars[28] == 10);
      assert(totals.books == 1 && !totals.finishedBooks);
      period.navigate(K::Down, today);
      assert(restart.summarise(period, totals));
      assert(totals.columns == 31 && totals.days == 1 && totals.words == 30 && !totals.books &&
             totals.finishedBooks == 1);
      period = {P::Week, {2024, 2, 29}};
      assert(restart.summarise(period, totals));
      assert(totals.columns == 7 && totals.days == 3 && totals.words == 60 && totals.bars[2] == 20 &&
             totals.bars[4] == 30);
      assert(totals.books == 1 && totals.finishedBooks == 1);
      restart.record({2024, 12, 29}, true, 9, 0, 0, 120, true);
      restart.record({2024, 12, 30}, true, 10, 0, 0, 60, true);
      restart.record({2025, 1, 5}, true, 11, 0, 0, 240, true);
      restart.record({2025, 1, 6}, true, 12, 0, 0, 300, true);
      period = {P::Week, {2025, 1, 1}};
      assert(restart.summarise(period, totals));
      assert(totals.days == 2 && totals.words == 50 && totals.articles == 2 && totals.finishedArticles == 2);
      assert(totals.bars[0] == 10 && totals.bars[6] == 40);
      period.navigate(K::Down, {2025, 1, 2});
      assert(period.focus.day == 2);
      period.navigate(K::Up, {2025, 1, 2});
      assert(period.focus.year == 2024 && period.focus.month == 12 && period.focus.day == 26);
      period = {P::Week, {2020, 1, 1}};
      period.navigate(K::Up, today);
      assert(period.focus.year == 2020 && period.focus.day == 1);
      assert(restart.summarise(period, totals) && totals.words == 0 && totals.days == 0);

      // Original version 1 file, with one article and 100 words in March.
      // Browsing is read-only. New reading migrates it without inventing data.
      uint32_t v1[36] = {1, 100, 1, 0, 0, 0, 1};
      v1[7 + 2] = 100;
      v1[19 + 2] = 1;
      v1[32] = 87;
      v1[34] = 600;
      v1[35] = 1;
      folio::Fingerprint digest;
      digest.write((const uint8_t*)v1, 31 * 4);
      digest.write((const uint8_t*)(v1 + 32), 4 * 4);
      v1[31] = digest.code;
      const auto old = Storage.mount + "/Folio/reading-2023.bin";
      std::ofstream(old, std::ios::binary).write((const char*)v1, sizeof(v1));
      period = {P::Month, {2023, 3, 1}};
      assert(restart.summarise(period, totals) && totals.words == 100 && totals.days == 1 && totals.partial);
      period.range = P::Week;
      assert(restart.summarise(period, totals) && totals.words == 0 && totals.days == 1 && totals.partial);
      assert(restart.flush() && fs::file_size(old) == sizeof(v1));
      restart.record({2023, 3, 2}, true, 87, 0, 0, 720, true);
      assert(restart.flush());
      ReadingYear migrated;
      assert(migrated.summarise(period, totals) && totals.days == 2 && totals.words == 20 && totals.partial);
      assert(totals.articles == 0 && totals.finishedArticles == 1);
      period.range = P::Year;
      assert(migrated.summarise(period, totals) && totals.words == 120 && totals.articles == 1 &&
             !totals.partial);
      assert(migrated.clear(2023) && migrated.summarise(period, totals) && totals.words == 0);
      // A fictional year exercises two entries per date, distinct titles,
      // the December boundary and the on-device totals layout.
      const unsigned days[] = {13, 18, 9, 16, 22, 11, 24, 19, 8, 14, 20, 26};
      when.year = 2026;
      unsigned expected = 0, serial = 0;
      for (unsigned m = 0; m < 12; ++m) {
        when.month = m + 1;
        for (unsigned d = 0; d < days[m]; ++d) {
          when.day = d + 1 + (m == 11 ? d / 7 : 0);
          const unsigned words = 525 + 31 * m + 125 * ((m + d * 3) % 7);
          restart.record(when, false, m, d, 0, 6 * words, d + 1 == days[m] && m % 4 != 0);
          restart.record(when, true, ++serial, 0, 0, 3600, d % 5 != 0);
          expected += words + 600;
        }
      }
      assert(restart.words() == expected && restart.flush());
      session.key(K::Left);
      session.key(K::Open);
      auto year = frame("reading-year-example");
      session.key(K::Up);
      assert(frame() != year);
      session.key(K::Down);
      assert(frame() == year);
      session.key(K::Left);
      const auto month = frame("reading-month-example");
      assert(month != year);
      session.key(K::Up);
      assert(frame() != month);
      session.key(K::Down);
      assert(frame() == month);
      session.key(K::Left);
      const auto week = frame("reading-week-boundary");
      assert(week != month && week != year);
      session.key(K::Up);
      const auto previous = frame("reading-week-example");
      assert(previous != week);
      session.key(K::Down);
      assert(frame() == week);
      session.key(K::Open);
      auto options = frame();
      session.key(K::Right);
      assert(frame() == options);
      session.key(K::Back);
      assert(frame() == week);
      session.key(K::Back);
      uint8_t saved = 0xff;
      assert(folio::Record<uint8_t>{}.load("read_range", 1, saved) && saved == P::Week);
      session.key(K::Left);
      session.key(K::Open);
      assert(frame() == week);
      session.key(K::Left);
      assert(frame() == year);
      session.key(K::Open);
      session.key(K::Open);
      assert(frame() != year);
      session.key(K::Open);
      session.key(K::Open);
      assert(frame() == year);
      std::cout << "PASS · week, month and year, boundary dates, history migration and filters\n";
      std::cout << "PASS · Wi-Fi queue, digest, EPUB import, 102 books, reading totals and year reset\n";
      return 0;
    }
    if (!strcmp(argv[4], "--article-preview")) {
      Storage.mount = argv[1];
      std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
      std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
          serif(std::istreambuf_iterator<char>{body}, {});
      assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
      std::vector<uint8_t> data(std::istreambuf_iterator<char>{std::cin}, {});
      assert(data.size() <= 262144 && Storage.ensureDirectoryExists("/Folio"));
      folio::Packet doc(true);
      assert(doc.parse(reinterpret_cast<const char*>(data.data()), data.size()));
      assert(!strcmp(Inbox::save(doc.root(), data.data(), data.size(), true), "shared"));
      frame("article-home");
      session.key(K::Open);
      assert(session.home.inbox.reading());
      frame("article-page");
      for (int n = 0; n < 3; n++) session.key(K::Right);
      assert(session.home.inbox.position() == 3);
      frame("article-four");
      session.key(K::Back);
      frame("article-resume");
      session.key(K::Open);
      assert(session.home.inbox.reading() && session.home.inbox.position() == 3);
      {
        Session restart;
        assert(restart.begin(font.data(), font.size(), true) && restart.addSerif(serif.data(), serif.size()));
        Pixels saved;
        restart.paint(saved.data(), {2026, 12, 29, 9, 41, 82});
        restart.key(K::Open);
        assert(restart.home.inbox.reading() && restart.home.inbox.position() == 3);
        restart.paint(saved.data(), {2026, 12, 29, 9, 41, 82});
        assert(saved == frame());
      }
      session.key(K::Open);
      frame("article-style");
      session.key(K::Left);
      session.key(K::Open);
      frame("article-delete");
      session.key(K::Back);
      session.key(K::Back);
      for (int i = 0; i < 3; ++i) session.key(K::Right);
      session.key(K::Open);
      frame("article-list");
      // Archive ages come from the sender's millisecond timestamp,
      // never from the current position, card mtime or a publication date.
      constexpr int64_t utc = 1799971200, cutoff = (utc - 7 * 86400) * 1000;
      auto addArticle = [&](std::string title, int64_t at, bool legacy = false) {
        std::string json = "{\"title\":\"" + title + "\",\"at\":" + std::to_string(at) +
                           (legacy ? ",\"format\":\"folio.clip/1\",\"text\":\"Legacy clip\"}"
                                   : ",\"format\":\"folio.clip/2\",\"author\":\"Morgan · news.example\",\"parts\":[\"Review me\"]}");
        folio::Packet packet;
        assert(packet.parse(json.data(), json.size()));
        assert(!strcmp(Inbox::save(packet.root(), (const uint8_t*)json.data(), json.size()), "shared"));
      };
      addArticle("No millisecond date", 100);
      addArticle("Exactly seven days", cutoff);
      addArticle("Old format", cutoff - 1, true);
      addArticle("Future", utc * 1000 + 1);
      for (int i = 1; i <= 6; ++i) addArticle("Review " + std::to_string(i), cutoff - i);
      auto& list = session.home.inbox;
      session.key(K::Up);
      const auto manage = frame("article-manage");
      assert(list.listed() == 11 && list.archivedCount() == 0);
      const ReadingPlace place{1, 1, 4};
      ReadingPlace returned{};
      auto savedStory = [&] {
        for (int i = 0; i < list.listed(); ++i)
          if (!strcmp(list.listedItem(i).title, "Review 1")) return i;
        return -1;
      };
      assert(savedStory() >= 0 && list.place(savedStory(), returned, &place));
      StoryIndex::Item credit{};
      strcpy(credit.author, "news.example");
      credit.splitCredit();
      assert(!credit.author[0] && !strcmp(credit.source, "news.example"));
      assert(!strcmp(list.listedItem(0).author, "Morgan") && !strcmp(list.listedItem(0).source, "news.example"));
      session.key(K::Open);
      assert(manage != frame("article-no-clock", false, utc));
      session.key(K::Open);
      const auto preview = frame("article-archive", false, utc);
      session.key(K::Right);
      assert(frame("article-archive-next", false, utc) != preview);
      session.key(K::Back);
      assert(list.listed() == 11 && frame(nullptr, false, utc) == manage);
      session.key(K::Open);
      addArticle("Just in", utc * 1000);
      session.key(K::Open);  // Selection changed before confirmation.
      assert(list.listed() == 12 && !list.archivedCount());
      session.key(K::Down);
      frame(nullptr, false, utc);
      session.key(K::Open);
      session.key(K::Open);
      assert(list.listed() == 6 && list.archivedCount() == 6);
      assert(list.article(true) && list.savedPage(*list.article(true)) == 3);
      {
        Inbox reboot;
        reboot.begin();
        reboot.open(Inbox::List::Articles);
        assert(reboot.complete() && reboot.listed() == 6 && reboot.archivedCount() == 6);
        assert(reboot.article(true) && reboot.savedPage(*reboot.article(true)) == 3);
      }
      assert(savedStory() < 0 && !strcmp(list.archivedItem(0).title, "Review 1"));
      // A truncated archive cannot hide anything, and the healthy snapshot
      // remains recoverable. A partial write must never alter the body.
      auto sidecar = fs::path(Storage.mount) / "Folio/article-archive.idx";
      fs::rename(sidecar, sidecar.string() + ".save");
      std::ofstream(sidecar) << "bad";
      {
        Inbox damaged;
        damaged.begin();
        damaged.open(Inbox::List::Articles);
        assert(!damaged.complete() && damaged.listed() == 12 && !damaged.archivedCount());
        assert(!damaged.updateArchive(utc, 6));
      }
      fs::rename(sidecar.string() + ".save", sidecar);
      session.key(K::Back);
      session.key(K::Back);
      session.daily.sync.relayArticle = session.daily.sync.relayArticleArchived = true;
      frame("article-archived-badge");
      for (int n = 0; n < 3; ++n) session.key(K::Right);
      session.key(K::Open);
      assert(!session.daily.sync.relayArticle && !session.daily.sync.relayArticleArchived);
      frame("article-archived-notice");
      session.key(K::Up);
      session.key(K::Right);
      session.key(K::Open);
      frame("article-restore");
      session.key(K::Open);
      assert(list.listed() == 12 && !list.archivedCount());
      assert(savedStory() >= 0 && list.place(savedStory(), returned) && returned.anchor == 4);
      session.key(K::Back);
      session.key(K::Open);
      assert(list.proseOpen());  // Shortcut returns directly to Articles.
      session.key(K::Back);
      session.key(K::Back);
      session.key(K::Left);
      session.key(K::Open);
      frame("article-tools");
      session.key(K::Left);
      session.key(K::Open);
      frame("article-year");
      session.key(K::Open);
      session.key(K::Open);
      frame("article-paused");
      session.key(K::Back);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Left);
      session.key(K::Open);
      frame("article-bulk");
      session.key(K::Right);
      session.key(K::Open);
      session.key(K::Left);
      session.key(K::Open);
      frame("article-confirm");
      session.key(K::Back);
      session.key(K::Open);
      session.key(K::Open);
      assert(!session.home.inbox.article(false));
      return 0;
    }
    if (!strcmp(argv[4], "--story")) {
      Storage.mount = argv[1];
      fs::create_directories(Storage.mount);
      std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
      std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
          serif(std::istreambuf_iterator<char>{body}, {});
      assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
      auto& inbox = session.home.inbox;
      PhonePacket phone;
      ArticleTransfer sink;
      bool visible = false;
      int resumed = 0;
      while (std::cin.peek() != EOF) {
        int n = std::cin.get();
        if (!n) {
          // A new process has no state beyond the card.
          if (phone.kind) ++resumed;
          phone.reset();
          sink = ArticleTransfer{};
          continue;
        }
        uint8_t buf[244];
        assert(n >= 2 && n <= 244 && std::cin.read(reinterpret_cast<char*>(buf), n));
        assert(Delivery::permits(true, true, Delivery::option('d'), phone.kind, buf[0]));
        assert(!Delivery::permits(true, true, Delivery::option('c'), phone.kind, buf[0]));
        assert(phone.accept(buf, n));
        if (!phone.complete()) continue;
        assert(phone.kind == 'J');
        int len = std::cin.get();
        assert(len > 0 && len <= 20);
        std::string expected(len, '\0');
        assert(std::cin.read(expected.data(), len));
        const auto actual = sink.accept(phone.bytes.get(), phone.length, true);
        if (expected != actual) std::cerr << "Wanted " << expected << " but got " << actual << std::endl;
        assert(expected == actual);
        if (expected == "shared") visible = true;
        phone.reset();
        inbox.refresh();
        assert(inbox.size(false) == int(visible));
        assert(inbox.size(true) == 0);
      }
      assert(resumed == 1 && visible && !phone.kind && !Storage.exists("/Folio/article.partial"));
      assert(!Storage.exists("/Folio/a-9.json"));
      assert(!strcmp(inbox.article(false)->source, "Harbour Journal"));
      assert(!strcmp(inbox.article(false)->author, "Morgan Lee"));
      fs::copy_file(Storage.mount + "/Folio/a-8.json", Storage.mount + "/verified.json");
      frame();
      session.key(K::Open);
      assert(inbox.reading() && inbox.position() == 0);
      auto first = frame();
      if (fs::file_size(Storage.mount + "/Folio/a-8.json") > 190000) {
        // The test cover has a black left half and white right half.
        for (int x = 60; x < 420; x++) assert(bool(first[(479 - x) * 100 + 30] & 1) == (x >= 240));
      }
      for (int i = 0; i < 12; i++) session.key(K::Right);
      assert(inbox.position() == 12);
      session.key(K::Back);
      assert(!inbox.reading() && inbox.article(true) && inbox.savedPage(*inbox.article(true)) == 12);
      frame();
      session.key(K::Open);
      assert(inbox.reading() && inbox.position() == 12);
      for (int i = 0; i < 4096; i++) session.key(K::Right);
      assert(inbox.position() > 12);
      frame();
      std::cout << "PASS · one article, resumed from card, saved position and final page "
                << inbox.position() + 1 << std::endl;
      session.key(K::Open);
      frame();
      session.key(K::Back);
      assert(inbox.reading() && Storage.exists("/Folio/a-8.json"));
      session.key(K::Open);
      session.key(K::Left);
      session.key(K::Open);
      session.key(K::Open);
      assert(!inbox.reading() && !Storage.exists("/Folio/a-8.json"));
      // The new catalogue does not consume legacy photo/clip capacity.
      for (int i = 1; i <= 40; i++) {
        auto json = std::string(R"({"format":"folio.clip/2","parts":["Body"],"at":)") + std::to_string(i) +
                    R"(,"title":"Copy"})";
        folio::Packet doc;
        assert(doc.parse(json.c_str(), json.size()));
        assert(!strcmp(
            Inbox::save(doc.root(), reinterpret_cast<const uint8_t*>(json.c_str()), json.size(), true),
            "shared"));
      }
      Inbox reopened;
      reopened.begin();
      reopened.refresh();
      assert(reopened.size(false) == 40 && reopened.article(false)->at == 40 && !reopened.article(true));
      return 0;
    }
    if (!strcmp(argv[4], "--approved-app")) {
      Storage.mount = argv[1];
      PhonePacket phone;
      char length;
      int receipts = 0;
      while (std::cin.get(length)) {
        uint8_t buf[20];
        assert(length >= 2 && length <= 20 && std::cin.read(reinterpret_cast<char*>(buf), length));
        assert(!Delivery::permits(true, true, Delivery::option('o'), phone.kind, buf[0]));
        assert(Delivery::permits(true, true, Delivery::option('A'), phone.kind, buf[0]));
        assert(phone.accept(buf, length));
        if (!phone.complete()) continue;
        assert(phone.kind == 'I');
        assert(!strcmp(PhoneInstall::save('A', phone.bytes.get(), phone.length), "installed"));
        receipts++;
        phone.reset();
      }
      assert(receipts == 1);
      return 0;
    }
    if (!strcmp(argv[4], "--auto")) {
      Storage.mount = argv[1];
      DayTransfer target;
      PhonePacket phone;
      PhoneCounts counts{};
      const uint32_t now = 1798536600;
      uint32_t since = 0;
      std::string order;
      char length;
      while (std::cin.get(length)) {
        uint8_t buf[20];
        assert(length >= 2 && length <= 20 && std::cin.read(reinterpret_cast<char*>(buf), length));
        assert(Delivery::permits(true, true, Delivery::option('o'), phone.kind, buf[0]));
        assert(phone.accept(buf, length));
        if (!phone.complete()) continue;
        auto* data = phone.bytes.get();
        auto n = phone.length;
        order += char(phone.kind);
        if (phone.kind == 'H') {
          assert(counts.read(data, n, now) && counts.size == 1 && counts.count[0] == 3);
          assert(!strcmp(counts.names[0], "Rail"));
        } else if (phone.kind == 'B') {
          assert(!saveBrief(data, n, 1, now, since, target));
          assert(!saveBrief(data, n, 2, now - 121, since, target));
          assert(!saveBrief(data, n, 2, now + 1801, since, target));
          assert(saveBrief(data, n, 2, now, since, target) && since == now);
          assert(!saveBrief(data, n, 2, now, since, target));
        } else if (phone.kind == 'L') {
          assert(!strcmp(saveArticle(data, n), "shared"));
          assert(!strcmp(saveArticle(data, n), "shared"));
          assert(!Storage.exists("/Folio/inbox-1.json"));
        } else
          assert(phone.kind == 'Z' && n == 1 && *data == '1');
        phone.reset();
      }
      assert(order == "HBLZ");
      return 0;
    }
    if (!strcmp(argv[4], "--phone")) {
      Storage.mount = argv[1];
      DayTransfer target;
      PhonePacket phone;
      bool day = false, settings = false;
      char length;
      while (std::cin.get(length)) {
        uint8_t buf[20];
        assert(length >= 2 && length <= 20 && std::cin.read(reinterpret_cast<char*>(buf), length));
        if (buf[0] != '+' && phone.kind) phone.reset();  // new connection
        assert(phone.accept(buf, length));
        if (phone.complete()) {
          if (phone.kind == 'T') {
            int zone{};
            time_t utc{};
            assert(Bundle::timePacket(phone.bytes.get(), phone.length, utc, zone));
          } else if (phone.kind == 'P') {
            assert(phone.length == 1 && phone.bytes.get()[0] == '2');
          } else if (phone.kind == 'W') {
            Weather weather;
            weather.begin();
            assert(weather.phone(phone.bytes.get(), phone.length));
            assert(weather.latest.temp == 11 && weather.latest.at == 615);
          } else if (phone.kind == 'S') {
            Weather weather;
            weather.begin();
            Bundle packet;
            assert(packet.save(phone.bytes.get(), phone.length, weather, target) && packet.sky && packet.day);
            day = packet.day;
          } else if (strchr("ANR", phone.kind)) {
            const char* result = PhoneInstall::save(phone.kind, phone.bytes.get(), phone.length);
            assert(!strcmp(result, phone.kind == 'A'   ? "installed"
                                   : phone.kind == 'N' ? "updated"
                                                       : "shared"));
          } else if (phone.kind == 'D') {
            day = target.save(phone.bytes.get(), phone.length);
          } else {
            NetworkKey cfg;
            settings = cfg.parse(phone.bytes.get(), phone.length);
          }
          phone.reset();
        }
      }
      assert(day && settings);
      if (Storage.exists("/Folio/inbox-1.json")) {
        std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
        std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
            serif(std::istreambuf_iterator<char>{body}, {});
        assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
        assert(session.inLibrary());
        auto output = [](const char* name) {
          auto pixels = frame();
          std::ofstream(Storage.mount + name, std::ios::binary)
              .write(reinterpret_cast<const char*>(pixels.data()), pixels.size());
        };
        press(K::Back);
        press(K::Right);
        press(K::Open);
        assert(session.daily.shelfView());
        for (int i = 0; i < 4; i++) press(K::Right);
        press(K::Open);
        assert(session.daily.shelfView()->inApp());
        output("/phone-app.raw");
        press(K::Back);
        press(K::Back);
        press(K::Back);
        press(K::Left);  // Reading tools
        press(K::Left);  // Photos
        press(K::Open);
        press(K::Open);
        output("/phone-image.raw");
        press(K::Open);
        press(K::Open);
        assert(session.daily.display.saved.choice == SleepArt::Photo);
        Pixels bytes;
        session.sleep(bytes.data());
        std::ofstream(Storage.mount + "/phone-sleep.raw", std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      }
      std::cout << "PASS · phone frames saved a brief and parsed test settings" << std::endl;
      return 0;
    }
    assert(!strcmp(argv[4], "--receive"));
    Storage.mount = argv[1];
    DayTransfer receive;
    auto query = [](const char* request) { return session.daily.developer.log.query(request); };
    auto& logs = session.daily.developer.log;
    logs.begin();
    assert(logs.toggle());
    for (int i = 0; i < 515; ++i) {
      int title = i % 3;
      logs.afterFrame(title, title, K::Open, i * 37, 15, 8, 217, i % 10 == 0, i);
    }
    assert(logs.flush());
    logs.begin();
    uint32_t now = 0;
    for (unsigned char c : std::string("FOLIO DAY 123 00000000\n")) receive.accept(c, ++now, true);
    assert(receive.active() && !strcmp(receive.poll(now + 5001, true), "FOLIO DAY ERROR timeout"));
    for (unsigned char c : std::string("FOLIO DAY 123 00000000\n")) receive.accept(c, ++now, true);
    assert(receive.active() && !strcmp(receive.poll(++now, false), "FOLIO DAY ERROR busy"));
    char byte;
    while (std::cin.get(byte)) {
      if (const char* reply = receive.accept(uint8_t(byte), ++now, true, query)) std::cout << reply << std::endl;
    }
    std::ifstream face(argv[2], std::ios::binary), body(argv[3], std::ios::binary);
    std::vector<uint8_t> font(std::istreambuf_iterator<char>{face}, {}),
        serif(std::istreambuf_iterator<char>{body}, {});
    assert(session.begin(font.data(), font.size(), true) && session.addSerif(serif.data(), serif.size()));
    assert(session.canReceive());
    press(K::Down);
    assert(session.showingToday());
    press(K::Open);
    assert(!session.canReceive() && !session.daily.failed() && !session.daily.isExample());
    auto* brief = session.daily.daybook();
    assert(brief && brief->pages() > 0);
    const auto first = frame();
    auto last = first;
    for (int page = 1; page < brief->pages(); ++page) {
      press(K::Open);
      auto next = frame();
      assert(next != last && brief->pageNumber() == page + 1);
      last = next;
    }
    press(K::Open);
    assert(frame() == first);
    std::cerr << "PASS · imported day renders and navigates " << brief->pages() << " pages\n";
    return 0;
  }
#endif
  assert(argc == 4);
  idleTest();
  Storage.mount = argv[1];
  fs::create_directory(Storage.mount + "/Folio");
  file("/Folio/untouched", "untouched");
  std::ifstream input(argv[2], std::ios::binary);
  std::vector<uint8_t> font(std::istreambuf_iterator<char>{input}, {});
  std::string txt;
  for (int i = 0; i < 200; ++i) txt += "The morning mist passed over the harbour.\n";
  file("/Notes.TXT", txt);
  file("/Wrong.epub", "bad");
  auto& lib = session.library;
  lib.add("/Wrong.epub");
  lib.add("/Notes.TXT");
  lib.add("/.hidden.epub");
  lib.add("/Other.jpeg");
  lib.add("/Low-Water.epub");
  assert(lib.count() == 3);
  assert(session.begin(font.data(), font.size(), true));
#if FOLIO_DAILY
  std::ifstream serifInput(argv[3], std::ios::binary);
  std::vector<uint8_t> serif(std::istreambuf_iterator<char>{serifInput}, {});
  assert(session.addSerif(serif.data(), serif.size()));
  // Replay every 0.3.9 scenario via the real, reversible layout switch.
  for (auto k : {K::Back, K::Right, K::Right, K::Right, K::Right, K::Right, K::Open, K::Left, K::Open}) press(k);
  assert(session.homes.classic());
  apps();
  press(K::Right);
  press(K::Open);
  assert(session.home.inFiles());
#endif
  usbTest(frame("library"), "library");
  press(K::Open);
  auto reader = lib.current();
  assert(reader && std::string(reader->title()) == "Low Water" && reader->chapters() == 3);
  auto first = frame("book");
#if FOLIO_DAILY
  assert(!session.canReceive());
#endif
  usbTest(first, "book");
  std::cout << "PASS · USB label bounded to status bar, book unchanged\n";
  assert(reader->count() > 1);
  int pages = 0;
  for (;;) {
    auto pos = reader->position();
    std::cout << profile << " chapter " << pos.spine + 1 << " page " << pos.page + 1 << " / "
              << reader->count() << " scratch peak " << reader->peakWork() << " cache "
              << reader->cacheBytes() << "\n";
    ++pages;
    press(K::Down);
    assert(lib.current() && pages < 100);
    if (pos == reader->position()) break;
    frame();
    assert(lib.current());
  }
  assert(reader->position().spine == 2);
  for (int i = 0; i < pages; ++i) press(K::Up);
  assert(lib.current() && reader->position() == Location{} && frame() == first);
  press(K::Right);
  press(K::Open);
  assert(reader->position().size == 30);
  assert(frame("reflow") != first);
  auto place = reader->position();
  press(K::Back);
  press(K::Open);
  assert(lib.current() && lib.current()->position() == place);
#if FOLIO_DAILY
  press(K::Back);
  press(K::Back);
  press(K::Left);
  frame("resume");
  press(K::Open);
  assert(lib.current() && lib.current()->position() == place);
#endif
  press(K::Down);
  auto second = lib.current()->position();
  assert(second != place);
#if FOLIO_DAILY
  session.daily.display.saved.choice = SleepArt::Minimal;
#endif
  frame("sleep", true);
  press(K::Open);
  assert(lib.current()->position() == second);
  // Discard a torn latest record and load the prior slot.
  press(K::Back);
  for (auto& f : fs::directory_iterator(Storage.mount + "/Folio/core")) {
    if (f.path().filename().string().find("book_") == 0 &&
        f.path().extension() == (FOLIO_DAILY ? ".0" : ".1"))
      std::ofstream(f.path()) << "broken";
  }
  press(K::Open);
  assert(lib.current()->position() == second);
  press(K::Back);
  press(K::Right);
  press(K::Open);
#if FOLIO_DAILY
  assert(session.home.inFiles());
  press(K::Right);
  press(K::Open);
#endif
  assert(lib.current() && lib.current()->count() > 1);
  frame("text");
  press(K::Down);
  assert(lib.current()->position().page == 1);
  press(K::Back);
#if FOLIO_DAILY
  // The TXT has moved ahead of the EPUB in Recently opened.
  press(K::Right);
#endif
  press(K::Right);
  press(K::Open);
  assert(!lib.current() && lib.error());
  frame("error");
  assert(!fs::exists(Storage.mount + "/Folio/state"));
  assert(fs::file_size(Storage.mount + "/Folio/untouched") == 9);
  std::cout << "PASS · " << profile << " EPUB, " << pages
            << " pages, reverse traversal, reflow, resume, sleep, torn record, "
               "TXT and invalid file\n";
  Session stress;
  stress.library.add("/Long.epub");
  assert(stress.begin(font.data(), font.size(), true));
  if (!stress.inLibrary()) stress.key(K::Down);
  stress.key(K::Open);
  auto longBook = stress.library.current();
  assert(longBook && longBook->count() > 100 && longBook->cacheBytes() <= 1536 * 1024);
  auto n = longBook->count();
  std::cout << "Long chapter · " << n << " pages, cache " << longBook->cacheBytes() << " bytes, scratch peak "
            << longBook->peakWork() << " bytes\n";
  Pixels large;
  for (unsigned i = 0; i < n; ++i) {
    assert(longBook->position().page == i);
    stress.paint(large.data());
    assert(stress.library.current());
    stress.key(K::Down);
    assert(stress.library.current());
  }
  assert(longBook->position().spine == 1);
  stress.key(K::Up);
  assert(longBook->position().spine == 0 && longBook->position().page == n - 1);
  stress.key(K::Back);
  Session missing;
  assert(missing.begin(font.data(), font.size(), false));
  Pixels buffer;
  missing.key(K::Open);
  missing.paint(buffer.data());
  assert(hasMark(buffer));
  assert(!missing.library.current());
#if FOLIO_DAILY
  // A packet must match the custom page selected in a loadout.
  file(
      "/Folio/layout.folio.json",
      R"({"format":"folio.loadout/1","name":"Coast","first":"apps","apps":["page","settings"],"size":1,"theme":"coast","cadence":"daily","pageTitle":"Tides"})");
  Session custom;
  assert(custom.begin(font.data(), font.size(), true));
  custom.key(K::Open);
  assert(custom.daily.failed());
  custom.key(K::Back);
  file(
      "/Folio/today.day.json",
      R"({"format":"folio.day/1","date":"2026-12-29","source":"manual","page":{"title":"Tides","rows":[{"time":"10am","name":"High tide"}]}})");
  custom.key(K::Open);
  assert(!custom.daily.failed() && !custom.daily.isExample() && !custom.daily.atHome());
  custom.paint(buffer.data());
  file("/Folio/layout.folio.json", folio::PRESET1);
  Session alternate;
  assert(alternate.begin(font.data(), font.size(), true) && alternate.inLibrary());
  alternate.paint(buffer.data());
  assert(ink(buffer, 100, 127) && !ink(buffer, 350, 127));
  alternate.key(K::Down);
  alternate.paint(buffer.data());
  assert(!ink(buffer, 100, 381) && ink(buffer, 350, 381));
  // A second boot should start on the book closed most recently even if sort
  // order changes.
  Session again;
  again.library.add("/Notes.TXT");
  again.library.add("/Long.epub");
  assert(again.begin(font.data(), font.size(), true) && again.inLibrary());
  again.key(K::Open);
  assert(again.library.current() && again.library.current()->count() == n &&
         again.library.current()->position().page == n - 1);
#endif
}
