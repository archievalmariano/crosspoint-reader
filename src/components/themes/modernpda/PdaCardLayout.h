#pragma once

// Vertical layout of the Modern PDA reading card, kept free of the renderer
// so the host tests can check the title's line budget at the real geometry.
// The card has no kicker: the title starts level with the top of the cover,
// and the Resume button carries the action (Composition C, 19 Dec 2026).

namespace pda_card {

constexpr int STATUS_HEIGHT = 36;  // PdaHomeUi::STATUS_HEIGHT
constexpr int CARD_TOP_GAP = 10;
constexpr int CARD_HEIGHT_BUTTONS = 250;
constexpr int CARD_HEIGHT_TOUCH = 280;
constexpr int CARD_STRIP = 36;
constexpr int COVER_INSET = 12;  // card top to cover top
constexpr int RESUME_HEIGHT = 40;
constexpr int TITLE_MAX_LINES = 3;
constexpr int TITLE_RAISE = 2;     // title line top above the cover top
constexpr int AUTHOR_GAP = 2;      // title to author
constexpr int TEXT_CLEARANCE = 6;  // text to the Resume button or progress strip
constexpr int STRIP_GAP = 12;      // cover to progress strip

constexpr int cardTop() { return STATUS_HEIGHT + CARD_TOP_GAP; }
constexpr int cardHeight(const bool touch) { return touch ? CARD_HEIGHT_TOUCH : CARD_HEIGHT_BUTTONS; }
constexpr int coverTop() { return cardTop() + COVER_INSET; }
constexpr int coverHeight(const bool touch) { return cardHeight(touch) - 28 - CARD_STRIP; }

// First title line's top.
constexpr int titleTop() { return coverTop() - TITLE_RAISE; }

// Lowest y the title and author may reach: above the Resume button on touch
// boards, above the progress strip on button boards.
constexpr int textBottom(const bool touch) {
  return (touch ? coverTop() + coverHeight(touch) - RESUME_HEIGHT : coverTop() + coverHeight(touch) + STRIP_GAP) -
         TEXT_CLEARANCE;
}

// Title lines (1 to TITLE_MAX_LINES) that fit between top and bottom with the
// author under them. authorBox is AUTHOR_GAP plus the author's line height,
// or 0 with no author, when the last title line needs its full height.
constexpr int titleLines(const int top, const int bottom, const int titleLine, const int titleStep,
                         const int authorBox) {
  int lines = TITLE_MAX_LINES;
  while (lines > 1 &&
         top + (authorBox > 0 ? lines * titleStep + authorBox : (lines - 1) * titleStep + titleLine) > bottom) {
    --lines;
  }
  return lines;
}

}  // namespace pda_card
