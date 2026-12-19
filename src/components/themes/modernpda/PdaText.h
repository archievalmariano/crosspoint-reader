#pragma once

#include <GfxRenderer.h>

#include "PdaTextCore.h"

// Fork: the Modern PDA text helpers (PdaTextCore.h) measured with a renderer
// font and style.
namespace pda_text {

// `text` cut with an ellipsis to fit `maxWidth` (unchanged when it fits).
inline const char* fit(const GfxRenderer& renderer, const int font, const char* text, const int maxWidth,
                       const EpdFontFamily::Style style, Fitted& out) {
  const auto width = [&](const char* s) { return renderer.getTextWidth(font, s, style); };
  return fitBy(width, text, maxWidth, out);
}

// `text` in at most `maxLines` lines of `maxWidth` (see wrapLinesBy).
inline int wrapLines(const GfxRenderer& renderer, const int font, const char* text, const int maxWidth,
                     const EpdFontFamily::Style style, Fitted* lines, const int maxLines) {
  const auto width = [&](const char* s) { return renderer.getTextWidth(font, s, style); };
  return wrapLinesBy(width, text, maxWidth, lines, maxLines);
}

}  // namespace pda_text
