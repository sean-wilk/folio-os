#pragma once
// Synthetic NVS and station. Never use a real network or an owner's backup.
static void wifiTests() {
  struct Store {
    std::vector<uint8_t> bytes;
    bool full = false;
    size_t getBytesLength(const char*) const { return bytes.size(); }
    size_t getBytes(const char*, uint8_t* out, size_t len) const {
      if (bytes.size() != len) return 0;
      memcpy(out, bytes.data(), len);
      return len;
    }
    size_t putBytes(const char*, const uint8_t* src, size_t len) {
      if (full) return 0;
      bytes.assign(src, src + len);
      return len;
    }
    bool remove(const char*) {
      if (full) return false;
      bytes.clear();
      return true;
    }
  } prefs;
  NetworkKey old{"Apartment", "test-1234", {}};
  memset(old.token, 'a', 64);
  prefs.putBytes("wifi", reinterpret_cast<const uint8_t*>(&old), sizeof(old));
  WifiProfiles saved;
  assert(saved.load(prefs) && saved.count == 1 && saved.valid());
  assert(prefs.bytes.size() == sizeof(old) && !strcmp(saved.token, old.token));
  auto changed = saved;
  assert(changed.put({"Mobile", "test-5678"}));
  prefs.full = true;
  assert(!saved.replace(prefs, changed) && saved.count == 1);
  prefs.full = false;
  assert(saved.replace(prefs, changed));
  WifiProfiles reload;
  assert(reload.load(prefs) && reload.count == 2 && !strcmp(reload.token, old.token));
  assert(reload.index("Apartment") == 1 && reload.index("Mobile") == 0);
  assert(reload.put({"Mobile", "updated-123"}) && reload.count == 2);
  assert(!strcmp(reload.items[0].password, "updated-123"));
  assert(!reload.put({"Mobile", "short"}) && !reload.put({"", "12345678"}));
  assert(reload.provision({"Laptop", "abcd5678", "books"}) && reload.booksOnly());
  assert(reload.provision(old) && !reload.booksOnly() && reload.count == 3);
  assert(reload.put({"Four", "test-1234"}) && reload.put({"Five", "test-1234"}) &&
         reload.put({"Six", "test-1234"}) && !reload.put({"Seven", "test-1234"}));
  assert(reload.count == 6 && reload.put({"Mobile", "test-1234"}) && reload.valid());
  assert(reload.erase("Five") && reload.index("Five") < 0 && !reload.erase("unknown"));
  assert(saved.replace(prefs, reload));
  prefs.bytes[1] = 255;
  assert(!saved.load(prefs) && saved.count == 5);
  prefs.bytes.resize(2);
  assert(!saved.load(prefs));
  assert(saved.replace(prefs, changed));
  WifiSurvey scan;
  scan.add(saved, "Mobile", -23, 1, WifiSurvey::Open);
  scan.add(saved, "Mobile", -72, 6, WifiSurvey::Personal);
  scan.add(saved, "Mobile", -45, 8, WifiSurvey::Personal);
  scan.add(saved, "Apartment", -41, 11, WifiSurvey::Personal);
  scan.add(saved, "", -30, 8, WifiSurvey::Personal);
  scan.add(saved, "bad\nname", -21, 10, WifiSurvey::Personal);
  assert(scan.count == 2 && scan.rows[0].channel == 11 && scan.rows[1].channel == 8);
  for (int i = 0; i < 50; ++i)
    scan.add(saved, ("Other-" + std::to_string(i)).c_str(), -21, 1, WifiSurvey::Personal);
  assert(scan.count == WifiSurvey::Max && scan.rows[0].known && scan.rows[1].known);
  struct Fake {
    WifiSurvey found;
    unsigned ms = 0;
    bool cancel = false;
    int calls = 0;
    std::string accepted, last;
    unsigned elapsed() const { return ms; }
    bool stopped() const { return cancel; }
    bool scan(WifiSurvey& out, const WifiProfiles&) {
      ms += 900;
      out = found;
      return true;
    }
    bool join(const WifiEntry& n, unsigned, unsigned until) {
      assert(until <= 5000 && until > ms);
      ++calls;
      last = n.ssid;
      ms = until;
      return last == accepted;
    }
  };
  Fake station{};
  station.found = scan;
  station.accepted = "Apartment";
  assert(joinSaved(station, saved, 5000) && station.calls == 2 && station.ms == 5000);
  station = Fake{};
  station.found.add(saved, "Apartment", -36, 11, WifiSurvey::Personal);
  station.accepted = "Apartment";
  assert(joinSaved(station, saved, 5000) && station.calls == 1);
  station = Fake{};
  station.found.add(saved, "Mobile", -30, 1, WifiSurvey::Open);
  assert(!joinSaved(station, saved, 5000) && !station.calls);
  station = Fake{};
  station.cancel = true;
  assert(!joinSaved(station, saved, 5000) && station.ms == 0);
  assert(changed.erase("Mobile") && saved.replace(prefs, changed) && !saved.booksOnly());
  station = Fake{};
  station.accepted = "Apartment";
  assert(joinSaved(station, saved, 5000) && station.calls == 1);
  assert(changed.erase("Apartment") && changed.booksOnly());
  prefs.full = true;
  assert(!saved.replace(prefs, changed) && saved.count == 1);
  prefs.full = false;
  assert(saved.replace(prefs, changed) && !saved.count && prefs.bytes.empty());
  const char request[] = R"({"ssid":"Mobile","password":"test-1234","token":"keep"})";
  NetworkKey sent{};
  auto bytes = reinterpret_cast<const uint8_t*>(request);
  assert(!sent.parse(bytes, strlen(request)));
  assert(sent.parse(bytes, strlen(request), old.token) && !strcmp(sent.token, old.token));
  WifiEntry target;
  assert(!target.fromPhone(sent, "mobile") && !target.fromPhone(sent, ""));
  assert(target.fromPhone(sent, "Mobile") && !strcmp(target.password, "test-1234"));
  assert(sent.parse(bytes, strlen(request), "books") && sent.booksOnly());
  assert(changed.provision(old) && saved.replace(prefs, changed));
  const auto beforeTest = prefs.bytes;
  assert(!saved.saveTested(prefs, target, "Mobile", true, false));  // bad password
  assert(!saved.saveTested(prefs, target, "Mobile", false, true));  // disconnect/cancel
  assert(!saved.saveTested(prefs, target, "Other", true, true));
  prefs.full = true;
  assert(!saved.saveTested(prefs, target, "Mobile", true, true));
  assert(prefs.bytes == beforeTest && saved.count == 1);
  prefs.full = false;
  assert(saved.saveTested(prefs, target, "Mobile", true, true));
  assert(reload.load(prefs) && reload.count == 2 && reload.index("Mobile") == 0 &&
         !strcmp(reload.token, old.token) && reload.index("Apartment") == 1);
  // Reach every printable character using the same controls as on the Classic.
  WifiPanel kb;
  kb.view = WifiPanel::Typing;
  auto& pad = kb.keyboard;
  bool reachable[127]{};
  auto check = [&]() {
    auto ch = unsigned(kb.input.password[0]);
    assert(ch >= 32 && ch < 127 && !reachable[ch]);
    reachable[ch] = true;
    kb.key(Key::Back);
    assert(!kb.input.password[0]);
  };
  for (int layout = 0; layout < 3; ++layout) {
    if (layout == 1) {
      kb.key(Key::Up);
      kb.key(Key::Up);
      assert(pad.mode == WifiKeyboard::Caps);
    }
    if (layout == 2) {
      kb.key(Key::Up);
      assert(pad.mode == WifiKeyboard::Lower);
      kb.key(Key::Down);
      assert(pad.numbers);
    }
    for (int r = 0; r < pad.rows(); ++r) {
      for (int i = 0; pad.group(r)[i]; ++i) {
        kb.key(Key::Open);
        for (int m = 0; m < i; ++m) kb.key(Key::Right);
        kb.key(Key::Open);
        check();
      }
      kb.key(Key::Right);
    }
    if (!layout) {
      kb.key(Key::Open);
      check();
    }
    for (int i = 0; i < 3; ++i) kb.key(Key::Right);
  }
  for (int ch = 32; ch < 127; ++ch) assert(reachable[ch]);
  kb.key(Key::Down);
  kb.key(Key::Open);
  kb.key(Key::Up);
  kb.key(Key::Open);
  assert(!strcmp(kb.input.password, "A") && pad.mode == WifiKeyboard::Lower);
  kb.key(Key::Left);
  kb.key(Key::Open);
  assert(kb.view == WifiPanel::Typing);
  kb.key(Key::Right);
  for (int i = 0; i < 140; ++i) kb.key(Key::Open);
  assert(strlen(kb.input.password) == 63);
  if (pad.picking) kb.key(Key::Back);
  kb.key(Key::Left);
  kb.key(Key::Left);
  kb.key(Key::Open);
  assert(kb.view == WifiPanel::Detail);
  for (auto b : kb.input.password) assert(!b);
  kb.open(true);
  kb.scanned(scan, true);
  kb.key(Key::Left);
  assert(kb.row == scan.count);
  kb.key(Key::Open);
  assert(kb.view == WifiPanel::Scanning);
  kb.key(Key::Back);
  assert(kb.cancel);
  std::cout << "PASS · Wi-Fi migration, preservation, capacity, removal, scan, fallback and time budget\n";
}
