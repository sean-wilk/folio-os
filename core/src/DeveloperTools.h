#pragma once
#include "Chrome.h"
#include "GameLog.h"

namespace core {
class DeveloperTools {
  bool visible = false, confirm = false;
  const char* message = nullptr;
 public:
  GameLog log;
  bool active() const { return visible; }
  void open() {
    visible = true;
    confirm = false;
    message = nullptr;
  }
  void key(Key k) {
    message = nullptr;
    if (confirm) {
      if (k == Key::Open) {
        message = log.clear() ? "Cleared. Recording is off." : "Couldn’t clear. Check the card.";
        confirm = false;
      } else if (k == Key::Back) confirm = false;
    } else if (k == Key::Back) visible = false;
    else if (k == Key::Open && !log.damaged()) {
      if (!log.toggle()) message = "Couldn’t change. Check the card.";
    } else if (k == Key::Right && (log.count() || log.damaged())) confirm = true;
  }
  void paint(Canvas& c) const {
    pageTitle(c, "Developer tools");
    if (confirm) {
      c.text(24, 210, 28, "Clear game timings?", 432, 1, true);
      c.text(24, 282, 24, "This removes the log from this card and turns recording off. Your saved games stay on the card.", 432, 6);
      c.hints("Clear", "Cancel", nullptr, nullptr);
      return;
    }
    const bool on = log.enabled();
    c.text(24, 196, 28, "Game timings", 330, 1, true);
    c.text(356, 196, 26, on ? "On" : "Off", 100, 1, true, true);
    c.text(24, 248, 22, "Keep the last 512 arcade presses on this card, including button, game and response time.", 432, 4);
    c.rule(352);
    if (log.damaged()) {
      c.text(24, 405, 24, "Can’t read this log", 432, 1, true);
      c.text(24, 452, 22, "Check the card or clear the log to start again.", 432, 3);
    } else {
      char line[96];
      snprintf(line, sizeof(line), "%u %s recorded", log.count(), log.count() == 1 ? "press" : "presses");
      c.text(24, 406, 25, line, 432, 1, true);
      if (const auto* f = log.get(log.count() - 1)) {
        snprintf(line, sizeof(line), "%s    ·    Last %llu ms", arcade::controls[f->title].name,
                 (unsigned long long)f->wait + f->draw + f->panel);
        c.text(24, 451, 22, line, 432, 2);
      } else c.text(24, 449, 22, "Play Cold Orbit, Breakwater or Starboard. Exit or sleep to save.", 432, 3);
    }
    c.rule(525);
    c.text(24, 576, 23, "USB access", 432, 1, true);
    c.text(24, 618, 21, on ? "Any connected computer can read the log. Turn off to stop recording and block access to saved timings."
                            : "Turn on to record and let a connected computer read this log. The log stays off Relay.", 432, 4);
    if (message || log.saveFailed())
      c.text(24, 724, 20, message ? message : "Log not saved. Check the card.", 432, 1, true);
    c.hints(log.damaged() ? nullptr : on ? "Turn off" : "Turn on", "Settings", nullptr,
            log.count() || log.damaged() ? "Clear" : nullptr);
  }
};
}  // namespace core
