#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Fork: Modern PDA text fitting into stack buffers, so Home's repaints and
// the title tab allocate nothing. UTF-8 safe; cuts end in an ellipsis.
// Device-free: `width(text)` measures a NUL-terminated string in pixels
// (PdaText.h binds it to the renderer), so the host tests pin the breaking.
namespace pda_text {

constexpr size_t FIT_BYTES = 192;
constexpr char ELLIPSIS[] = "\xE2\x80\xA6";

struct Fitted {
  char text[FIT_BYTES];
};

inline bool isContinuation(const char c) { return (static_cast<uint8_t>(c) & 0xC0) == 0x80; }

// Copies text[0, length) plus `suffix` into out, cutting `length` back to a
// UTF-8 boundary that fits the buffer.
inline void compose(Fitted& out, const char* text, size_t length, const char* suffix) {
  const size_t suffixLength = std::strlen(suffix);
  length = std::min(length, FIT_BYTES - 1 - suffixLength);
  while (length > 0 && isContinuation(text[length])) --length;
  std::memcpy(out.text, text, length);
  std::memcpy(out.text + length, suffix, suffixLength + 1);
}

// The longest UTF-8 prefix of text[0, length) that, followed by `suffix`,
// fits `maxWidth` and the buffer. Returns its length in bytes (0 if even one
// character doesn't fit), so callers advance only past what is shown.
template <typename Width>
size_t fitPrefixBy(const Width& width, const char* text, const size_t length, const int maxWidth, const char* suffix,
                   Fitted& scratch) {
  const size_t room = FIT_BYTES - 1 - std::strlen(suffix);
  size_t best = 0;
  size_t end = 0;
  while (end < length) {
    size_t next = end + 1;
    while (next < length && isContinuation(text[next])) ++next;
    if (next > room) break;
    compose(scratch, text, next, suffix);
    if (width(scratch.text) > maxWidth) break;
    best = next;
    end = next;
  }
  return best;
}

// `text` cut with an ellipsis to fit `maxWidth` (unchanged when it fits).
template <typename Width>
const char* fitBy(const Width& width, const char* text, const int maxWidth, Fitted& out) {
  if (!text || !*text || maxWidth <= 0) return "";
  const size_t length = std::strlen(text);
  if (length < FIT_BYTES && width(text) <= maxWidth) return text;
  Fitted scratch;
  const size_t keep = fitPrefixBy(width, text, length, maxWidth, ELLIPSIS, scratch);
  if (keep == 0) return "";
  compose(out, text, keep, ELLIPSIS);
  return out.text;
}

// A line may end before a space, or just after a hyphen or dash (ASCII '-',
// U+2010 hyphen, U+2013 en dash, U+2014 em dash) or a slash, which stays on
// the line: "The Three-" / "Body Problem".
inline size_t breakAfterLength(const char* text, const size_t end) {
  if (end >= 1 && (text[end - 1] == '-' || text[end - 1] == '/')) return 1;
  if (end >= 3 && static_cast<uint8_t>(text[end - 3]) == 0xE2 && static_cast<uint8_t>(text[end - 2]) == 0x80) {
    const uint8_t last = static_cast<uint8_t>(text[end - 1]);
    if (last == 0x90 || last == 0x93 || last == 0x94) return 3;
  }
  return 0;
}

// The best break at or before `prefix` bytes (which fit): the latest
// position before a space or, with `marks`, just after a hyphen, dash or
// slash, with something left on the line. 0 if there is none (one long word).
inline size_t breakBefore(const char* text, const size_t prefix, const bool marks) {
  for (size_t end = prefix; end > 0; --end) {
    if (text[end] == ' ') {
      // Before a run of spaces: the line keeps no trailing space.
      size_t cut = end;
      while (cut > 0 && text[cut - 1] == ' ') --cut;
      if (cut > 0) return cut;
      continue;
    }
    const size_t mark = marks ? breakAfterLength(text, end) : 0;
    if (mark > 0 && end > mark && text[end] != '\0') return end;
  }
  return 0;
}

// One wrapping pass. `lines` may be null to measure only. Returns the line
// count; `shown` is the number of source bytes displayed (all of them when
// nothing is cut).
template <typename Width>
int wrapPass(const Width& width, const char* text, const int maxWidth, Fitted* lines, const int maxLines,
             const bool marks, size_t& shown) {
  shown = 0;
  if (!text || maxLines <= 0 || maxWidth <= 0) return 0;
  const char* const start = text;
  while (*text == ' ') ++text;
  int count = 0;
  Fitted scratch;
  while (*text && count < maxLines) {
    const size_t length = std::strlen(text);
    const bool fits = length < FIT_BYTES && width(text) <= maxWidth;
    if (fits) {
      if (lines) compose(lines[count], text, length, "");
      ++count;
      text += length;
      break;
    }
    if (count == maxLines - 1) {
      // Last line: as much as fits before an ellipsis.
      const size_t keep = fitPrefixBy(width, text, length, maxWidth, ELLIPSIS, scratch);
      if (keep == 0) break;
      if (lines) compose(lines[count], text, keep, ELLIPSIS);
      ++count;
      shown = static_cast<size_t>(text - start) + keep;
      return count;
    }
    const size_t prefix = fitPrefixBy(width, text, length, maxWidth, "", scratch);
    if (prefix == 0) break;
    size_t cut = breakBefore(text, prefix, marks);
    if (cut == 0) cut = prefix;  // one long word: cut inside it
    if (lines) compose(lines[count], text, cut, "");
    ++count;
    text += cut;
    while (*text == ' ') ++text;
  }
  shown = static_cast<size_t>(text - start);
  return count;
}

// Splits `text` into at most `maxLines` lines of `maxWidth` (1..LINES). It
// breaks before spaces and after hyphens, dashes and slashes where possible;
// a word too long for a line is cut inside it, and the last line ends in an
// ellipsis if text remains. When that cuts the title, the space-only wrap
// (the 18 Dec rule) is used instead if it shows more, so no title that fit
// before is cut now. Returns the number of lines.
template <typename Width>
int wrapLinesBy(const Width& width, const char* text, const int maxWidth, Fitted* lines, const int maxLines) {
  if (!text) return 0;
  const size_t total = std::strlen(text);
  size_t shown = 0;
  const int count = wrapPass(width, text, maxWidth, lines, maxLines, true, shown);
  if (shown >= total) return count;
  size_t spaceShown = 0;
  wrapPass(width, text, maxWidth, static_cast<Fitted*>(nullptr), maxLines, false, spaceShown);
  if (spaceShown <= shown) return count;
  return wrapPass(width, text, maxWidth, lines, maxLines, false, spaceShown);
}

}  // namespace pda_text
