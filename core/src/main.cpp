#include <Arduino.h>
#include <BoardConfig.h>
#include <EInkDisplay.h>
#include <InputManager.h>
#include <XteinkDetect.h>
#include <Rtc.h>
#include <BatteryMonitor.h>
#include <PowerManager.h>
#include "Idle.h"
#include "Session.h"
#if FOLIO_DAILY
#include "DayTransfer.h"
#include <atomic>
#include "Radio.h"
#include "TlsMemory.h"
#include <esp_sleep.h>
#if FOLIO_AB_LAB
#include <esp_timer.h>
#endif
#endif

// The pinned Arduino core would otherwise confirm a pending OTA during
// initArduino(), before setup. Only the separate A/B lab build can confirm after diagnostics.
extern "C" bool verifyRollbackLater() { return true; }

extern "C" const uint8_t folio_font[], folio_font_end[];
#if FOLIO_DAILY
extern "C" const uint8_t folio_serif[], folio_serif_end[];
#endif
namespace {
static_assert(BoardConfig::DEFAULT_DEVICE.board == BoardConfig::Board::XteinkX4Classic);
static_assert(BoardConfig::DEFAULT_DEVICE.displayWidth == 800 &&
              BoardConfig::DEFAULT_DEVICE.displayHeight == 480);
constexpr auto pins = BoardConfig::DEFAULT_DEVICE.display;
EInkDisplay screen(pins.sclk, pins.mosi, pins.cs, pins.dc, pins.rst, pins.busy);
InputManager keys;
BatteryMonitor battery;
freeink::Rtc rtc;
#if FOLIO_DAILY
core::Radio wireless;
#if FOLIO_AB_LAB
uint32_t reviewVisibleAt;
#endif
static constexpr char identity[] = "FolioCore/" FOLIO_VERSION "/x4c/daily";
#endif
core::Session session;
core::Idle idle;
bool ready = false;
core::Controls controls;
using Power = freeink::PowerManager;

void scan(const char* path) {
  auto dir = SdMan.open(path);
  if (!dir || !dir.isDirectory()) return;
  FsFile entry;
  while (entry.openNext(&dir, O_RDONLY)) {
    char name[1024], file[1040];
    if (!entry.isDirectory() && entry.getName(name, sizeof(name)) && name[0] != '.') {
      snprintf(file, sizeof(file), "%s/%s", path[1] ? path : "", name);
      session.library.add(file);
    }
    entry.close();
  }
  dir.close();
}

core::DeviceInfo info;
static_assert(InputManager::BTN_BACK == unsigned(core::Key::Back) &&
              InputManager::BTN_CONFIRM == unsigned(core::Key::Open) &&
              InputManager::BTN_LEFT == unsigned(core::Key::Left) &&
              InputManager::BTN_RIGHT == unsigned(core::Key::Right) &&
              InputManager::BTN_UP == unsigned(core::Key::Up) &&
              InputManager::BTN_DOWN == unsigned(core::Key::Down) &&
              InputManager::BTN_POWER == unsigned(core::Key::Power));
constexpr auto input = BoardConfig::DEFAULT_DEVICE.input;
constexpr int buttonPins[] = {input.back, input.confirm, input.left, input.right,
                              input.up,   input.down,    input.power};
constexpr unsigned Capacity = 8;
StaticQueue_t pendingStorage;
uint8_t eventStorage[Capacity * sizeof(core::Press)];
QueueHandle_t pending;
TaskHandle_t sampler = nullptr;
#if FOLIO_DAILY
std::atomic<uint32_t> queueOverflows{0};
#endif

void scanButtons() {
  core::Press press;
  if (!controls.sample(keys.getState(), millis(), press)) return;
  if (press.key == core::Key::Power) xQueueReset(pending);
#if FOLIO_DAILY
  if (xQueueSend(pending, &press, 0) != pdPASS) queueOverflows.fetch_add(1, std::memory_order_relaxed);
#else
  xQueueSend(pending, &press, 0);
#endif
}
void capture(void*) {
  for (;;) {
    scanButtons();
    vTaskDelay(std::max(TickType_t(1), TickType_t(pdMS_TO_TICKS(5))));
  }
}

uint32_t lastStatus = 0, lastInput = 0;
bool statusPending = false;
unsigned turns = 0;
void paintPage() {
  const uint32_t now = millis();
#if FOLIO_DAILY
  info.bluetooth = wireless.connected();
  const auto stamp = std::time(nullptr);
  info.utc = core::WallClock::stamp(stamp) ? uint32_t(stamp) : 0;
  if (wireless.wall.dirty) {
    lastStatus = now - 15000;
    wireless.wall.dirty = false;
  }
#endif
  if (!turns || now - lastStatus >= 15000) {
    freeink::Rtc::DateTime date;
#if FOLIO_DAILY
    if (wireless.wall.rtc ? wireless.wall.read(date) : rtc.now(date)) {
#else
    if (rtc.now(date)) {
#endif
      info.year = date.year;
      info.month = date.month;
      info.day = date.day;
      info.hour = date.hour;
      info.minute = date.minute;
    }
    uint16_t percent;
    const bool valid = battery.readPercentageChecked(percent) && percent <= 100;
    if (valid) info.battery = percent;
#if FOLIO_DAILY
    wireless.setBattery(valid ? int(percent) : -1);
#endif
    lastStatus = now;
  }
  session.paint(screen.getFrameBuffer(), info);
  statusPending = false;
}

#if FOLIO_DAILY
int checkedBattery() {
  uint16_t percent;
  return battery.readPercentageChecked(percent) && percent <= 100 ? int(percent) : -1;
}
void armPocket() {
  const uint32_t seconds = wireless.sleepDelay(session.daily.sync, checkedBattery());
  if (seconds && esp_sleep_enable_timer_wakeup(uint64_t(seconds) * 1000000ULL) != ESP_OK)
    Serial.println("auto timer unavailable");
}
#endif
void sleepDevice() {
#if FOLIO_DAILY
  wireless.closeStage();
#endif
  if (sampler) vTaskSuspend(sampler);
  screen.setBusyWaitSliceHook(nullptr);
  if (ready) {
    session.prepareSleep();
#if FOLIO_DAILY
    for (int i = 0; i < 2 && session.motionFrame(screen.getFrameBuffer(), i); ++i)
      screen.displayBuffer(EInkDisplay::FAST_REFRESH, true);
#endif
    session.sleep(screen.getFrameBuffer());
    screen.displayBuffer(EInkDisplay::HALF_REFRESH, true);
  }
  Power::waitForPowerButtonRelease();
#if FOLIO_DAILY
  if (ready) armPocket();
#endif
  keys.prepareForDeepSleep();
  SdMan.shutdown();
  screen.deepSleep();
  Power::powerDownRailsForSleep();
  Power::deepSleepUntilPowerButton();
}

void dispatch(core::Press press) {
  const uint32_t started = millis();
  const uint32_t wait = started - press.at;
  unsigned count = 1;
#if FOLIO_DAILY
#ifndef EINK_DISPLAY_SINGLE_BUFFER_MODE
#error Highlight updates require the SDK to retain the last displayed framebuffer
#endif
  const int previous = session.focus();
  const int game = session.daily.timedGame();
#endif
  auto key = session.map(press.key);
#if FOLIO_DAILY
  // Button traces would disclose a password typed with the on-screen keyboard.
  const bool privateInput = session.daily.sync.wifi.showing();
#if FOLIO_AB_LAB
  const auto before = session.daily.software.view;
  if (key == core::Key::Open && before == core::SoftwareUpdate::View::Confirm &&
      int32_t(press.at - reviewVisibleAt) < 500) return;
#endif
  const auto& activation = session.daily.sync.activation;
  if (key == core::Key::Open && activation.phase == core::Activation::Review && !activation.accepts(press.at))
    return;
  const auto& review = session.daily.sync.relayReview;
  if (key == core::Key::Open && review.pending && !review.accepts(press.at)) return;
#endif
  session.key(key);
  bool partial = false;
#if FOLIO_DAILY
  // Sync actions paint once from poll(), after the state has changed.
  if (session.daily.sync.action != core::SyncPanel::Action::None) return;
  if (previous >= 0 && core::horizontal(key)) {
    // Apply queued arrows in order without waiting for more taps. Never
    // combine an OK, Back, side key or book turn with a launcher move.
    core::Press next;
    while (count < Capacity && xQueuePeek(pending, &next, 0) && core::horizontal(next.key)) {
      if (!xQueueReceive(pending, &next, 0)) break;
      // Power can replace the queue between peek and receive.
      if (next.key == core::Key::Power) {
        sleepDevice();
        return;
      }
      key = next.key;
      session.key(key);
      press = next;
      ++count;
    }
    const int current = session.focus();
    if (current == previous) return;
    partial = !statusPending && current >= 0 && session.sameHints(previous) && current / 6 == previous / 6 &&
              turns % 10 && started - lastStatus < 60000;
  }
#endif
  info.key = core::keyName(key);
  info.pin = buttonPins[unsigned(press.key)];
  uint32_t drawn;
#if FOLIO_DAILY
  if (partial) {
    auto window = session.highlight(screen.getFrameBuffer(), previous);
    drawn = millis();
    screen.displayWindow(window.x, window.y, window.w, window.h, true);
  } else
#endif
  {
    paintPage();
    drawn = millis();
    screen.displayBuffer(turns % 10 ? EInkDisplay::FAST_REFRESH : EInkDisplay::HALF_REFRESH, true);
  }
#if FOLIO_AB_LAB
  if (session.daily.software.view == core::SoftwareUpdate::View::Confirm && before != session.daily.software.view)
    reviewVisibleAt = millis();
#endif
  ++turns;
  const uint32_t panel = millis() - drawn;
  const uint32_t draw = drawn - started;
#if FOLIO_DAILY
  if (previous >= 0 && core::horizontal(key) && session.focus() >= 0 && session.focus() / 6 == previous / 6)
    info.focus = {wait, draw, panel, count};
#endif
#if FOLIO_DAILY
  if (privateInput) return;
  session.daily.developer.log.afterFrame(game, session.daily.timedGame(), key, press.at, wait, draw, panel,
                                        (turns - 1) % 10 == 0, queueOverflows.load(std::memory_order_relaxed));
#endif
  if (Serial)
    Serial.printf("key=%s gpio=%d n=%u wait=%u draw=%u panel=%u ms window=%d\n", info.key, info.pin, count,
                  unsigned(wait), unsigned(draw), unsigned(panel), int(partial));
}
}  // namespace
#if FOLIO_DAILY
static core::DayTransfer transfer;

// Timer wakes deliberately bypass panel detection, fonts, indexing, Wi-Fi and
// the five-minute idle loop. A real button press always wins over background work.
static void runPocket() {
  bool pressed = keys.isPowerButtonPhysicallyPressed();
  const int percent = checkedBattery();
  if (!pressed && percent > 20 && SdMan.begin()) {
    rtc.begin();
    auto& ui = session.daily.sync;
    auto& sky = session.daily.weather;
    wireless.begin(ui, sky, rtc, true);
    sky.begin();
    if (!keys.isPowerButtonPhysicallyPressed() && millis() < core::UpdatePlan::LimitMs - 1500 &&
        wireless.startTimed(ui, percent)) {
      while (millis() < core::UpdatePlan::LimitMs - 1000) {
        if (keys.isPowerButtonPhysicallyPressed()) {
          pressed = true;
          break;
        }
        if (!wireless.stepTimed(ui, transfer)) break;
        delay(10);
      }
      wireless.finishTimed(ui);
    }
    if (!pressed && !keys.isPowerButtonPhysicallyPressed()) armPocket();
    SdMan.shutdown();
  }
  if (pressed || keys.isPowerButtonPhysicallyPressed()) esp_restart();
  keys.prepareForDeepSleep();
  Power::powerDownRailsForSleep();
  if (keys.isPowerButtonPhysicallyPressed()) esp_restart();
  Power::deepSleepUntilPowerButton();
}
static uint32_t lastLogRequest = 0;
static const char* gameQuery(const char* request) {
  if (!info.usb) return nullptr;
  lastLogRequest = millis();
  return session.daily.developer.log.query(request);
}
static void receiveBrief() {
  const bool available = info.usb && session.canReceive();
  if (auto msg = transfer.poll(millis(), available)) Serial.println(msg);
  // The sender waits for an acknowledgement after each 64 bytes. Keep one
  // turn bounded so keys and sleep stay responsive even on a noisy cable.
  for (int i = 0; i < 80 && Serial.available() > 0; ++i) {
    int b = Serial.read();
    if (b < 0) break;
    if (auto msg = transfer.accept(uint8_t(b), millis(), available, gameQuery)) Serial.println(msg);
  }
}
#endif
void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // Never stall navigation on a full USB log buffer.
#if FOLIO_DAILY
  Serial.println(identity);
  if (!core::TlsMemory::install()) Serial.println("TLS memory policy unavailable");
#else
  Serial.println("FolioCore/" FOLIO_VERSION "/x4c/paper");
#endif
  keys.begin();
#if FOLIO_DAILY
#if FOLIO_AB_LAB
  core::ota::Device otaDevice;
  const bool trial = otaDevice.trial();
  esp_timer_handle_t trialTimeout = nullptr;
  if (trial) {
    // Never confirm a trial stuck in panel init, card access or rendering.
    esp_timer_create_args_t timer{};
    timer.name = "folio-trial";
    timer.callback = [](void*) { esp_restart(); };
    if (esp_timer_create(&timer, &trialTimeout) != ESP_OK ||
        esp_timer_start_once(trialTimeout, 45000000) != ESP_OK) esp_restart();
  }
  if (!trial)
#endif
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) runPocket();
#endif
  // Capture taps during panel initialisation, SD mount, indexing and font setup.
  // The debounce state machine ignores the held wake key until release.
  pending = xQueueCreateStatic(Capacity, sizeof(core::Press), eventStorage, &pendingStorage);
  if (xTaskCreatePinnedToCore(capture, "folio-buttons", 4096, nullptr, 2, &sampler, xPortGetCoreID()) !=
      pdPASS)
    sampler = nullptr;
  Serial.printf("startup keys at %u ms\n", unsigned(millis()));
  freeink::applyXteinkDisplayController();
  screen.begin();
  bool mounted = SdMan.begin();
  if (mounted) {
#if FOLIO_DAILY
    if (SdMan.exists("/Folio/today.day.json.bak") && !core::DayTransfer::recover())
      Serial.println("Daily brief recovery failed");
#endif
    scan("/Books");
    scan("/");
  }
  Serial.printf("startup library at %u ms\n", unsigned(millis()));
  rtc.begin();
  ready = screen.getFrameBuffer() && session.begin(folio_font, folio_font_end - folio_font, mounted);
