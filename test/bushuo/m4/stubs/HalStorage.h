#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

struct FakeFontMedium {
  std::array<uint8_t, 64 * 1024> bytes{};
  size_t size = 0;
  size_t checkedCalls = 0;
  size_t legacyCalls = 0;
  size_t openHandles = 0;
  bool rejectCheckedOpen = false;
};
inline FakeFontMedium medium;

struct FakeEsp {
  size_t getFreeHeap() const { return 200 * 1024; }
  size_t getMaxAllocHeap() const { return 200 * 1024; }
};
inline FakeEsp ESP;
inline unsigned long millis() { return 0; }

class HalFile {
 public:
  HalFile() = default;
  HalFile(const HalFile&) = delete;
  HalFile& operator=(const HalFile&) = delete;
  HalFile& operator=(HalFile&& other) noexcept {
    close();
    opened_ = other.opened_;
    position_ = other.position_;
    other.opened_ = false;
    return *this;
  }
  ~HalFile() { close(); }

  bool seekSet(size_t position) {
    if (!opened_ || position > medium.size) return false;
    position_ = position;
    return true;
  }
  int read(void* out, size_t count) {
    if (!opened_) return -1;
    count = std::min(count, medium.size - position_);
    std::memcpy(out, medium.bytes.data() + position_, count);
    position_ += count;
    return static_cast<int>(count);
  }
  bool close() {
    if (opened_) --medium.openHandles;
    opened_ = false;
    return true;
  }
  size_t fileSize() const { return medium.size; }
  void open() {
    if (!opened_) ++medium.openHandles;
    opened_ = true;
    position_ = 0;
  }

 private:
  size_t position_ = 0;
  bool opened_ = false;
};

class HalStorage {
 public:
  enum class ReadOpenResult { Opened, AllocationFailed, Unavailable };

  bool openFileForRead(const char*, const char*, HalFile& file) {
    ++medium.legacyCalls;
    file.open();
    return true;
  }

  ReadOpenResult openFileForReadChecked(const char*, const char*, HalFile& file) {
    ++medium.checkedCalls;
    if (medium.rejectCheckedOpen) return ReadOpenResult::AllocationFailed;
    file.open();
    return ReadOpenResult::Opened;
  }
};
inline HalStorage Storage;
