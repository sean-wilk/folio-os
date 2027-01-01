#pragma once
#include "FolioFiles.h"
#include <algorithm>
#include <cstdio>

namespace core {
// Only internal, fixed paths. Read back the staged bytes before swapping files.
struct CardSnapshot {
  const char* Target;
  const char* Stage;
  const uint8_t* bytes;
  unsigned expected;
  static bool recover(const char* path) {
#ifdef ARDUINO
    return SdMan.recoverWrittenFile(path);
#else
    (void)path;
    return true;
#endif
  }
  bool matches(const char* path) const {
    HalFile file;
    if (!file.open(path, false) || file.isDirectory() || file.fileSize64() != expected) return false;
    uint8_t block[512];
    for (unsigned at = 0; at < expected;) {
      unsigned n = std::min<unsigned>(expected - at, sizeof(block));
      if (file.read(block, n) != int(n) || memcmp(block, bytes + at, n)) return false;
      at += n;
    }
    return file.close();
  }
  void removeStage() const {
#ifdef ARDUINO
    SdMan.remove(Stage);
#else
    std::error_code ec;
    std::filesystem::remove(Storage.mount + Stage, ec);
#endif
  }
  bool publish() const {
    HalFile file;
    if (!file.open(Stage, true)) return false;
    const bool complete = file.write(bytes, expected) == expected;
    if (!file.close() || !complete || !matches(Stage)) {
      removeStage();
      return false;
    }
#ifdef ARDUINO
    const bool ok = SdMan.replaceFile(Stage, Target);
#else
    const bool ok = std::rename((Storage.mount + Stage).c_str(), (Storage.mount + Target).c_str()) == 0;
#endif
    if (!ok) removeStage();
    return ok && matches(Target);
  }
};
}  // namespace core
