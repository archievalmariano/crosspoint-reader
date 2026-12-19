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
// fits `maxWidth`. Returns its length in bytes (0 if even one character
// doesn't fit).
template <typename Width>
size_t fitPrefixBy(const Width& width, const char* text, const size_t length, const int maxWidth, const char* suffix,
                   Fitted& scratch) {
  size_t best = 0;
  size_t end = 0;
  while (end < length) {
    size_t next = end + 1;
    while (next < length && isContinuation(text[next])) ++next;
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
// position that is before a space or after a hyphen, dash or slash, with
// something left on the line. 0 if there is none (one long word).
inline size_t breakBefore(const char* text, const size_t prefix) {
  for (size_t end = prefix; end > 0; --end) {
    if (text[end] == ' ') {
      // Before a run of spaces: the line keeps no trailing space.
      size_t cut = end;
      while (cut > 0 && text[cut - 1] == ' ') --cut;
      if (cut > 0) return cut;
      continue;
    }
    const size_t mark = breakAfterLength(text, end);
    if (mark > 0 && end > mark && text[end] != '\0') return end;
  }
  return 0;
}

// Splits `text` into at most `maxLines` lines of `maxWidth` (1..LINES),
// breaking before spaces and after hyphens, dashes and slashes where
// possible; a single word too long for a line is cut inside it. The last
// line ends in an ellipsis if text remains. Returns the number of lines.
template <typename Width>
int wrapLinesBy(const Width& width, const char* text, const int maxWidth, Fitted* lines, const int maxLines) {
  if (!text || maxLines <= 0 || maxWidth <= 0) return 0;
  while (*text == ' ') ++text;
  int count = 0;
  while (*text && count < maxLines) {
    const size_t length = std::strlen(text);
    if (count == maxLines - 1) {
      const char* last = fitBy(width, text, maxWidth, lines[count]);
      if (!*last) break;
      if (last != lines[count].text) compose(lines[count], last, std::strlen(last), "");
      ++count;
      break;
    }
    if (length < FIT_BYTES && width(text) <= maxWidth) {
      compose(lines[count], text, length, "");
      ++count;
      break;
    }
    Fitted scratch;
    const size_t prefix = fitPrefixBy(width, text, length, maxWidth, "", scratch);
    if (prefix == 0) break;
    size_t cut = breakBefore(text, prefix);
    if (cut == 0) cut = prefix;  // one long word: cut inside it
    compose(lines[count], text, cut, "");
    ++count;
    text += cut;
    while (*text == ' ') ++text;
  }
  return count;
}

}  // namespace pda_text
