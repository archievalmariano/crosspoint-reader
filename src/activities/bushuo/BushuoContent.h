#pragma once

#include <HalMemory.h>
#include <HalStorage.h>
#include <mbedtls/sha256.h>

#include <array>

#include "CandidatePin.h"
#include "ReadingLayout.h"
#include "core/Review.h"

namespace bushuo {

class NativeContent {
 public:
  enum class Result { Loading, Ready, Failed };
  struct Text {
    std::array<char, 513> hanzi{};
    std::array<char, 161> pinyin{};
    std::array<char, 257> meaning{};
    std::array<char, maxReadingBytes + 1> note{};
    const char* pinyinBreaks = "";
  };

  NativeContent();
  ~NativeContent();
  bool start();
  Result step();
  void stop();
  const PackView& view() const { return view_; }
  std::span<Id> queues();
  bool read(const Id& id, bool example, Text& text);
  ReadingLayout& readingLayout();
  void setReadingPageCount(const Id& id, Screen screen, size_t pages);
  struct FontVerifier {
    NativeContent& content;
    const candidate::Asset& expected;
  };
  static bool verifyFont(HalFile& file, const void* asset);

 private:
  struct Workspace;
  const candidate::Record* find(const Id& id, bool example) const;
  HalMemory::PsramBuffer arena_;
  Workspace* work_ = nullptr;
  PackView view_{};
  HalFile file_;
  mbedtls_sha256_context hash_{};
  size_t asset_ = 0;
  size_t consumed_ = 0;
};

}  // namespace bushuo
