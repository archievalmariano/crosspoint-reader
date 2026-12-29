#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <span>
#include <string_view>

class EpdFont;

namespace bushuo {

inline constexpr size_t maxReadingBytes = 768;

struct ReadingViewport {
  int width;
  int height;
  bool operator==(const ReadingViewport&) const = default;
};

inline constexpr int helpIndicatorHeight = 30;
inline constexpr int helpFooterOffset = 20;

inline ReadingViewport readingViewport(int width, int distanceToFooter, bool help) {
  constexpr int footerGap = 4;
  return {width, distanceToFooter - footerGap - (help ? helpIndicatorHeight + helpFooterOffset : 0)};
}

class ReadingLayout {
 public:
  enum class Part { Text, Pinyin, English };
  enum class Result { Ready, NoFit, Invalid };
  enum class HelpForward { NextPage, English, End };

  struct Line {
    uint16_t end;  // UTF-8 byte offset in this section
    int16_t left;  // leftmost ink relative to the drawing origin
    uint16_t width;
    uint16_t ascent;
    uint16_t height;
  };

  struct Page {
    Part part;
    std::span<const Line> lines;
    size_t start;
  };

  // Optional byte boundary between pinyin and gloss in a card answer. It does
  // not consume a source byte or force a new page when both paragraphs fit.
  Result build(std::string_view text, std::string_view english, std::string_view syllableBreaks,
               ReadingViewport viewport, const EpdFont& font, size_t paragraphBreak = 0);
  size_t pageCount() const { return textPages_ + englishPages_; }
  size_t firstEnglishPage() const { return textPages_; }
  Page page(size_t index) const;
  HelpForward helpForward(size_t index) const;
  // Temporary NUL-terminated view, consumed before the next call.
  const char* copy(std::string_view text);

 private:
  Result append(std::string_view text, Part part, std::string_view syllableBreaks, const EpdFont& font,
                size_t paragraphBreak = 0);

  std::array<Line, maxReadingBytes> lines_;
  std::bitset<maxReadingBytes> pageStarts_;
  std::array<char, maxReadingBytes + 1> scratch_;
  ReadingViewport viewport_{};
  size_t used_ = 0;
  size_t englishStart_ = 0;
  size_t textPages_ = 0;
  size_t englishPages_ = 0;
};

}  // namespace bushuo