#if FOLIO_DAILY
  if (ready && mounted) {
    session.daily.sync.books = &session.library;
    session.daily.sync.articles = &session.home.inbox;
    wireless.begin(session.daily.sync, session.daily.weather, rtc);
  }
  const bool fontsReady = ready && session.addSerif(folio_serif, folio_serif_end - folio_serif);
  (void)fontsReady;
#endif
  idle.begin(millis(), HWCDC::isPlugged());
  info.usb = idle.usb();
  if (ready) {
    if (!sampler)
      screen.setBusyWaitSliceHook([](int8_t, uint8_t) {
        scanButtons();
        return false;
      });
    paintPage();
    screen.displayBuffer(EInkDisplay::HALF_REFRESH, true);
    Serial.printf("startup first frame at %u ms, queued keys %u\n", unsigned(millis()),
                  unsigned(uxQueueMessagesWaiting(pending)));
    ++turns;
    Serial.printf("buttons=%s free heap %u, free PSRAM %u, stack high water %u\n",
                  sampler ? "task" : "fallback", ESP.getFreeHeap(), ESP.getFreePsram(),
                  unsigned(uxTaskGetStackHighWaterMark(nullptr)));
  } else
    Serial.println("Folio display, PSRAM or font unavailable");
#if FOLIO_AB_LAB
  if (trial) {
    const bool healthy = ready && mounted && pending && sampler && fontsReady && turns &&
                         ESP.getPsramSize() >= 4000000 && millis() < 30000;
    if (!core::ota::validateTrial(otaDevice, healthy)) esp_restart();
    esp_timer_stop(trialTimeout);
    esp_timer_delete(trialTimeout);
  }
