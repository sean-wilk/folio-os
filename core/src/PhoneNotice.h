#pragma once
#include <cstring>

namespace core {
// Foreground feedback only. This contains no personal data and is never
// persisted. Connection state is separate from the last completed operation.
struct PhoneNotice {
  const char* title = nullptr;
  const char* detail = nullptr;
  bool problem = false;
  bool network = false;
  char saved = 0;

  PhoneNotice forReader(bool modern) const {
    if (!modern) return *this;
    if (saved == 'A') return {"App installed", "Open the Apps or Games tab."};
    if (saved == 'N') return {"Updates saved", "Open Agents on Today."};
    if (saved == 'R') return {"Saved to Read", "Open Articles or Photos on Read."};
    if (saved == 'D') return {"Brief saved", "Open Daily brief on Today."};
    return *this;
  }

  static PhoneNotice receipt(char kind, bool ok, bool day = false, bool sky = false, const char* ack = "") {
    if (!ok) {
      if (!strcmp(ack, "duplicate"))
        return {"App ID in use", "Choose Try as a copy on Android. Your original is safe.", true};
      if (!strcmp(ack, "full"))
        return {"My apps is full", "Make room on the app shelf, then try again.", true};
      if (!strcmp(ack, "invalid"))
        return {"Check the file", "Review the format on your phone, then resend.", true};
      if (!strcmp(ack, "card")) return {"Could not save", "Check the microSD card and resend.", true};
      if (kind == 'C') return {"Wi-Fi not saved", "Check your network details and send them again.", true};
      if (kind == 'T') return {"Clock not set", "Tap Use phone time to try again.", true};
      return {"Sync incomplete", "Check the card and try Sync over Bluetooth again.", true};
    }
    if (kind == 'A') return {"App installed", "Open My apps to use it.", false, false, kind};
    if (kind == 'N') return {"Updates saved", "Open Agents to see the latest decisions.", false, false, kind};
    if (kind == 'R') return {"Saved to Inbox", "Open Reading, then Inbox.", false, false, kind};
    if (kind == 'T') return {"Phone connected", "Clock set from your phone.", false, false, kind};
    if (kind == 'C')
      return {"Wi-Fi saved", "Your Classic will try this network for downloads.", false, true};
    if (kind == 'D') return {"Brief saved", "Open Daily brief to read it.", false, false, kind};
    if (day && sky) return {"Sync complete", "Daily brief and weather saved."};
    if (day) return {"Brief saved", "No new forecast was available."};
    if (sky) return {"Weather saved", "No new brief was available."};
    return {"Sync complete", "No new brief or forecast was available."};
  }
  void end(bool interrupted, bool timedOut) {
    if (interrupted)
      *this = {"Transfer interrupted", "Select Pair phone again and resend the update.", true};
    else if (!title && timedOut)
      *this = {"Pairing timed out", "Select Pair phone to try again.", true};
    else if (saved == 'T')
      *this = {"Clock set", "Time updated from your phone."};
    else if (problem)
      detail = "Select Pair phone again and retry.";
  }
};
}  // namespace core
