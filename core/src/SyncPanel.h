#pragma once
#include "Activation.h"
#include "BookShelf.h"
#include "BookSync.h"
#include "Chrome.h"
#include "CompanionQr.generated.h"
#include "Controls.h"
#include "PairWindow.h"
#include "PhoneNotice.h"
#include "RelayLink.h"
#include "RelayCatalogue.h"
#include "ReadingState.h"
#include "Updates.h"
#include "WifiPanel.h"
#include <cstdlib>

namespace core {
class Inbox;
struct SyncPanel {
  static constexpr const char* WifiHelp = "Use Menu > Wi-Fi, phone or web.";
  BookJobs downloads;
  Library* books = nullptr;
  Inbox* articles = nullptr;
  ReadingState reading;
  bool editable = false, transferring = false, reconnecting = false;
  bool collect = false, downloadsVisible = false;
  bool relayCard = false, relayReady = false;
  bool relayStored = false, relayPaused = false, relayOwnWifi = false;
  bool relayBusy = false, relayCanSkip = false, relaySuspended = false;
  BookSettings bookSync;
  BookMode bookChoice = BookMode::Unknown;
  bool sharingTitles = false, showCatalogue = false;
  bool deliveryOnly = false;
  RelayCatalogue catalogue;
  char chosenBook[33]{};
  char backupPath[192]{}, backupTitle[192]{};
  unsigned backupBytes = 0;
  struct BackupStatus {
    static constexpr unsigned Max = 4;
    unsigned count = 0, bytes = 0;
    bool checking = false;
    const char* paused = nullptr;
    char titles[Max][192]{};
    static constexpr unsigned cost(unsigned bytes) {
      return 1060u + bytes + 28u * ((bytes + 16383u) / 16384u);
    }
  } backups;
  bool relayBook = false, relayArticle = false, relayArticleArchived = false;
  // This screen borrows the foreground Bluetooth session, but returns to Relay.
  bool relaySetup = false, relayWifiSetup = false;
  WifiPanel wifi;
  Activation activation;
  RelayReview relayReview;
  char relayChecked[24]{};
  const char* relayResult = nullptr;
  bool relayEnabled() const { return relayReady && !relayPaused; }
  bool hasRelay() const { return relayStored || relayCard; }
  const char* relayState() const {
    if (!relayCard && !relayStored) return "Set up";
    if (relayPaused) return "Paused";
    if (!relayReady) return "Check setup";
    if (!relayOwnWifi && !linked) return "Needs Wi-Fi";
    if (relayBusy) return "Checking";
    if (relaySuspended) return "Suspended";
    return plan.automatic ? "On wake" : "Manual";
  }
  using Phase = PairWindow::Phase;
  Phase phase = Phase::Waiting;
  enum class Action {
    None,
    Pair,
    Pull,
    ForgetPhones,
    SetOff,
    SetWake,
    Pocket,
    Stop,
    Retry,
    SignIn,
    SignInApprove,
    SignInCancel,
    RelayApprove,
    RelayDecline,
    RelayNow,
    RelayNext,
    SetBookSync,
    ShareTitles,
    StopTitles,
    BackupBook,
    QueueBook,
    CancelCheck,
    DropBackup,
    ClearBackups,
    BrowseRelay,
    ChooseRelay,
    ToggleArticles,
    TogglePlaces,
    SyncReading,
    RelayPause,
    RelayForget
  };
  bool visible = false, pairing = false, confirm = false, linked = false;
  bool pairAfterFetch = false, recovering = false;
  PhoneNotice notice;
  bool receiving = false;
  bool remembered = false, nearby = false;

  bool updates = false, countsView = false, fromSync = false;
  uint8_t mask = 0;
  UpdatePlan plan{};
  PhoneCounts counts{};
  char last[32]{}, expiry[12]{}, observed[16]{}, nextCheck[12]{};
  const char* modeName() const { return plan.active() ? "Pocket" : plan.automatic ? "On wake" : "Off"; }
  void openUpdates(bool from = false, bool notifications = false) {
    updates = visible = true;
    countsView = notifications;
    fromSync = from;
    row = plan.active() ? 2 : plan.automatic ? 1 : 0;
    message = plan.active()    ? "Choose End Pocket to restore your previous mode."
              : relayEnabled() ? "Relay checks use Wi-Fi. See Reading tools."
              : !nearby        ? "Choose phone content in the Android app."
                               : "Only approved items sync from Android.";
  }
  int row = 0;
  Action action = Action::None;
  const char* message = "Open Folio on your Android phone.";
  char code[8]{}, match[5]{};

