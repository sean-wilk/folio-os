#pragma once
#include "BookJobs.h"

namespace core {
// Foreground requests are restricted to the remembered, authenticated phone.
// Never accept a path from Bluetooth or send an inventory of private SD files.
struct BookShelf {
  char reply[3 + 16 * 9]{};
  static int find(const Library& lib, const char* digest) {
    for (int i = 0; i < lib.count(); ++i) {
      const char* path = lib.path(i);
      size_t n = strlen(path);
      if (n <= 27 || strncmp(path, "/Books/", 7) || strchr(path + 7, '/')) continue;
      const auto* suffix = path + n - 20;
      if (!strncmp(suffix, " - ", 3) && !strncmp(suffix + 3, digest, 12) && !strcmp(suffix + 15, ".epub") &&
          Storage.exists(path))
        return i;
    }
    return -1;
  }
  const char* request(Library& lib, BookJobs& jobs, const uint8_t* data, unsigned n, bool editable) {
    if (!data || !n || (data[0] != '?' && data[0] != '-')) return "invalid";
    // A ranked lookup only answers for the digests supplied by the bonded phone.
    // Older clients still get one status letter per book with a plain '?'.
    const bool ranked = n > 1 && data[0] == '?' && data[1] == 'r';
    if (ranked) {
      ++data;
      --n;
    }
    if (n < 65 || n > 1025 || (n - 1) % 64) return "invalid";
    const bool remove = data[0] == '-';
    if (remove && n != 65) return "invalid";
    if (remove && (!editable || lib.current())) return "busy";
    strcpy(reply, ranked ? "r:" : "s:");
    for (unsigned pos = 1; pos < n; pos += 64) {
      char digest[65]{};
      memcpy(digest, data + pos, 64);
      if (!BookJob::hex(digest)) return "invalid";
      int i = find(lib, digest);
      if (remove) {
        // The filename prefix is for fast display only. Verify all 32 bytes
        // against the actual file before removing a copy.
        if (i >= 0) {
          BookFile f;
          if (!f.open(lib.path(i)) || f.size() > BookJob::Max) return "changed";
          unsigned size = f.size();
          f.close();
          if (!BookJob::verified(lib.path(i), digest, size)) return "changed";
        }
        if (!jobs.cancel(digest) || (i >= 0 && !lib.erase(i))) return "card";
        jobs.scan = true;
        return "removed";
      }
      const unsigned at = 2 + ((pos - 1) / 64) * (ranked ? 9 : 1);
      reply[at] = jobs.waiting(digest) >= 0 ? 'q' : i >= 0 ? 'b' : 'p';
      if (ranked)
        snprintf(reply + at + 1, 9, "%08lx",
                 reply[at] == 'b' ? static_cast<unsigned long>(lib.openedRank(i)) : 0ul);
      else
        reply[at + 1] = 0;
    }
    return reply;
  }
};

// One foreground job, one short-lived receipt. No key, URL or title in the
// receipt. A token correlates the result, the bond authenticates the phone.
struct BookReturn {
  unsigned preferred = 0;
  uint32_t id = 0, since = 0;
  bool returning = false;
  char reply[21]{};
  const char* begin(unsigned slot, uint32_t token, uint32_t now) {
    preferred = slot;
    id = token;
    since = now;
    snprintf(reply, sizeof(reply), "fetch:%08lx", (unsigned long)id);
    return reply;
  }
  bool canSwitch(uint32_t now, bool disconnected, uint32_t readAt) const {
    // NimBLE calls onRead just before sending the response. Give that ATT
    // reply a few connection intervals, without waiting for Android's GATT
    // teardown. Keep the slow fallback only for a missing read.
    if (!preferred) return false;
    if (disconnected) return true;
    // A read just before the fallback deadline still needs its full grace period.
    return readAt ? uint32_t(now - readAt) >= 120 : uint32_t(now - since) >= 4500;
  }
  void finish(char outcome, uint32_t now) {
    preferred = 0;
    returning = true;
    since = now;
    snprintf(reply, sizeof(reply), "timed:%08lx:%c", (unsigned long)id, outcome);
  }
};
}  // namespace core
