#pragma once
#include "Build.h"
#include "Controls.h"
#include "Chrome.h"
#if FOLIO_AB_LAB
#include "OtaPolicy.h"
#endif

namespace core {
struct SoftwareUpdate {
  enum class View { Closed, Ready, Checking, Offer, Confirm, Downloading, Writing, Result };
  View view = View::Closed;
  const char* title = nullptr;
  const char* detail = nullptr;
  char version[64]{};
  bool active() const { return view != View::Closed; }
  void open() { view = View::Ready; }
#if FOLIO_AB_LAB
  ota::Release release{};
  bool work() const { return view == View::Checking || view == View::Downloading; }
  void finish(ota::Result result) {
    using R = ota::Result;
    view = View::Result;
    title = "Update paused";
    switch (result) {
      case R::Available:
        view = View::Offer;
        snprintf(version, sizeof version, "Folio %s  ·  %u KiB", release.version,
                 unsigned((release.bytes + 1023) / 1024));
        break;
      case R::Current:
        title = "You’re up to date";
        detail = "This Classic has the latest version.";
        break;
      case R::Refused:
        title = "Release rejected";
        detail = "Could not verify a current signed Classic release. Try again later.";
        break;
      case R::Layout:
        title = "USB setup required";
        detail = "The reader did not pass its firmware safety check. Use USB recovery.";
        break;
      case R::Busy:
        detail = "Finish the current sync, then try again.";
        break;
      case R::Memory:
        detail = "Restart your Classic and try again.";
        break;
      case R::Power:
        detail = "Check the battery reading. Charge to at least 60% before installing.";
        break;
      case R::Network:
        detail = "Check saved Wi-Fi and your connection to the update service.";
        break;
      case R::Download:
        detail = "The download stopped. Check Wi-Fi and retry.";
        break;
      case R::Invalid:
        title = "Update rejected";
        detail = "The download did not match this Classic and the signed release.";
        break;
      case R::Write:
        detail = "The new copy could not be verified. You can keep reading.";
        break;
      case R::Select:
        detail = "Could not switch versions. Check the reader over USB.";
        break;
      case R::Restart:
        title = "Restarting";
        detail = "Folio will check the new version before keeping it.";
        break;
    }
  }
#endif
  void key(Key k) {
    if (k == Key::Back) {
      view = View::Closed;
      return;
    }
#if FOLIO_AB_LAB
    if (k != Key::Open) return;
    if (view == View::Ready || view == View::Result)
      view = View::Checking;
    else if (view == View::Offer)
      view = View::Confirm;
    else if (view == View::Confirm)
      view = View::Downloading;
#endif
  }
  void paint(Canvas& c) const {
    pageTitle(c, "Software update");
    c.text(24, 194, 21, "X4 CLASSIC     /     DAILY", 432, 1, true);
    c.text(24, 246, 32, "Folio " FOLIO_VERSION, 432, 1, true);
    c.rule(292);
    const char* heading = "USB update required";
    const char* body =
        "This Classic uses its original storage layout. Wireless installation is still being tested. Use the "
        "USB installer for now.";
    const char* ok = nullptr;
    const char* back = "Settings";
#if FOLIO_AB_LAB
    switch (view) {
      case View::Ready:
        heading = "Check for an update";
        body = "Use saved Wi-Fi to check for new software. Nothing installs without your approval.";
        ok = "Check";
        break;
      case View::Checking:
        heading = "Checking for updates…";
        body = "Verifying the release signature over Wi-Fi.";
        back = nullptr;
        break;
      case View::Offer:
        heading = version;
        body = "Charge to at least 60%. Your books stay on the card.";
        ok = "Review";
        back = "Later";
        break;
      case View::Confirm:
        heading = "Install and restart?";
        body =
            "Folio will verify the download and restart. If startup fails, the previous version can start "
            "again.";
        ok = "Install";
        back = "Cancel";
        break;
      case View::Downloading:
        heading = "Downloading…";
        body = "Keep the reader awake while Folio checks the new software.";
        back = nullptr;
        break;
      case View::Writing:
        heading = "Installing…";
        body = "Please wait. Do not press Reset.";
        back = nullptr;
        break;
      case View::Result:
        heading = title;
        body = detail;
        ok = "Check";
        break;
      case View::Closed:
        return;
    }
#endif
    c.text(24, 366, 26, heading, 432, 2, true);
    c.text(24, 460, 23, body, 432, 6);
    c.hints(ok, back, nullptr, nullptr);
  }
};
}  // namespace core