  void startRelaySetup(bool wifi = false) {
    relayWifiSetup = wifi;
    relaySetup = visible = true;
    updates = countsView = confirm = false;
    row = 0;
    relayResult = nullptr;
    if (!pairing) {
      notice = {};
      action = Action::Pair;
    }
  }
  bool returnFromRelaySetup() {
    if (!relaySetup || pairing || pairAfterFetch || action != Action::None) return false;
    visible = relaySetup = false;
    if (relayWifiSetup) {
      relayWifiSetup = false;
      relayResult =
          linked ? "Wi-Fi saved. Choose Sign in to Folio." : "Wi-Fi setup closed. No changes to your link.";
      return true;
    }
    relayResult = !hasRelay()              ? "No link saved. Choose Bluetooth to try again."
                  : relayPaused            ? "Linked. Resume Relay to collect items."
                  : linked || relayOwnWifi ? "Linked. Choose Check now to collect an item."
                                           : "Linked. Save Wi-Fi before checking.";
    return true;
  }
  void openWifi(bool menu) {
    visible = true;
    row = 2;
    if (pairing || pairAfterFetch || transferring) {
      message = "Finish the transfer or disconnect to use Wi-Fi.";
      return;
    }
    notice = {};
    wifi.open(menu);
  }
  void key(Key k) {
    if (wifi.view == WifiPanel::Phone) {
      if (k == Key::Back) {
        pairAfterFetch = false;
        if (pairing) action = Action::Stop;
        else wifi.view = WifiPanel::Detail;
      } else if (k == Key::Open && pairing && phase == Phase::Failed) action = Action::Retry;
      return;
    }
    if (wifi.showing()) {
      if (wifi.view == WifiPanel::Result && pairing) {
        if (k != Key::Back && k != Key::Open) return;
        action = Action::Stop;
      }
      wifi.key(k);
      if (wifi.view == WifiPanel::Phone) action = Action::Pair;
      if (!wifi.showing() && wifi.fromMenu) visible = false;
      return;
    }
    if (relayReview.pending) {
      if (k == Key::Back) action = Action::RelayDecline;
      else if (k == Key::Open && relayReview.displayed) action = Action::RelayApprove;
      return;
    }
    if (relaySetup) {
      if (k == Key::Back || (k == Key::Open && (relayWifiSetup ? linked : relayStored))) {
        pairAfterFetch = false;
        action = pairing ? Action::Stop : Action::None;
      } else if (k == Key::Open && pairing && phase == Phase::Failed) {
        action = Action::Retry;
      }
      return;
    }
    if (!updates && transferring) {
      if (k == Key::Back) visible = false;
      return;
    }
    if (updates) {
      if (k == Key::Back || (countsView && k == Key::Open)) {
        updates = countsView = false;
        visible = fromSync;
        row = 0;
        message = "Open Folio on your Android phone.";
      } else if (!countsView) {
        if (k == Key::Open) action = row == 0 ? Action::SetOff : row == 1 ? Action::SetWake : Action::Pocket;
        else row = move(row, 3, k);
      }
      return;
    }
    if (pairAfterFetch) {
      if (k != Key::Back) return;
      pairAfterFetch = false;
      message = "Checking for a new brief...";
      return;
    }
    if (pairing) {
      if (phase == Phase::Ready) {
        if (k == Key::Back) visible = false;
        else if (k == Key::Open) action = Action::Stop;
      } else if (k == Key::Back) action = Action::Stop;
      else if (k == Key::Open && phase != Phase::Restarting && phase != Phase::Ready) action = Action::Retry;
    } else if (confirm) {
      if (k == Key::Open) action = Action::ForgetPhones;
      confirm = false;
    } else if (k == Key::Back) {
      visible = false;
    } else if (k != Key::Open) {
      row = move(row, 5, k);
    } else if (row == 2) {
      openWifi(false);
    } else if (row == 3) {
      confirm = true;
    } else if (row == 4) {
      openUpdates(true);
    } else {
      action = row == 0 ? Action::Pair : Action::Pull;
    }
  }
  static void mark(Canvas& c, int x, int y, int k, bool problem) {
    const int r = 14 * k;
    for (int a = -r; a <= r; ++a)
      for (int b = -r; b <= r; ++b)
        if (a * a + b * b <= r * r) c.pixel(x + a, y + b);
    if (problem) {
      c.box(x - k, y - 8 * k, 3 * k, 10 * k, true);
      c.box(x - k, y + 5 * k, 3 * k, 3 * k, true);
    } else {
      for (int i = -8 * k; i <= 8 * k; ++i) c.box(x + i, y + 3 * k - std::abs(i + 3 * k), 1, 4 * k, true);
    }
  }
  void paintResult(Canvas& c, const PhoneNotice& result, const char* next) const {
    mark(c, 240, 242, 4, result.problem);
    c.text(24, 367, 34, result.title, 432, 2, true, true);
    c.text(32, 448, 24, result.detail, 416, 3, false, true);
    c.rule(551);
    c.text(36, 603, 21, next, 408, 3, false, true);
  }
  void paintRelaySetup(Canvas& c) const {
    pageTitle(c, relayWifiSetup ? "Save Wi-Fi" : "Link Folio Relay");
    const bool compare = phase == Phase::Compare;
    const bool ready = phase == Phase::Ready;
    const bool failed = phase == Phase::Failed;
    if (relayWifiSetup && linked) {
      c.text(24, 215, 28, "Wi-Fi saved", 432, 1, true);
      c.text(24, 300, 22, "Return to Relay and choose Sign in to Folio to get your code.", 432, 4);
      c.hints("Done", "Back", nullptr, nullptr);
      return;
    }
    if (relayWifiSetup && !compare && phase != Phase::Verify) {
      c.text(24, 206, 25,
             failed  ? "Pairing paused"
             : ready ? "Bluetooth connected"
                     : "Connect over Bluetooth",
             432, 1, true);
      c.text(24, 270, 22, "Save a 2.4 GHz network here or go back to Menu > Wi-Fi to enter it on the Classic.", 432, 3);
      c.rule(355);
      c.text(24, 402, 23, "Folio for Android", 432, 1, true);
      c.text(24, 445, 21, "Open Reader → Wi-Fi & clock.", 432, 2);
      c.text(24, 530, 23, "Chrome on a computer", 432, 1, true);
      c.text(24, 573, 21,
             "In Devices → Nearby transfers and Wi-Fi setup, connect this computer and open Reader Wi-Fi.",
             432, 4);
      c.hints(failed ? "Retry" : nullptr, "Cancel", nullptr, nullptr);
      return;
    }
    if (relayStored && !relayWifiSetup) {
      c.text(24, 215, 28, "Relay linked", 432, 1, true);
      c.text(24, 300, 22,
             "Finishing Bluetooth setup. You can check for deliveries over "
             "Wi-Fi next.",
             432, 4);
      c.hints("Continue", "Back", nullptr, nullptr);
      return;
    }
    if (compare || phase == Phase::Verify) {
      c.text(24, 210, 25, compare ? "Check both screens" : "Bluetooth pairing", 432, 1, true);
      c.text(24, 292, 23,
             compare ? "Confirm on your computer or phone only if these four "
                       "digits match."
                     : "Enter these six digits in the Bluetooth pairing prompt.",
             432, 4);
      c.text(24, 472, 64, compare ? match : code, 432, 1, true, true);
    } else if (ready) {
      c.text(24, 205, 25,
             notice.problem                                     ? "Setup incomplete"
             : notice.title && !notice.saved && !notice.network ? "Link still needed"
                                                                : "Bluetooth connected",
             432, 1, true);
      c.text(24, 265, 22, "Send the link from your Relay library.", 432, 2);
      c.rule(332);
      c.text(24, 380, 22, "Computer", 432, 1, true);
      c.text(24, 420, 21, "Choose Link Classic to Relay, then Send Relay link.", 432, 3);
      c.text(24, 535, 22, "Android", 432, 1, true);
      c.text(24, 574, 21,
             "In Reader → Folio Relay, choose relay.json and tap Send setup to "
             "Classic.",
             432, 3);
    } else {
      c.text(24, 210, 25,
             pairAfterFetch               ? "Finishing a Wi-Fi check"
             : failed                     ? "Pairing paused"
             : phase == Phase::Restarting ? "Reconnecting…"
             : phase == Phase::Connecting ? "Connecting…"
                                          : "Connect with Bluetooth",
             432, 2, true);
      c.text(24, 318, 23,
             "Open your Folio Relay library on your computer or phone. Connect "
             "to Folio Classic.",
             432, 4);
      c.rule(462);
      c.text(24, 524, 21,
             "Keep this screen open while you send the link. You’ll check the "
             "server address here.",
             432, 4);
    }
    c.text(24, 696, 19, ready ? "Check the address before you approve." : "Relay needs a one-time setup.",
           432, 2);
    c.hints(failed ? "Retry" : nullptr, "Cancel", nullptr, nullptr);
  }
  void paint(Canvas& c) const {
    if (wifi.view == WifiPanel::Phone) {
      if (!pairing || phase == Phase::Waiting || phase == Phase::Ready) {
        pageTitle(c, "Use phone");
        c.text(24, 206, 27, wifi.input.ssid, 432, 3, true);
        c.text(24, 337, 25, pairing && phase == Phase::Ready ? "Phone connected" : "Open Folio on Android", 432, 2, true);
        c.text(24, 414, 22, pairing && phase == Phase::Ready
                 ? "In Wi-Fi & clock, check the name and type the password or import a Wi-Fi QR image."
                 : "Choose Reader, then Connect or Reconnect. Keep this screen open.", 432, 5);
        c.rule(567);
        c.text(24, 617, 20, "The Classic will test this network before saving it. Your other networks stay saved.", 432, 4);
        c.hints(nullptr, "Cancel", nullptr, nullptr);
        return;
      }
      // The existing passkey and comparison screens take priority.
    } else if (wifi.showing()) return wifi.paint(c);
    if (relayReview.pending) {
      pageTitle(c, "Link Folio Relay?");
      c.text(24, 197, 22, "Check this server matches Folio.", 432, 2, true);
      // DNS names are ASCII and at most 253 characters. Keep even the
      // longest one visible so a truncated suffix cannot hide a different host.
      const auto length = strlen(relayReview.host);
      const bool small = length > 90;
      c.text(24, 256, small ? 15 : length > 40 ? 22 : 28, relayReview.host, 432, small ? 12 : 7);
      if (length <= 40)
        c.text(24, 397, 20,
               relayPaused ? "Relay will stay paused until you resume it."
               : linked    ? "Uses Wi-Fi already saved on this reader."
                           : WifiHelp,
               432, 3);
      c.rule(506);
      c.text(24, 552, 21,
             relayCard || relayStored ? "This replaces your Relay link and stores a new library key "
                                        "on this reader."
                                      : "Save the library key here to collect books and articles "
                                        "over Wi-Fi.",
             432, 4);
      c.text(24, 699, 19, "Select to link within 45 seconds.", 432, 1, true);
      c.hints("Link", "Decline", nullptr, nullptr);
      return;
    }
    if (relaySetup) return paintRelaySetup(c);
    if (updates) {
      pageTitle(c, countsView ? "Phone activity" : "Updates");
      char line[100];
      if (countsView) {
        if (!counts.at)
          c.text(24, 223, 23, "No recent snapshot. Check phone access and automatic updates.", 432, 4);
        else {
          snprintf(line, sizeof(line), "Android   /   %s", observed);
          c.text(24, 204, 21, line, 432, 1, true);
          if (!counts.size) c.text(24, 300, 25, "Nothing waiting.", 432);
          for (int i = 0; i < counts.size; i++) {
            c.text(24, 288 + i * 94, 24, counts.names[i], 340, 2, true);
            snprintf(line, sizeof(line), "%u", unsigned(counts.count[i]));
            c.text(386, 288 + i * 94, 26, line, 68, 1, true, true);
            c.rule(327 + i * 94);
          }
        }
        c.text(24, 648, 19, "Selected apps only. Counts clear after one hour.", 432, 3);
        c.hints("Close", "Back", nullptr, nullptr);
        return;
      }
      snprintf(line, sizeof(line), "%s%s%s", modeName(), plan.active() ? " until " : "",
               plan.active() ? expiry : "");
      c.text(24, 198, 26, line, 435, 1, true);
      snprintf(line, sizeof(line), "Last save   %s", last[0] ? last : "No updates yet");
      c.text(24, 236, 19, line, 435);
      c.item(268, "Off", row == 0);
      c.item(344, "On wake", row == 1);
      c.item(420, plan.active() ? "End Pocket" : "Pocket for 4 hours", row == 2);
      const char* help = row == 0        ? "Stop automatic Wi-Fi and Bluetooth. Keep "
                                           "your pairing and saved pages."
                         : row == 1      ? "Check for updates when you wake your Classic. "
                                           "No checks in sleep."
                         : plan.active() ? "Return to your previous setting."
                                         : "Every 30 minutes, even asleep. Stops at 20% "
                                           "battery or after two misses.";
      c.text(24, 545, 21, help, 432, 3);
      if (plan.active() && nextCheck[0]) {
        snprintf(line, sizeof(line), "Next check   %s", nextCheck);
        c.text(24, 638, 18, line, 432);
      }
      c.text(24, 681, 19, message, 432, 2, true);
      c.hints("Select", "Back");
      return;
    }
    const auto result = notice.forReader(c.modern);
    pageTitle(c, pairing ? (c.modern || remembered ? "Sync phone" : "Pair phone") : "Sync");
    if (transferring) {
      char line[72]{};
      if (reconnecting) {
        paintResult(c, result, "Reconnecting to your phone…");
      } else {
        snprintf(line, sizeof(line), "%u%%",
                 downloads.busy() ? unsigned(100ull * downloads.progress / downloads.active.bytes) : 0u);
        c.text(24, 238, 28, "Downloading over Wi-Fi", 432, 2, true, true);
        if (downloads.busy()) c.text(24, 334, 23, downloads.active.title, 432, 2, false, true);
        c.text(24, 440, 34, line, 432, 1, true, true);
        c.text(24, 556, 20, "Keep your phone nearby to reconnect.", 432, 2, false, true);
      }
      c.hints(nullptr, "Done", nullptr, nullptr);
      return;
    }
    if (pairing) {
      const bool waiting = phase == Phase::Waiting, restarting = phase == Phase::Restarting;
      const bool connecting = phase == Phase::Connecting, failed = phase == Phase::Failed;
      const bool verifying = phase == Phase::Verify, comparing = phase == Phase::Compare;
      if (receiving) {
        c.text(24, 268, 34, "Receiving…", 432, 1, true, true);
        c.text(36, 362, 24, "Keep your phone nearby until Folio confirms the save.", 408, 4, false, true);
        c.rule(551);
        c.text(36, 604, 21, "Check your phone for progress.", 408, 2, false, true);
        if (phase == Phase::Ready) c.hints("Disconnect", "Done", nullptr, nullptr);
        else c.hints(nullptr, "Cancel", nullptr, nullptr);
        return;
      }
      if (phase == Phase::Ready && notice.title) {
        paintResult(c, result,
                    notice.problem        ? "If it keeps failing, disconnect and try again."
                    : notice.saved == 'G' ? "Choose Disconnect to let Relay use Wi-Fi."
                    : notice.network      ? "The password stays on your Classic."
                                          : "Done keeps your phone connected.");
        c.text(24, 709, 19, "Closes after 3 minutes of inactivity.");
        c.hints("Disconnect", "Done", nullptr, nullptr);
        return;
      }
      if (waiting && recovering) {
        paintResult(
            c, {"Pairing interrupted", "Tap Connect again on your phone. Folio is ready to retry.", true},
            "If this repeats, forget Folio Classic in Android Bluetooth "
            "settings if listed, then reconnect.");
        c.hints("New QR", "End", nullptr, nullptr);
        return;
      }
      const char* label = restarting              ? "Reconnecting"
                          : connecting            ? "2 / 3    Waiting for Android"
                          : failed                ? "2 / 3    Pairing paused"
                          : waiting && remembered ? "Manual sync"
                          : waiting               ? "1 / 3    Find your reader"
                          : verifying             ? "2 / 3    Android pairing"
                          : comparing             ? "3 / 3    Check both screens"
                                                  : "Phone connected";
      c.text(24, 210, 25, label, 432, 1, true);
      if (waiting && remembered) {
        c.text(24, 277, 26, "Phone paired", 432, 1, true);
        c.text(24, 331, 22, "Open Reader in Folio to connect.", 432, 3);
        constexpr int scale = 4, size = QrSize * scale;
        for (int y = 0; y < QrSize; y++)
          for (int x = 0; x < QrSize; x++)
            if (QrRows[y] & (1ULL << x))
              c.box(240 - size / 2 + x * scale, 531 - size / 2 + y * scale, scale, scale);
        c.text(24, 651, 20, "Scan to get the Android app.", 432, 1, false, true);
      } else if (waiting) {
        constexpr int scale = 6, size = QrSize * scale;
        for (int y = 0; y < QrSize; y++)
          for (int x = 0; x < QrSize; x++)
            if (QrRows[y] & (1ULL << x))
              c.box(240 - size / 2 + x * scale, 371 - size / 2 + y * scale, scale, scale);
        c.text(24, 547, 24, "Scan to open Folio on Android", 432, 1, true, true);
        c.text(24, 590, 21, "Tap Connect, then choose Folio Classic.", 432, 1, false, true);
        c.text(24, 638, 19, message, 432, 2, false, true);
      } else if (connecting || failed) {
        c.text(24, 291, 25, failed ? "Android hasn’t verified this connection." : "Checking your phone…", 432,
               4, true);
        c.text(24, 462, 22,
               "If there’s no prompt, tap Request Android pairing in the Folio "
               "app.",
               432, 4);
        c.text(24, 610, 20, "Press Retry to start a fresh connection.", 432, 2);
      } else if (!restarting && phase != Phase::Ready) {
        c.text(24, 266, 23,
               comparing ? "Does your phone show these four digits under Phone check?"
                         : "Check Android notifications for the pairing request. "
                           "Enter these six digits.",
               432, 4);
        c.text(24, 453, 65, comparing ? match : code, 432, 1, true, true);
        c.text(24, 505, 21, comparing ? "PHONE CHECK" : "ANDROID PAIRING CODE", 432, 1, true, true);
        c.rule(535);
        c.text(24, 585, 21, comparing ? "Confirm only if the numbers match." : message, 432, 3);
      } else {
        c.text(24, 288, 27, message, 432, 4, true);
        if (!restarting)
          c.text(24, 451, 23,
                 "Keep this screen open while you send a brief, story, photo "
                 "or app from your phone.",
                 432, 4);
      }
      c.text(24, 709, 19, "Closes after 3 minutes of inactivity.");
      if (phase == Phase::Ready) c.hints("Disconnect", "Done", nullptr, nullptr);
      else c.hints(restarting ? nullptr : "Retry", "End", nullptr, nullptr);
      return;
    }
    const char* state = remembered ? (linked ? "Phone paired  /  Wi-Fi saved" : "Phone paired")
                                   : (linked ? "Wi-Fi saved" : "Pair a phone");
    c.text(24, 185, 21, state, 432, 1, true);
    c.text(24, 224, 19, message, 432, 2);
    c.item(267, remembered ? "Connect phone" : "Pair phone", row == 0);
    c.item(340, "Refresh Wi-Fi now", row == 1);
    c.item(413, "Wi-Fi networks", row == 2);
    c.item(486, "Forget Bluetooth phones", row == 3);
    char title[48];
    snprintf(title, sizeof(title), "Updates   /   %s", modeName());
    c.item(559, title, row == 4);
    if (pairAfterFetch) {
      c.hints(nullptr, "Cancel", nullptr, nullptr);
    } else if (confirm) {
      c.text(24, 658, 21,
             "Forget all phones? Also forget Folio in Android Bluetooth settings.",
             432, 3, true);
      c.hints("Forget", "Cancel", nullptr, nullptr);
    } else if (notice.title) {
      mark(c, 43, 654, 1, notice.problem);
      c.text(73, 662, 22, result.title, 379, 1, true);
      c.text(73, 693, 19, result.detail, 379, 2);
      c.hints("Select", "Back");
    } else {
      c.text(24, 658, 19,
             plan.mode() == 'O' ? "Automatic updates are off. Manual sync still works."
             : nearby           ? "Leave automatic sync on. Wake your Classic nearby to sync."
             : linked           ? "Checks saved Wi-Fi on wake."
                                : "Pair to choose what syncs from Android.",
             432, 3);
      c.hints("Select", "Back");
    }
  }
};
}  // namespace core
