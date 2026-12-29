#pragma once

#include <HalMemory.h>
#include <HalStorage.h>

#include <array>

#include "CandidatePin.h"
#include "ReadingLayout.h"
#include "core/Review.h"

namespace bushuo {

// Two verified words and one example, without a card or an arena.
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
  struct FontVerifier {
    NativeContent& content;
    const candidate::Asset& expected;
  };

  static inline size_t notePages = 1;
  static inline int loadingSteps = 0;  // how long the next verification takes
  static bool verifyFont(HalFile&, const void*) { return true; }
  bool start() { return true; }
  Result step() { return loadingSteps > 0 ? (--loadingSteps, Result::Loading) : Result::Ready; }
  void stop() {}
  const PackView& view() const { return view_; }
  std::span<Id> queues() { return queues_; }
  bool read(const Id&, bool, Text& text) {
    text = {};
    text.hanzi[0] = 'h';
    text.pinyin[0] = 'p';
    text.meaning[0] = 'm';
    return true;
  }
  ReadingLayout& readingLayout() { return layout_; }
  void setReadingPageCount(const Id&, Screen, size_t) {}

 private:
  std::array<Word, 2> words_{Word{Id{1}, notePages}, Word{Id{2}}};
  std::array<Example, 1> examples_{Example{Id{3}}};
  std::array<Id, 6> queues_{};
  PackView view_{Id{9}, {}, words_, examples_};
  ReadingLayout layout_;
};

}  // namespace bushuo