#endif
  lastInput = millis();
  idle.activity(lastInput);
  Serial.printf("startup ready at %u ms\n", unsigned(lastInput));
}
void loop() {
  if (ready) {
    if (!sampler) scanButtons();
#if FOLIO_DAILY
    static core::FirstBeacon firstBeacon;
    const auto day = core::DayTransfer::version();
    receiveBrief();
#endif
    const auto tick = millis();
    const auto queued = uxQueueMessagesWaiting(pending);
    const bool quiet = core::quietForBackground(tick, lastInput, queued);
#if FOLIO_DAILY
    auto& panel = session.daily.sync;
#if FOLIO_AB_LAB
    auto& update = session.daily.software;
    if (update.work()) {
      // The screen has already shown the requested operation. Use the
      // foreground exclusively while installing. Never retain buffered approvals.
      const auto result = wireless.softwareUpdate(update, panel, transfer.active(),
          [] {
            auto power = battery.readStatus();
            return power.percentageKnown && power.millivoltsKnown &&
                   core::ota::stableBattery(power.percentage, power.millivolts);
          },
          [] {
            session.daily.software.view = core::SoftwareUpdate::View::Writing;
            paintPage();
            screen.displayBuffer(EInkDisplay::FAST_REFRESH, true);
          }, identity);
      update.finish(result);
      paintPage();
      screen.displayBuffer(EInkDisplay::FAST_REFRESH, true);
      if (result == core::ota::Result::Restart) esp_restart();
      xQueueReset(pending);
      lastInput = millis();
      idle.activity(lastInput);
      return;
    }
#endif
    panel.editable =
        !session.library.current() && (session.canReceive() || (panel.visible && !panel.updates));
    bool repaint = wireless.poll(panel, transfer, session.allowWeather(), quiet,
                                 firstBeacon.take(tick, lastInput, queued));
    if (panel.wifi.view == core::WifiPanel::Phone && !panel.pairing && !panel.pairAfterFetch) {
      panel.wifi.finish("Phone setup closed. Choose Use phone to try again.");
      repaint = true;
    }
    if (session.homes.finishRelaySetup()) repaint = true;
    const bool relayRescan = panel.downloads.scan && panel.editable && panel.relayBook;
    if (panel.downloads.scan && panel.editable) {
      session.daily.sync.downloads.scan = false;
      scan("/Books");
      session.library.sort();
      session.home.rescan(session.library);
      repaint = true;
    }
    // A new count or forecast should not flash the Read screen.
    const char saved = wireless.automaticSave;
    if (saved == 'I')
      repaint = session.homes.appInstalled();
    else if (saved && saved != 'L' && !session.showingToday() && !session.daily.inWeather() &&
             !session.homes.classic())
      repaint = false;
    if (day != core::DayTransfer::version() && session.showingToday()) statusPending = true;
    static uint32_t checked = 0;
    if (quiet && session.canReceive() && !transfer.active() && millis() - checked >= 3000) {
      checked = millis();
      freeink::Rtc::DateTime d;
      if (wireless.wall.read(d) && (d.minute != info.minute || d.hour != info.hour || d.day != info.day)) {
        wireless.wall.dirty = true;
        repaint = true;
      }
    }
    if (quiet && !repaint && session.shelfVisible() && !panel.transferring && !wireless.downloading() &&
        !transfer.active() && session.library.loadNextCover())
      repaint = true;
    if (repaint || (quiet && statusPending && !session.library.current())) {
      paintPage();
      // Clear old e-ink pixels both before and after the scannable code.
      static bool showingQr = false;
      const bool scan = panel.activation.phase == core::Activation::Scan;
      screen.displayBuffer(scan != showingQr ? EInkDisplay::HALF_REFRESH : EInkDisplay::FAST_REFRESH, true);
      // Joining Wi-Fi and getting network time should not eat into the
      // five minutes available to scan. Do not extend idle on each poll.
      if (scan && !showingQr) idle.activity(millis());
      showingQr = scan;
      if (panel.visible && panel.pairing) panel.relayReview.shown(millis());
      if (!panel.visible) panel.activation.shown(millis());
      if (relayRescan && Serial) Serial.printf("relay shelf at %u ms\n", unsigned(millis()));
      if (saved && repaint && Serial) Serial.printf("auto %c frame at %u ms\n", saved, unsigned(millis()));
    }
    // USB round trips can span several loop iterations. Only shorten the
    // polling delay for the duration of a connected host's burst of reads.
    const bool logBurst = info.usb && millis() - lastLogRequest < 100;
    const unsigned waitMs = logBurst ? 1 : wireless.downloading() ? 2 :
                            (transfer.active() || panel.transferring) ? 3 : 40;
#else
    if (quiet && statusPending && !session.library.current()) {
      paintPage();
      screen.displayBuffer(EInkDisplay::FAST_REFRESH, true);
    }
    const unsigned waitMs = 40;
#endif
    core::Press press;
    if (xQueueReceive(pending, &press, pdMS_TO_TICKS(sampler ? waitMs : 5))) {
#if FOLIO_DAILY
      firstBeacon.cancel();
#endif
      if (press.key == core::Key::Power)
        sleepDevice();
      else
        dispatch(press);
      lastInput = millis();
      idle.activity(lastInput);
    }
  } else {
    delay(20);
    if (keys.isPowerButtonPhysicallyPressed()) sleepDevice();
  }
  // isPlugged checks USB host traffic. A charger alone cannot keep Folio awake.
  const uint32_t now = millis();
  idle.sample(now, HWCDC::isPlugged());
#if FOLIO_DAILY
  // A background Relay check never extends the owner's sleep timer.
  if (wireless.phoneDownload() || session.daily.sync.transferring) idle.activity(now);
#endif
  if (idle.shouldSleep(now)) sleepDevice();
  if (info.usb != idle.usb()) {
    info.usb = idle.usb();
    // Keep the reading page uninterrupted. The status bar returns on Back.
    if (ready && !session.library.current()) statusPending = true;
  }
}
