#pragma once
#include "Chrome.h"
#include "Picture.h"
#include "Controls.h"
#include "Records.h"
#include "SleepArt.generated.h"

namespace core {
struct SleepArt {
  enum : uint8_t { Rotate, Waves, Clouds, Vista, Minimal, Photo, Count };
  struct Settings {
    uint8_t choice = Rotate, next = 0, motion = 0;
  } saved, edit;
  folio::Record<Settings> file;
  bool visible = false, failed = false;

  void begin() {
    if (!file.load("sleep", 1, saved) || saved.choice >= Count || saved.next >= 3 || saved.motion > 1)
      saved = {};
  }
  bool setCover(JsonString pixels) {
    if (!Picture::save(pixels)) return false;
    Settings style = saved;
    style.choice = Photo;
    style.motion = 0;
    if (!file.save(style)) return false;
    saved = style;
    return true;
  }
  bool available = false;
  void open() {
    available = CardSnapshot::recover(Picture::cover) && Storage.exists(Picture::cover);
    edit = saved;
    if (edit.choice == Photo && !available) edit.choice = Minimal;
    visible = true;
    failed = false;
  }
  void key(Key k) {
    failed = false;
    if (k == Key::Back)
      visible = false;
    else if (k == Key::Open) {
      if (!file.save(edit))
        failed = true;
      else {
        saved = edit;
        visible = false;
      }
    } else if (horizontal(k))
      edit.choice = move(edit.choice, available ? Count : Photo, k);
    else if (edit.choice < Minimal && (k == Key::Up || k == Key::Down))
      edit.motion ^= 1;
  }
  static void print(Canvas& c, Settings style, int frame, int scale = 2) {
    const auto scene = style.choice == Rotate ? style.next : style.choice - 1;
    const auto* bits = Prints[3 * scene + frame];
    const int x0 = scale == 1 ? 120 : 0, y0 = scale == 1 ? 172 : 0;
    for (int y = 0; y < 400; y++)
      for (int x = 0; x < 240; x++)
        if (bits[y * 30 + x / 8] & (128 >> (x % 8))) c.box(x0 + x * scale, y0 + y * scale, scale, scale);
  }
  void finish(Canvas& c) {
    if (saved.choice == Photo) {
      if (!Picture::show(c, false)) drawMark(c, 192, 352, 4);
      return;
    }
    print(c, saved, 2);
    if (saved.choice == Rotate) {
      Settings next = saved;
      next.next = (next.next + 1) % 3;
      if (file.save(next)) saved = next;
    }
  }
  void paint(Canvas& c) const {
    static constexpr const char* names[] = {"Rotate", "Waves", "Clouds", "Vista", "Folio logo", "My picture"};
    pageTitle(c, "Sleep screen");
    c.box(118, 170, 244, 404);
    c.box(120, 172, 240, 400, true);
    if (edit.choice == Minimal) {
      drawMark(c, 216, 310, 2);
      c.text(120, 410, 35, "Folio", 240, 1, true, true);
    } else if (edit.choice == Photo) {
      if (!Picture::show(c, true)) c.text(128, 360, 19, "Picture unavailable", 224, 1, false, true);
    } else
      print(c, edit, 2, 1);
    c.text(24, 619, 26, names[edit.choice], 432, 1, true, true);
    if (edit.choice < Minimal) {
      c.text(24, 662, 21,
             edit.motion ? "Motion on    /    Two extra frames" : "Motion off    /    Still image", 432, 1,
             false, true);
    }
    c.text(24, 708, 20,
           failed                   ? "Save failed. Check the card."
           : edit.choice == Photo   ? "Choose a picture from Reading > Inbox"
           : edit.choice == Minimal ? "Classic sleep screen"
                                    : "Side buttons toggle motion",
           432, 1, false, true);
    c.hints("Save", "Cancel");
  }
};
}  // namespace core
