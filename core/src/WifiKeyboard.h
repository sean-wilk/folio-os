#pragma once
#include "Chrome.h"
#include "WifiProfiles.h"

namespace core {
// Two button choices pick a row and then a key. The two side keys always
// change layout, even while a character is highlighted. No timed presses.
struct WifiKeyboard {
  enum Case { Lower, Shift, Caps };
  Case mode = Lower;
  bool numbers = false, picking = false;
  int row = 0, column = 0;
  static constexpr const char* letters[] = {"abcde", "fghij", "klmno", "pqrst", "uvwxyz"};
  static constexpr const char* symbols[] = {"12345", "67890", "!@#$%", "^&*()-", "_=+[]",
                                            "{};:'", "\",.<>?", "/\\|`~"};
  int rows() const { return numbers ? 8 : 5; }
  const char* group(int at) const { return numbers ? symbols[at] : letters[at]; }
  char letter(int r, int i) const {
    char ch = group(r)[i];
    return !numbers && mode != Lower ? char(ch - 'a' + 'A') : ch;
  }
  enum Result { Stay, Cancel, Join };
  Result type(Key k, char (&password)[64]) {
    size_t n = strlen(password);
    if (k == Key::Up) {
      if (numbers) {
        numbers = false;
        row = 0;
        picking = false;
      }
      mode = mode == Lower ? Shift : mode == Shift ? Caps : Lower;
    } else if (k == Key::Down) {
      numbers = !numbers;
      row = column = 0;
      picking = false;
    } else if (k == Key::Back) {
      if (picking) picking = false;
      else if (n) password[n - 1] = 0;
      else return Cancel;
    } else if (horizontal(k)) {
      if (picking) column = move(column, strlen(group(row)), k);
      else row = move(row, rows() + 3, k);
    } else if (k == Key::Open) {
      if (row == rows() + 2) return n >= 8 ? Join : Stay;
      if (row == rows() + 1) return Cancel;
      if (row == rows()) {
        if (n < 63) password[n] = ' ';
      } else if (!picking && n < 63) {
        picking = true;
        column = 0;
      } else if (n < 63) {
        password[n] = letter(row, column);
        if (!numbers && mode == Shift) mode = Lower;
        picking = false;
      }
    }
    return Stay;
  }
  void paint(Canvas& c, const WifiEntry& input) const {
    c.text(24, 181, 23, input.ssid, 432, 1, true);
    const auto n = strlen(input.password);
    char count[48];
    snprintf(count, sizeof(count), "Password    %u / 63", unsigned(n));
    c.text(24, 218, 20, count, 280);
    c.text(307, 218, 19, numbers ? "123 + symbols" : mode == Lower ? "abc" : mode == Shift ? "Shift" : "CAPS LOCK", 147, 1, true, true);
    c.rule(234);
    c.text(24, 265, 19, mode == Lower ? "↑  Shift" : mode == Shift ? "↑  Caps lock" : "↑  Lowercase", 194, 1, true);
    c.text(245, 265, 19, numbers ? "↓  Letters" : "↓  Numbers & symbols", 209, 1, true);
    const int step = numbers ? 44 : 65;
    for (int r = 0; r < rows(); ++r) {
      int y = 285 + r * step;
      if (r == row && !picking) c.outline(24, y, 432, step - 3);
      int length = int(strlen(group(r)));
      for (int k = 0; k < length; ++k) {
        int x = 240 - 34 * length + k * 68;
        char text[] = {letter(r, k), 0};
        c.text(x, y + step / 2 + 8, numbers ? 24 : 28, text, 68, 1, r == row, true);
        if (r == row && picking && k == column) c.outline(x, y, 68, step - 3);
      }
    }
    const char* actions[] = {"Space", "Cancel", "Join"};
    for (int i = 0; i < 3; ++i) {
      c.text(24 + i * 145, 679, 22, actions[i], 142, 1, true, true);
      if (row == rows() + i) c.outline(24 + i * 145, 644, 142, 51);
    }
    c.text(24, 724, 18, n == 63 ? "Maximum length. Delete or join."
         : row == rows() + 2 && n < 8 ? "Use at least 8 characters."
         : picking ? "Choose a character. Back returns to rows."
         : "Choose a row. Left from the first row goes to Join.", 432, 1);
    c.hints(picking ? "Add" : row < rows() ? "Select" : actions[row - rows()],
            picking ? "Rows" : n ? "Delete" : "Cancel", "Left", "Right");
  }
};
}  // namespace core
