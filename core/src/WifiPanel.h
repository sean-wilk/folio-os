#pragma once
#include "Chrome.h"
#include "WifiProfiles.h"

namespace core {
struct WifiPanel {
  enum View { Closed, Scanning, List, Detail, Typing, Joining, Forget, Result };
  View view = Closed;
  WifiSurvey nearby;
  char saved[WifiProfiles::Max][33]{};
  int count = 0, row = 0, choice = 0, cursor = 0;
  bool savedTab = false, fromMenu = false, cancel = false, removing = false;
  WifiEntry input;
  const char* note = nullptr;
  bool showing() const { return view != Closed; }
  void sync(const WifiProfiles& profiles) {
    count = profiles.count;
    memset(saved, 0, sizeof(saved));
    for (int i = 0; i < count; ++i) strcpy(saved[i], profiles.items[i].ssid);
    for (int i = 0; i < nearby.count; ++i) {
      auto& entry = nearby.rows[i];
      entry.known = entry.kind == WifiSurvey::Personal && profiles.index(entry.ssid) >= 0;
    }
  }
  int index(const char* name) const {
    for (int i = 0; i < count; ++i)
      if (!strcmp(name, saved[i])) return i;
    return -1;
  }
  void clearPassword() {
    volatile char* p = input.password;
    for (size_t i = 0; i < sizeof(input.password); ++i) p[i] = 0;
  }
  void open(bool menu) {
    fromMenu = menu;
    row = choice = 0;
    input = {};
    savedTab = cancel = removing = false;
    view = Scanning;
    note = nullptr;
  }
  void finish(const char* text) {
    clearPassword();
    removing = cancel = false;
    view = Result;
    note = text;
  }
  void scanned(const WifiSurvey& survey, bool ok) {
    nearby = survey;
    note = ok ? nullptr : "Scan failed. Try again near your router.";
    row = 0;
    view = List;
  }
  int size() const { return savedTab ? count : nearby.count; }
  bool known() const { return index(input.ssid) >= 0; }
  static constexpr char keys[] =
      "abcdefghijklmnopqrstuvwxyz"
      "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
      "0123456789"
      "!@#$%^&*()-_=+[]{};:'\",.<>/?\\|`~";
  static_assert(sizeof(keys) == 95);
  void type(Key k) {
    if (k == Key::Back) {
      clearPassword();
      view = Detail;
      return;
    }
    if (horizontal(k)) {
      if (cursor >= 100) return;
      if (cursor >= 90) {
        int column = cursor >= 97 ? 5 : cursor >= 94 ? 4 : cursor - 90;
        int next = move(column, 6, k);
        cursor = next == 5 ? 97 : 90 + next;
      } else cursor = cursor / 10 * 10 + move(cursor % 10, 10, k);
    }
    else if (k == Key::Up || k == Key::Down) cursor = move(cursor / 10, 11, k) * 10 + cursor % 10;
    else if (k == Key::Open) {
      auto n = strlen(input.password);
      if (cursor >= 100) {
        if (n >= 8) view = Joining;
      } else if (cursor >= 97) {
        if (n) input.password[n - 1] = 0;
      } else if (n < 63) input.password[n] = cursor >= 94 ? ' ' : keys[cursor];
    }
  }
  void key(Key k) {
    if (view == Scanning || view == Joining) {
      if (k == Key::Back) cancel = true;
    } else if (view == Typing) type(k);
    else if (view == Result) {
      if (k == Key::Back || k == Key::Open) {
        view = List;
        row = std::min(row, size());
        note = nullptr;
      }
    } else if (view == Forget) {
      if (k == Key::Open) removing = true;
      else if (k == Key::Back) view = Detail;
    } else if (view == Detail) {
      if (k == Key::Back) view = List;
      else if (known() && k != Key::Open) choice = move(choice, 3, k);
      else if (k == Key::Open) {
        if (known() && choice == 0) view = Joining;
        else if (known() && choice == 2) view = Forget;
        else if (!known() && count == WifiProfiles::Max) {
          savedTab = true;
          row = 0;
          finish("Six networks saved. Forget a network in Saved to make room.");
        } else {
          cursor = 0;
          clearPassword();
          view = Typing;
        }
      }
    } else if (view == List) {
      if (k == Key::Back) {
        view = Closed;
        nearby = WifiSurvey{};
        input = {};
      } else if (k == Key::Up || k == Key::Down) {
        savedTab = !savedTab;
        row = 0;
      } else if (k != Key::Open) row = move(row, size() + 1, k);
      else if (row == size()) {
        savedTab = false;
        view = Scanning;
        cancel = false;
      } else {
        input = {};
        strcpy(input.ssid, savedTab ? saved[row] : nearby.rows[row].ssid);
        choice = 0;
        if (!savedTab && nearby.rows[row].kind != WifiSurvey::Personal)
          finish("Choose a password-protected personal network. Open, hotel sign-in and enterprise networks are unsupported.");
        else view = Detail;
      }
    }
  }
  void keyboard(Canvas& c) const {
    c.text(24, 184, 24, input.ssid, 432, 1, true);
    char line[64];
    auto n = strlen(input.password);
    snprintf(line, sizeof(line), "Password   /   %u of 63 characters", unsigned(n));
    c.text(24, 222, 21, line);
    c.text(24, 258, 19, "Side keys move rows. Top row ↑ to join.");
    for (int i = 0; i < 94; ++i) {
      const int x = 25 + 43 * (i % 10), y = 278 + 40 * (i / 10);
      char ch[] = {keys[i], 0};
      c.text(x, y + 28, 24, ch, 42, 1, true, true);
      if (cursor == i) c.outline(x, y, 42, 40);
    }
    c.text(197, 667, 20, "Space", 128, 1, true, true);
    c.text(326, 667, 20, "Delete", 128, 1, true, true);
    if (cursor >= 94 && cursor < 100) c.outline(cursor < 97 ? 197 : 326, 638, 128, 40);
    c.text(24, 720, 21, n < 8 ? "Enter at least 8 characters" : "Join and save", 432, 1, true, true);
    if (cursor >= 100) c.outline(24, 688, 432, 48);
    c.hints(cursor >= 100 ? (n >= 8 ? "Join" : nullptr) : cursor >= 97 ? "Delete" : "Add", "Cancel", "Left", "Right");
  }
  void list(Canvas& c) const {
    char line[64];
    snprintf(line, sizeof(line), "Saved  %d", count);
    c.text(24, 187, 24, "Nearby", 108, 1, !savedTab);
    c.text(157, 187, 24, line, 136, 1, savedTab);
    c.text(305, 185, 18, "Side keys", 150, 1, false, true);
    c.box(savedTab ? 157 : 24, 201, 108, 4);
    constexpr int Page = 6;
    const int first = row / Page * Page;
    for (int i = first; i < first + Page && i <= size(); ++i) {
      int y = 219 + (i - first) * 66;
      if (i == size()) {
        c.text(40, y + 40, 23, "Scan again", 392, 1, true);
      } else {
        auto* name = savedTab ? saved[i] : nearby.rows[i].ssid;
        int at = nearby.find(name);
        bool nearbySecure = at >= 0 && nearby.rows[at].kind == WifiSurvey::Personal;
        auto* status = savedTab ? (nearbySecure ? "In range" : "Out of range")
                       : nearby.rows[i].known ? "Saved"
                       : nearbySecure ? "Password" : "Unsupported";
        c.text(38, y + 40, 22, name, 237, 1, i == row);
        c.text(277, y + 39, 18, status, 126, 1, false, true);
        if (at >= 0) {
          int bars = nearby.rows[at].signal > -58 ? 4 : nearby.rows[at].signal > -69 ? 3
                     : nearby.rows[at].signal > -80 ? 2 : 1;
          for (int b = 0; b < 4; ++b) {
            int height = b < bars ? 6 + b * 5 : 2;
            c.box(409 + b * 8, y + 40 - height, 5, height);
          }
        }
      }
      if (i == row) c.outline(24, y, 432, 62);
    }
    if (!size()) c.text(32, 339, 22, savedTab ? "No saved networks. Use the side keys to see nearby Wi-Fi."
                                        : "No networks found. Check your 2.4 GHz router or hotspot.", 403, 3);
    snprintf(line, sizeof(line), "%d / %d", row / Page + 1, size() / Page + 1);
    c.rule(626);
    c.text(24, 666, 20, savedTab ? "Auto-join in order" : "2.4 GHz networks", 285, 1, true);
    c.text(339, 666, 19, line, 115, 1, false, true);
    c.text(24, 701, 19, note ? note : savedTab ? "Select a network to use it first or forget it."
                                             : "Folio joins saved networks during sync.", 432, 2);
    c.hints(row == size() ? "Scan" : "Select", "Back");
  }
  void paint(Canvas& c) const {
    pageTitle(c, "Wi-Fi");
    if (view == List) return list(c);
    if (view == Typing) return keyboard(c);
    if (view == Scanning || view == Joining) {
      c.text(24, 255, 27, cancel ? "Stopping…" : view == Scanning ? "Looking for networks…" : "Joining Wi-Fi…", 432, 2, true);
      if (view == Joining) c.text(24, 347, 23, input.ssid, 432, 3);
      c.hints(nullptr, cancel ? nullptr : "Cancel", nullptr, nullptr);
      return;
    }
    c.text(24, 215, 27, input.ssid, 432, 3, true);
    if (view == Result) {
      c.text(24, 353, 24, note, 432, 7);
      c.hints("Done", "Back", nullptr, nullptr);
    } else if (view == Forget) {
      c.text(24, 353, 25, "Forget this network?", 432, 2, true);
      c.text(24, 442, 22, count == 1 ? "This removes the last Wi-Fi password and Daily Brief key. Your Relay link stays."
                                       : "Other networks and your Relay link stay saved.", 432, 4);
      c.hints("Forget", "Cancel", nullptr, nullptr);
    } else {
      if (known()) {
        c.text(24, 325, 21, index(input.ssid) == 0 ? "Saved   /   First choice" : "Saved");
        c.item(364, "Join and use first", choice == 0);
        c.item(447, "Change password", choice == 1);
        c.item(530, "Forget network", choice == 2);
        c.text(24, 657, 20, "Folio turns Wi-Fi off after each check.", 432, 2);
        c.hints("Select", "Back");
      } else {
        c.item(358, "Enter password", true);
        c.text(24, 490, 22, "Folio tests the connection before saving it. Your other networks stay saved.", 432, 4);
        c.text(24, 631, 20, "Prefer typing on a phone? Use Menu → Sync phone, then Wi-Fi & clock in Folio.", 432, 3);
        c.hints("Select", "Back", nullptr, nullptr);
      }
    }
  }
};
}  // namespace core
