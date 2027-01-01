#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#ifdef ARDUINO
#include <SDCardManager.h>
#else
#include <filesystem>
#include <string>
#endif

// Absolute, card-relative paths. Desktop verification mounts a disposable directory.
class HalFile {
#ifdef ARDUINO
  FsFile file;
#else
  FILE* file = nullptr;
#endif
 public:
  HalFile() = default;
  HalFile(const HalFile&) = delete;
  HalFile& operator=(const HalFile&) = delete;
  ~HalFile() { close(); }
  bool open(const char* path, bool write);
  bool resume(const char* path, uint32_t size);
  bool close() {
#ifdef ARDUINO
    return !file.isOpen() || file.close();
#else
    if (!file) return true;
    FILE* f = file;
    file = nullptr;
    return fclose(f) == 0;
#endif
  }
  bool isDirectory() {
#ifdef ARDUINO
    return file.isDirectory();
#else
    return false;
#endif
  }
  uint64_t fileSize64() {
#ifdef ARDUINO
    return file.fileSize();
#else
    auto here = ftello(file);
    fseeko(file, 0, SEEK_END);
    auto end = ftello(file);
    fseeko(file, here, SEEK_SET);
    return end < 0 ? 0 : static_cast<uint64_t>(end);
#endif
  }
  bool seek(uint64_t off) {
#ifdef ARDUINO
    return file.seekSet(off);
#else
    return fseeko(file, off, SEEK_SET) == 0;
#endif
  }
  int read(void* ptr, size_t n) {
#ifdef ARDUINO
    return file.read(ptr, n);
#else
    return static_cast<int>(fread(ptr, 1, n, file));
#endif
  }
  size_t write(const void* ptr, size_t n) {
#ifdef ARDUINO
    return file.write(ptr, n);
#else
    return fwrite(ptr, 1, n, file);
#endif
  }
};
struct Card {
#ifndef ARDUINO
  std::string mount;
#endif
  bool exists(const char* p) {
#ifdef ARDUINO
    return SdMan.exists(p);
#else
    return std::filesystem::exists(mount + p);
#endif
  }
  bool ensureDirectoryExists(const char* p) {
#ifdef ARDUINO
    return SdMan.ensureDirectoryExists(p);
#else
    std::error_code ec;
    std::filesystem::create_directories(mount + p, ec);
    return !ec;
#endif
  }
  bool openFileForRead(const char*, const char* path, HalFile& file) { return file.open(path, false); }
  bool openFileForWrite(const char*, const char* path, HalFile& file) { return file.open(path, true); }
};
inline Card Storage;
inline bool HalFile::open(const char* path, bool write) {
  close();
#ifdef ARDUINO
  return write ? SdMan.openFileForWrite("FOL", path, file) : SdMan.openFileForRead("FOL", path, file);
#else
  file = fopen((Storage.mount + path).c_str(), write ? "wb" : "rb");
  return file != nullptr;
#endif
}

inline bool HalFile::resume(const char* path, uint32_t size) {
  close();
#ifdef ARDUINO
  file = SdMan.open(path, O_WRONLY | O_APPEND);
  if (!file.isOpen()) return false;
#else
  file = fopen((Storage.mount + path).c_str(), "r+b");
  if (!file) return false;
#endif
  return !isDirectory() && fileSize64() == size && seek(size);
}
