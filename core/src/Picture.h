#pragma once
#include "CardSnapshot.h"
#include "Canvas.h"

namespace core {
// 360 x 480 at one bit per pixel, six pixels per Base64 character, no padding.
struct Picture {
  static constexpr int Width = 360, Height = 480, Size = Width * Height / 6;
  static constexpr const char* digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  static constexpr const char* cover = "/Folio/sleep.picture";
  static bool valid(JsonString pixels) {
    return pixels && pixels.size() == Size && strspn(pixels.c_str(), digits) == Size;
  }
  static bool save(JsonString pixels) {
    if (!valid(pixels) || !CardSnapshot::recover(cover)) return false;
    CardSnapshot photo{cover, "/Folio/sleep.picture.tmp", reinterpret_cast<const uint8_t*>(pixels.c_str()),
                       Size};
    return photo.matches(cover) || photo.publish();
  }
  static void draw(Canvas& c, const char* pixels, int x, int y, int step = 1, int height = Height) {
    for (int i = 0; i < Width * height; i += 6) {
      if ((i / Width) % step) continue;
      const char* digit = strchr(digits, pixels[i / 6]);
      if (!digit) return;
      int bits = int(digit - digits);
      for (int j = 0; j < 6; j += step)
        if (bits & (32 >> j)) c.pixel(x + (i % Width + j) / step, y + i / Width / step);
    }
  }
  static bool show(Canvas& c, bool preview) {
    HalFile file;
    auto bytes = HalMemory::allocatePsram(Size + 1);
    if (!bytes || !CardSnapshot::recover(cover) || !file.open(cover, false) || file.isDirectory() ||
        file.fileSize64() != Size || file.read(bytes.get(), Size) != Size)
      return false;
    bytes[Size] = 0;
    auto* pixels = reinterpret_cast<const char*>(bytes.get());
    if (strspn(pixels, digits) != Size) return false;
    draw(c, pixels, preview ? 150 : 60, preview ? 252 : 160, preview ? 2 : 1);
    return true;
  }
};
}  // namespace core
