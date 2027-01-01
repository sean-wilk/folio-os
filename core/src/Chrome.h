#pragma once
#include "Canvas.h"
#include "Folio.h"
#include "Mark.generated.h"

namespace core {
inline void drawMark(Canvas& c, int x, int y, int scale = 1) {
  for (int row = 0; row < 24; ++row)
    for (int col = 0; col < 24; ++col)
      if (MarkRows[row] & (1u << (23 - col))) c.box(x + col * scale, y + row * scale, scale, scale);
}

struct Timing {
  uint32_t wait = 0, draw = 0, display = 0;
  unsigned count = 0;
};

struct DeviceInfo {
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, battery = -1;
  Timing focus{};
  const char* key = nullptr;
  int pin = -1;
  bool usb = false, bluetooth = false;
  uint32_t utc = 0;
  bool valid() const {
    return year >= 1 && month >= 1 && month <= 12 && day >= 1 && day <= 31 && hour >= 0 && hour < 24 &&
           minute >= 0 && minute < 60;
  }
  int ordinal() const {
    constexpr int offsets[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    if (!valid()) return 0;
    int leap = month > 2 && year % 4 == 0 && (year % 100 || year % 400 == 0);
    return folio::calendarDay(year, offsets[month - 1] + day + leap);
  }
  void date(char* out, size_t n) const {
    constexpr const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    constexpr const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!valid()) {
      out[0] = 0;
      return;
    }
    snprintf(out, n, "%s  %d %s", days[ordinal() % 7], day, months[month - 1]);
  }
  static void bluetoothMark(Canvas& c, int x, int y) {
    c.box(x, y, 3, 25);
    for (int i = 0; i <= 7; i++) {
      c.box(x + i, y + i, 3, 3);
      c.box(x + i, y + 22 - i, 3, 3);
      c.box(x - i, y + 11 + i, 3, 3);
      c.box(x - i, y + 11 - i, 3, 3);
      c.box(x + i, y + 11 + i, 3, 3);
      c.box(x + i, y + 11 - i, 3, 3);
    }
  }
  void status(Canvas& c, bool showTime = true) const {
    char s[32];
    drawMark(c, 24, 19);
    c.text(56, 41, 29, "Folio", 126, 1, true);
    if (valid() && showTime) {
      snprintf(s, sizeof(s), "%02d:%02d", hour, minute);
      c.text(bluetooth ? 158 : 186, 39, 22, s, 108, 1, true, true);
    }
    if (bluetooth) bluetoothMark(c, 278, 19);
    if (usb) c.text(293, 38, 18, "USB", 52, 1, true, true);
    if (battery >= 0 && battery <= 100) {
      snprintf(s, sizeof(s), "%d%%", battery);
      c.text(350, 39, 21, s, 66, 1, true, true);
      c.box(421, 22, 30, 18);
      c.box(423, 24, 26, 14, true);
      c.box(452, 27, 3, 8);
      for (int i = 0; i < 4; i++)
        if (battery > i * 25) c.box(425 + i * 6, 26, 4, 10);
    }
  }
  void clock(Canvas& c, int offset = 0) const {
    if (!valid()) return;
    // Use Folio's 5 x 7 pixel numerals in the landscape's reserved clear sky.
    constexpr uint8_t digits[][7] = {{14, 27, 27, 27, 27, 27, 14}, {4, 12, 4, 4, 4, 4, 14},
                                     {30, 3, 3, 14, 24, 24, 31},   {30, 3, 3, 14, 3, 3, 30},
                                     {19, 19, 19, 31, 3, 3, 3},    {31, 24, 24, 30, 3, 3, 30},
                                     {14, 24, 24, 30, 27, 27, 14}, {31, 3, 6, 12, 12, 12, 12},
                                     {14, 27, 27, 14, 27, 27, 14}, {14, 27, 27, 15, 3, 3, 14}};
    int x = 28;
    for (int i : {hour / 10, hour % 10, minute / 10, minute % 10}) {
      if (x == 124) {
        c.box(x, offset + 104, 8, 8);
        c.box(x, offset + 136, 8, 8);
        x += 16;
      }
      for (int row = 0; row < 7; ++row)
        for (int col = 0; col < 5; ++col)
          if (digits[i][row] & (16 >> col)) c.box(x + col * 8, offset + 96 + row * 8, 8, 8);
      x += 48;
    }
    char s[32];
    date(s, sizeof(s));
    c.text(28, offset + 193, 25, s, 210, 1, true);
  }
};
inline void tabs(Canvas& c, int y, bool reading, bool readingFirst) {
  for (int i = 0; i < 2; i++) {
    bool books = (i == 0) == readingFirst;
    int center = 130 + i * 220;
    int x = center - (books ? 73 : 54);
    int top = y + 23;
    if (books) {
      for (int n : {0, 12}) {
        c.box(x + n, top, 13, 20);
        c.box(x + n + 2, top + 2, 9, 16, true);
      }
      c.box(x + 11, top + 18, 3, 5);
    } else {
      for (int j : {0, 12})
        for (int k : {0, 12}) {
          c.box(x + j, top + k, 11, 11);
          c.box(x + j + 2, top + k + 2, 7, 7, true);
        }
    }
    c.text(x + 36, y + 43, 28, books ? "Reading" : "Apps", 158, 1, books == reading);
    c.box(center - 110, y + 70, 220, 2);
    if (books == reading) c.box(center - 110, y + 65, 220, 6);
  }
}
inline void pageTitle(Canvas& c, const char* title) {
  c.box(36, 102, 26, 3);
  for (int j = 0; j <= 10; j++) {
    c.box(34 + j, 102 - j, 4, 3);
    c.box(34 + j, 102 + j, 4, 3);
  }
  c.text(78, 116, 40, title, 378, 1, true);
  c.rule(144);
}
}  // namespace core
