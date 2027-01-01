#pragma once
#include "Chrome.h"
#include "BookSync.h"

namespace core {
// The Wi-Fi task never draws on the panel. Only these public values are
// copied to the foreground after publication, never a link or poll secret.
struct ActivationCode {
  static constexpr int Max = 57;  // QR version 10
  char manual[11]{};
  int side = 0;
  uint64_t rows[Max]{};
  bool render(Canvas& c) const {
    if (side < 21 || side > Max) return false;
    // Include an unmarked four-module border on every edge.
    const int unit = 328 / (side + 8);
    const int left = (480 - unit * side) / 2, top = 370 - unit * side / 2;
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x)
        if (rows[y] & (uint64_t{1} << x)) c.box(left + unit * x, top + unit * y, unit, unit);
    return true;
  }
};

struct Activation {
  static constexpr const char* Origin = "https://library.getfolio.org";
  static constexpr const char* Host = Origin + 8;
  static constexpr uint32_t Lifetime = 300000;
  enum Phase { Off, Joining, Scan, Review, Closing, Error, Linked };
  Phase phase = Off;
  BookMode books = BookMode::Unknown;
  ActivationCode code;
  char comparison[7]{};
  const char* message = nullptr;
  uint32_t since = 0, painted = 0;
  bool displayed = false;

  void show(Phase next, const char* detail = nullptr) {
    *this = {};
    phase = next;
    message = detail;
  }
  void review(const char* digits, uint32_t start) {
    show(Review);
    memcpy(comparison, digits, sizeof(comparison));
    since = start;
  }
  void shown(uint32_t now) {
    if (phase == Review && !displayed) {
      painted = now;
      displayed = true;
    }
  }
  // An OK queued during the previous screen or the e-ink refresh cannot
  // approve a link. The time limit is checked again at the actual commit.
  bool accepts(uint32_t pressed) const {
    return phase == Review && displayed && int32_t(pressed - painted) > 0 && pressed - since < Lifetime;
  }
  void paint(Canvas& c, bool replacing, bool paused) const {
    pageTitle(c, "Sign in to Folio");
    if (phase == Scan) {
      const bool qr = code.render(c);
      c.text(24, 191, 23, qr ? "Scan with your phone" : "Sign in on a phone or computer", 432, 1, true, true);
      c.text(24, qr ? 552 : 290, 20, qr ? "Or enter this code at" : "Enter this code at", 432, 1, false,
             true);
      c.text(24, qr ? 585 : 333, 25, "library.getfolio.org/link", 432, 1, true, true);
      char line[12];
      snprintf(line, sizeof(line), "%.5s-%.5s", code.manual, code.manual + 5);
      c.text(24, qr ? 649 : 437, 40, line, 432, 1, true, true);
      c.text(24, 703, 20, "Valid for 5 minutes. Keep this screen open.", 432, 2, false, true);
      c.hints(nullptr, "Cancel", nullptr, nullptr);
    } else if (phase == Review) {
      c.text(24, 217, 28, "Do these codes match?", 432, 1, true, true);
      c.text(24, 277, 24, Host, 432, 1, false, true);
      c.text(24, 390, 66, comparison, 432, 1, true, true);
      c.rule(448);
      c.text(24, 493, 22, replacing ? "Match the code in your library. This replaces the existing link."
                                    : "Only approve if the code matches your own Folio library.", 432, 3, true);
      c.text(24, 609, 21,
             books == BookMode::All ? "All books sends titles and copies of current and future EPUBs to your library."
             : books == BookMode::Selected ? "Selected books shares titles and copies only the EPUBs you choose."
             : books == BookMode::Off ? "Book sync is off. You can still receive deliveries."
                                      : "Your card copies stay here. Review book settings in Folio Relay.",
             432, 4);
      c.hints("Approve", "Decline", nullptr, nullptr);
    } else {
      c.text(24, 240, 30,
             phase == Joining   ? "Connecting to Wi-Fi…"
             : phase == Linked  ? "Classic linked"
             : phase == Closing ? "Finishing…"
                                : "Sign-in stopped",
             432, 2, true);
      c.text(24, 350, 23,
             phase == Joining ? "Get your phone or computer ready. A one-time code will appear here."
             : phase == Linked
                 ? (paused ? "Resume Relay to check for deliveries." : "Choose Check now to collect an item.")
                 : message,
             432, 4);
      if (phase == Error)
        c.text(24, 590, 21, replacing ? "Your previous link is unchanged." : "You can still read offline.",
               432, 3);
      if (phase == Linked && message) c.text(24, 590, 21, message, 432, 3);
      c.hints(phase == Error    ? "Retry"
              : phase == Linked ? "Done"
                                : nullptr,
              phase == Closing   ? nullptr
              : phase == Joining ? "Cancel"
                                 : "Back",
              nullptr, nullptr);
    }
  }
};
}  // namespace core
