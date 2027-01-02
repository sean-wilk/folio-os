#pragma once
#include "Build.h"
#include "Library.h"
#if FOLIO_DAILY
#include "Homes.h"
#endif

namespace core {
class Session {
  HalMemory::PsramBuffer glyphs;
  fb::Arena arena;
  fb::TtfFont face;
  fb::FontChain fonts;
  bool reading = true, mounted = false;

 public:
  Library library;
#if FOLIO_DAILY
  Daily daily;
  ReadingHome home;
  Homes homes{daily, home, library};

 private:
  HalMemory::PsramBuffer serifGlyphs;
  fb::Arena serifArena;
  fb::TtfFont serif;
  fb::FontChain body;
  bool hasSerif = false;
  bool gameSaveFailed = false;

 public:
  bool addSerif(const uint8_t* ttf, uint32_t len) {
    constexpr size_t bytes = 160 * 1024;
    serifGlyphs = HalMemory::allocatePsram(bytes);
    if (!serifGlyphs) return false;
    serifArena.init(serifGlyphs.get(), bytes);
    hasSerif = serif.init(ttf, len, serifArena) && body.add(&serif) && body.add(&face);
    return hasSerif;
  }
#endif
  bool begin(const uint8_t* ttf, uint32_t len, bool cardReady) {
    mounted = cardReady;
    glyphs = HalMemory::allocatePsram(512 * 1024);
    if (!glyphs) return false;
    arena.init(glyphs.get(), 512 * 1024);
    if (!face.init(ttf, len, arena) || !fonts.add(&face)) return false;
    library.sort();
#if FOLIO_DAILY
    if (mounted) {
      reading = daily.begin();
      home.begin(library);
      library.beginOrder(home.hasBook() ? home.recentIndex() : -1);
      homes.begin();
      homes.attach(face);
    }
#endif
    return true;
  }
#if FOLIO_DAILY
  bool canReceive() const {
    if (!homes.classic()) return mounted && homes.home();
    return mounted && (reading ? inLibrary() && home.atHome() : daily.atHome());
  }
  // The forecast can change under the weather view. USB imports stay on home screens.
  bool allowWeather() const {
    return (mounted && homes.inTools()) || canReceive() || (mounted && daily.inWeather());
  }
  bool shelfVisible() const {
    return mounted && !library.current() &&
           (homes.classic() ? reading && home.inFiles() : homes.shelfVisible());
  }
  bool showingToday() const { return mounted && !homes.classic() && homes.showingToday(); }
  int focus() const {
    if (!mounted) return -1;
    if (!homes.classic()) return homes.focus();
    return !reading ? daily.focus() : -1;
  }
  bool sameHints(int previous) const { return !homes.classic() || daily.sameHints(previous); }
  Daily::Window highlight(uint8_t* bytes, int previous) {
    Canvas c(fonts, bytes, true);
    if (!homes.classic()) return homes.highlight(c, previous);
    return daily.highlight(c, previous);
  }
#endif
  Key map(Key k) const {
#if FOLIO_DAILY
    return daily.map(k);
#else
    return k;
#endif
  }
  bool inLibrary() const {
#if FOLIO_DAILY
    if (!homes.classic()) return homes.inLibrary();
#endif
    return reading && !library.current();
  }
  void key(Key k) {
    if (!mounted) return;
#if FOLIO_DAILY
    if (!homes.classic()) {
      homes.key(k, fonts, hasSerif ? body : fonts);
      if (homes.classic()) reading = daily.readingFirst();
      return;
    }
    if (!reading && k == Key::Up && daily.canRestore()) return homes.restore();
    if ((k == Key::Up || k == Key::Down) && (reading ? (inLibrary() && home.atHome()) : daily.atHome())) {
      reading = !reading;
      return;
    }
    if (!reading) {
      reading = daily.key(k, fonts, hasSerif ? body : fonts);
      return;
    }
    if (inLibrary() && home.atHome() && k == Key::Back) {
      reading = false;
      return;
    }
    home.key(k, library, fonts, daily.display, hasSerif ? body : fonts);
#else
    library.key(k, fonts);
#endif
  }
  void paint(uint8_t* bytes, const DeviceInfo& info = {}) {
    Canvas c(fonts, bytes);
    if (!mounted) {
      info.status(c);
      c.text(24, 116, 38, "Card unavailable", 432, 1, true);
      c.rule(144);
      c.text(24, 230, 26, "Power off, insert a readable microSD card and start Folio again.", 432, 6);
      return;
    }
#if FOLIO_DAILY
    c.swapped = daily.map(Key::Open) == Key::Back;
    c.modern = !homes.classic();
    if (hasSerif) c.prose = &body;
    if (!homes.classic()) return homes.paint(c, info);
    if (!reading)
      daily.paint(c, info);
    else
      home.paint(c, info, daily.readingFirst(), library);
#else
    library.paint(c, info);
#endif
  }
#if FOLIO_DAILY
  bool motionFrame(uint8_t* bytes, int index) {
    const auto& saved = daily.display.saved;
    if (gameSaveFailed || !mounted || library.error() || !saved.motion || saved.choice >= SleepArt::Minimal ||
        unsigned(index) > 1)
      return false;
    Canvas c(fonts, bytes);
    SleepArt::print(c, saved, index);
    return true;
  }
#endif
  void prepareSleep() {
#if FOLIO_DAILY
    daily.sync.wifi.clearPassword();
    gameSaveFailed = mounted && !daily.suspendGame();
    if (mounted) {
      daily.developer.log.flush();
      homes.saveHistory();
    }
    if (library.current()) home.remember(library);
    home.inbox.remember();
#endif
    library.close();
  }
  void sleep(uint8_t* bytes) {
    Canvas c(fonts, bytes);
#if FOLIO_DAILY
    // Sleep must still work on a low battery. Keep a failed save visible on e-ink.
    if (gameSaveFailed) {
      drawMark(c, 192, 259, 4);
      c.text(24, 436, 30, "Couldn’t save your game", 432, 1, true, true);
      c.text(24, 500, 22, "Check the card before playing again.", 432, 2, false, true);
      c.text(24, 636, 22, "Sleeping   /   Press power to wake", 432, 1, false, true);
      return;
    }
    if (mounted && !library.error() && daily.display.saved.choice != SleepArt::Minimal)
      return daily.display.finish(c);
#endif
    drawMark(c, 192, 259, 4);
    c.text(24, 438, 72, "Folio", 432, 1, true, true);
    c.text(24, 500, 24, library.error() ? library.error() : "Sleeping   /   Press power to wake", 432, 1,
           false, true);
  }
};
}  // namespace core
