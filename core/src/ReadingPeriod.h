#pragma once
#include "Chrome.h"
#include "Controls.h"

namespace core {
// Use the reader's local civil date throughout. No time-zone conversion or
// 24-hour arithmetic is needed when a week includes a clock change.
struct ReadingPeriod {
  enum Range : uint8_t { Week, Month, Year };
  Range range = Year;
  DeviceInfo focus{};
  static constexpr const char* tabs[] = {"Week", "Month", "Year"};
  static constexpr const char* months[] = {"January",   "February", "March",    "April",
                                           "May",       "June",     "July",     "August",
                                           "September", "October",  "November", "December"};
  static int monthDays(int year, int month) {
    const int start = DeviceInfo{year, month, 1}.ordinal();
    return (month == 12 ? folio::calendarDay(year + 1, 1) : DeviceInfo{year, month + 1, 1}.ordinal()) - start;
  }
  static bool valid(const DeviceInfo& d) {
    return d.valid() && d.year >= 2020 && d.year <= 2199 && d.day <= monthDays(d.year, d.month);
  }
  static int index(const DeviceInfo& d) { return d.ordinal() - folio::calendarDay(d.year, 1); }
  static void monthStep(DeviceInfo& d, int n) {
    d.month += n;
    if (d.month == 0) {
      d.month = 12;
      --d.year;
    }
    if (d.month == 13) {
      d.month = 1;
      ++d.year;
    }
  }
  static DeviceInfo offset(DeviceInfo d, int days) {
    // Only used within a week.
    int length = monthDays(d.year, d.month);
    d.day += days;
    if (d.day <= 0) {
      monthStep(d, -1);
      d.day += monthDays(d.year, d.month);
    } else if (d.day > length) {
      d.day -= length;
      monthStep(d, 1);
    }
    return d;
  }
  DeviceInfo monday() const { return offset(focus, -((focus.ordinal() - 1) % 7)); }
  void navigate(Key key, const DeviceInfo& today) {
    if (horizontal(key)) {
      range = Range(move(int(range), 3, key));
      return;
    }
    if ((key != Key::Up && key != Key::Down) || !valid(today) || !valid(focus)) return;
    int step = direction(key);
    DeviceInfo next = focus;
    if (range == Week)
      next = offset(next, 7 * step);
    else {
      if (range == Year)
        next.year += step;
      else
        monthStep(next, step);
      next.day = std::min(next.day, monthDays(next.year, next.month));
    }
    if (next.year < 2020) next = {2020, 1, 1};
    if (next.ordinal() > today.ordinal()) next = today;
    focus = next;
  }
  void label(char* out, size_t n) const {
    if (range == Year)
      snprintf(out, n, "%d", focus.year);
    else if (range == Month)
      snprintf(out, n, "%s %d", months[focus.month - 1], focus.year);
    else {
      const auto a = monday(), b = offset(a, 6);
      if (a.year != b.year)
        snprintf(out, n, "%d %.3s %d – %d %.3s %d", a.day, months[a.month - 1], a.year, b.day,
                 months[b.month - 1], b.year);
      else if (a.month != b.month)
        snprintf(out, n, "%d %.3s – %d %.3s %d", a.day, months[a.month - 1], b.day, months[b.month - 1],
                 b.year);
      else
        snprintf(out, n, "%d–%d %s %d", a.day, b.day, months[a.month - 1], a.year);
    }
  }
};
}  // namespace core
