#pragma once

#include <GfxRenderer.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

// Fork: Modern PDA text fitting into stack buffers, so Home's repaints and
// the title tab allocate nothing. UTF-8 safe; cuts end in an ellipsis.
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
inline size_t fitPrefix(const GfxRenderer& renderer, const int font, const char* text, const size_t length,
                        const int maxWidth, const EpdFontFamily::Style style, const char* suffix, Fitted& scratch) {
  size_t best = 0;
  size_t end = 0;
  while (end < length) {
    size_t next = end + 1;
    while (next < length && isContinuation(text[next])) ++next;
    compose(scratch, text, next, suffix);
    if (renderer.getTextWidth(font, scratch.text, style) > maxWidth) break;
    best = next;
    end = next;
  }
  return best;
}

// `text` cut with an ellipsis to fit `maxWidth` (unchanged when it fits).
inline const char* fit(const GfxRenderer& renderer, const int font, const char* text, const int maxWidth,
                       const EpdFontFamily::Style style, Fitted& out) {
  if (!text || !*text || maxWidth <= 0) return "";
  const size_t length = std::strlen(text);
  if (length < FIT_BYTES && renderer.getTextWidth(font, text, style) <= maxWidth) return text;
  Fitted scratch;
  const size_t keep = fitPrefix(renderer, font, text, length, maxWidth, style, ELLIPSIS, scratch);
  if (keep == 0) return "";
  compose(out, text, keep, ELLIPSIS);
  return out.text;
}

// Splits `text` into at most two lines of `maxWidth`, breaking at a space
// where possible; the second line ends in an ellipsis if text remains.
inline int wrapTwo(const GfxRenderer& renderer, const int font, const char* text, const int maxWidth,
                   const EpdFontFamily::Style style, Fitted (&lines)[2]) {
  if (!text || !*text) return 0;
  const size_t length = std::strlen(text);
  if (length < FIT_BYTES && renderer.getTextWidth(font, text, style) <= maxWidth) {
    compose(lines[0], text, length, "");
    return 1;
  }
  Fitted scratch;
  const size_t prefix = fitPrefix(renderer, font, text, length, maxWidth, style, "", scratch);
  if (prefix == 0) return 0;
  // Prefer the last space inside the fitting prefix.
  size_t cut = prefix;
  if (prefix < length && text[prefix] != ' ') {
    for (size_t i = prefix; i > 0; --i) {
      if (text[i - 1] == ' ') {
        cut = i - 1;
        break;
      }
    }
    if (cut == prefix || cut == 0) cut = prefix;  // one long word: cut inside it
  }
  compose(lines[0], text, cut, "");
  const char* rest = text + cut;
  while (*rest == ' ') ++rest;
  if (!*rest) return 1;
  const char* second = fit(renderer, font, rest, maxWidth, style, lines[1]);
  if (second != lines[1].text) compose(lines[1], second, std::strlen(second), "");
  return lines[1].text[0] ? 2 : 1;
}

}  // namespace pda_text
