#include "ReadingLayout.h"

#include <EpdFont.h>
#include <Utf8.h>

#include <algorithm>
#include <cstring>

namespace bushuo {
namespace {

uint32_t nextCodepoint(std::string_view text, size_t& offset) {
  if (offset == text.size()) return 0;
  const auto* start = reinterpret_cast<const unsigned char*>(text.data()) + offset;
  unsigned char tail[4]{};
  const size_t remaining = text.size() - offset;
  if (remaining < sizeof(tail)) {
    std::memcpy(tail, start, remaining);
    start = tail;
  }
  const auto* next = start;
  const uint32_t cp = utf8NextCodepoint(&next);
  offset += next - start;
  return cp;
}

bool isClosing(uint32_t cp) {
  switch (cp) {
    case U'、':
    case U'。':
    case U'，':
    case U'．':
    case U'！':
    case U'？':
    case U'；':
    case U'：':
    case U'）':
    case U'］':
    case U'｝':
    case U'】':
    case U'》':
    case U'〉':
    case U'」':
    case U'』':
    case U'”':
    case U'’':
      return true;
    default:
      return false;
  }
}

bool preferredBreak(uint32_t current, uint32_t next) {
  // Keep closing punctuation with its text when the pair fits on a line.
  return !isClosing(next) && (current == ' ' || utf8IsCjkBreakable(current) || utf8IsCjkBreakable(next));
}

// Match the renderer's regular glyph placement for the pinned face, which
// has no ligatures. Ignore line-edge spaces visually, keeping their byte range.
struct Ink {
  bool add(const EpdFont& font, uint32_t cp) {
    if (cp == ' ' && previous == 0) return true;
    EpdGlyph scratch;
    const auto* glyph = font.getGlyph(cp, scratch);
    if (!glyph) return false;
    int glyphX = x;
    int raise = 0;
    if (utf8IsCombiningMark(cp)) {
      const auto anchor = combiningMark::anchorFor(cp);
      glyphX = combiningMark::anchorOver(anchor, x, base.left, base.width, glyph->left, glyph->width);
      raise = combiningMark::raiseAboveBase(anchor, glyph->top, glyph->height, base.top);
    } else {
      if (previous) x += fp4::toPixel(base.advanceX + font.getKerning(previous, cp));
      glyphX = x;
      base = *glyph;
      previous = cp;
    }
    if (glyph->width != 0) {
      left = std::min(left, glyphX + glyph->left);
      right = std::max(right, glyphX + glyph->left + glyph->width);
      top = std::max(top, glyph->top + raise);
      bottom = std::min(bottom, glyph->top + raise - glyph->height);
    }
    return true;
  }

