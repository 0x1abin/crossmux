#pragma once
// Host-only SD adapter: real files, with deterministic I/O failure injection.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace HostStorage {
inline bool shortWrite = false;
inline std::string failRemove;
inline std::string failRename;
inline std::filesystem::path path(const std::string& logical) {
  return std::filesystem::path(std::getenv("CROSSPOINT_SIM_SD")) / logical.substr(1);
}
}  // namespace HostStorage
class HalFile {
 public:
  FILE* handle = nullptr;
  ~HalFile() {
    if (handle) fclose(handle);
  }
  uint64_t fileSize64() {
    auto offset = ftell(handle);
    fseek(handle, 0, SEEK_END);
    auto size = ftell(handle);
    fseek(handle, offset, SEEK_SET);
    return size;
  }
  int read(void* data, size_t size) { return fread(data, 1, size, handle); }
  size_t write(const void* data, size_t size) {
    if (HostStorage::shortWrite) {
      HostStorage::shortWrite = false;
      size /= 2;
    }
    return fwrite(data, 1, size, handle);
  }
  void flush() { fflush(handle); }
};
class HalStorage {
 public:
  static HalStorage& getInstance() {
    static HalStorage storage;
    return storage;
  }
  bool openFileForRead(const char*, const std::string& path, HalFile& file) {
    file.handle = fopen(HostStorage::path(path).c_str(), "rb");
    return file.handle;
  }
  bool openFileForWrite(const char*, const std::string& path, HalFile& file) {
    file.handle = fopen(HostStorage::path(path).c_str(), "wb");
    return file.handle;
  }
  bool ensureDirectoryExists(const char* path) {
    std::error_code error;
    std::filesystem::create_directories(HostStorage::path(path), error);
    return !error;
  }
  bool exists(const char* path) { return std::filesystem::exists(HostStorage::path(path)); }
  bool remove(const char* path) {
    if (HostStorage::failRemove == path) return false;
    std::error_code error;
    return std::filesystem::remove(HostStorage::path(path), error);
  }
  bool rename(const char* from, const char* to) {
    if (HostStorage::failRename == from) return false;
    std::error_code error;
    std::filesystem::rename(HostStorage::path(from), HostStorage::path(to), error);
    return !error;
  }
};
#define Storage HalStorage::getInstance()