  uint32_t previous = 0;
  EpdGlyph base{};
  int x = 0;
  int left = 0;
  int right = 0;
  int top = 0;
  int bottom = 0;
};

}  // namespace

const char* ReadingLayout::copy(std::string_view text) {
  if (!text.empty()) std::memcpy(scratch_.data(), text.data(), text.size());
  scratch_[text.size()] = '\0';
  return scratch_.data();
}

ReadingLayout::Result ReadingLayout::build(std::string_view text, std::string_view english,
                                           std::string_view syllableBreaks, ReadingViewport viewport,
                                           const EpdFont& font, size_t paragraphBreak) {
  used_ = textPages_ = englishPages_ = englishStart_ = 0;
  viewport_ = viewport;
  if (text.size() > maxReadingBytes || english.size() > maxReadingBytes - text.size() || text.empty() ||
      (paragraphBreak != 0 && (paragraphBreak >= text.size() || !english.empty()))) {
    return Result::Invalid;
  }
  if (viewport.width <= 0 || viewport.height <= 0) return Result::NoFit;

  const auto result = append(text, english.empty() ? Part::Text : Part::Pinyin, syllableBreaks, font, paragraphBreak);
  if (result != Result::Ready) return result;
  englishStart_ = used_;
  if (english.empty()) return Result::Ready;

  const auto help = append(english, Part::English, {}, font);
  if (help != Result::Ready) textPages_ = englishPages_ = 0;
  return help;
}

ReadingLayout::Result ReadingLayout::append(std::string_view text, Part part, std::string_view syllableBreaks,
                                            const EpdFont& font, size_t paragraphBreak) {
  const auto& face = *font.data;
  size_t pages = 1;
  int height = 0;
  for (size_t start = 0; start < text.size();) {
    Line preferred{}, fallback{}, attachedFallback{};
    Ink ink;
    for (size_t end = start; end < text.size();) {
      const uint32_t cp = nextCodepoint(text, end);
      if (cp == 0 || cp == REPLACEMENT_GLYPH || !ink.add(font, cp)) return Result::Invalid;
      size_t lookahead = end;
      uint32_t next = nextCodepoint(text, lookahead);
      while (utf8IsCombiningMark(next)) {
        if (!ink.add(font, next)) return Result::Invalid;
        end = lookahead;
        next = nextCodepoint(text, lookahead);
      }
      const int ascent = std::max<int>(face.ascender, ink.top);
      const int rowHeight = std::max<int>(face.advanceY, ascent - ink.bottom);
      const int width = ink.right - ink.left;
      if (width > viewport_.width || rowHeight > viewport_.height) break;

      const Line fit{static_cast<uint16_t>(end), static_cast<int16_t>(ink.left), static_cast<uint16_t>(width),
                     static_cast<uint16_t>(ascent), static_cast<uint16_t>(rowHeight)};
      if (end == paragraphBreak) {
        preferred = fit;
        break;
      }
      if (next == 0 || (ink.previous != 0 && preferredBreak(cp, next))) preferred = fit;
      if (ink.previous != 0 &&
          ((part != Part::Pinyin && (paragraphBreak == 0 || start >= paragraphBreak)) ||
           (end <= UINT8_MAX && syllableBreaks.find(static_cast<char>(end)) != std::string_view::npos))) {
        fallback = fit;
        if (!isClosing(next)) attachedFallback = fit;
      }
    }

    const Line hardWrap = attachedFallback.end != 0 ? attachedFallback : fallback;
    const Line line = preferred.end != 0 ? preferred : hardWrap;
    // At this size not even one intact glyph (or annotated pinyin syllable) fits.
    if (line.end == 0) return Result::NoFit;
    if (height + line.height > viewport_.height) {
      ++pages;
      height = 0;
    }
    pageStarts_[used_] = height == 0;
    height += line.height;
    lines_[used_++] = line;
    start = line.end;
  }
  (part == Part::English ? englishPages_ : textPages_) = pages;
  return Result::Ready;
}

ReadingLayout::Page ReadingLayout::page(size_t index) const {
  if (index >= pageCount()) return {Part::Text, {}, 0};
  const bool english = index >= textPages_;
  const Part part = english ? Part::English : englishPages_ != 0 ? Part::Pinyin : Part::Text;
  const size_t begin = english ? englishStart_ : 0;
  const size_t end = english ? used_ : englishStart_;
  size_t remaining = english ? index - textPages_ : index;
  for (size_t first = begin; first < end;) {
    size_t next = first + 1;
    while (next < end && !pageStarts_[next]) ++next;
    if (remaining == 0) {
      return {part, {lines_.data() + first, next - first}, first == begin ? size_t{0} : lines_[first - 1].end};
    }
    --remaining;
    first = next;
  }
  return {part, {}, 0};
}

ReadingLayout::HelpForward ReadingLayout::helpForward(size_t index) const {
  if (pageCount() == 0 || index >= pageCount() - 1) return HelpForward::End;
  return index + 1 == textPages_ ? HelpForward::English : HelpForward::NextPage;
}

}  // namespace bushuo
