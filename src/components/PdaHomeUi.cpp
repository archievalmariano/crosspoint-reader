#include "PdaHomeUi.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "SuiteSerifFonts.h"
#include "components/UITheme.h"
#include "components/icons/pdaIcons.h"
#include "components/themes/modernpda/ModernPdaTheme.h"
#include "fontIds.h"

namespace {

constexpr int SIDE = 20;
constexpr int CARD_TOP_GAP = 10;
constexpr int CARD_HEIGHT_BUTTONS = 250;
constexpr int CARD_HEIGHT_TOUCH = 280;
constexpr int CARD_STRIP = 36;
constexpr int GRID_GAP = 10;
constexpr int HINTS_HEIGHT = 40;
constexpr int ICON_LABEL_GAP = 12;
constexpr int TILE_PAD = 12;
constexpr int RULE = 2;
constexpr int RESUME_HEIGHT = 40;
constexpr int RESUME_TEXT_X = 50;

// The editorial serif ships with GOTO and DOGEAR (SuiteSerifFonts); builds
// without them use the UI font for the card.
#if defined(GOTO_ENABLED) || defined(DOGEAR_ENABLED)
constexpr int TITLE_FONT = NOTOSERIF_18_FONT_ID;
constexpr int AUTHOR_FONT = NOTOSERIF_12_FONT_ID;
constexpr EpdFontFamily::Style AUTHOR_STYLE = EpdFontFamily::ITALIC;
constexpr int TITLE_LINE_TIGHTEN = 8;
#else
constexpr int TITLE_FONT = UI_12_FONT_ID;
constexpr int AUTHOR_FONT = UI_10_FONT_ID;
constexpr EpdFontFamily::Style AUTHOR_STYLE = EpdFontFamily::REGULAR;
constexpr int TITLE_LINE_TIGHTEN = 2;
#endif

// Copies a fitted string into a fixed buffer, never splitting a UTF-8 sequence.
template <size_t N>
void store(char (&out)[N], const std::string& text) {
  size_t length = std::min(text.size(), N - 1);
  while (length > 0 && length < text.size() && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) --length;
  text.copy(out, length);
  out[length] = '\0';
}

template <size_t N>
void fit(const GfxRenderer& renderer, char (&out)[N], const int font, const char* text, const int maxWidth,
         const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  out[0] = '\0';
  if (!text || !*text || maxWidth <= 0) return;
  store(out, renderer.truncatedText(font, text, maxWidth, style));
}

pda_icons::Icon iconFor(const pda_home::Cell& cell, const pda_home::Service service) {
  using pda_home::CellKind;
  switch (cell.kind) {
    case CellKind::Library:
      return pda_icons::Icon::Library;
    case CellKind::Files:
      return pda_icons::Icon::Files;
    case CellKind::Transfer:
      return pda_icons::Icon::Transfer;
    case CellKind::Settings:
      return pda_icons::Icon::Settings;
    case CellKind::Apps:
      return pda_icons::Icon::Apps;
    case CellKind::Service:
      return service == pda_home::Service::Plugins ? pda_icons::Icon::Plugins : pda_icons::Icon::Opds;
    case CellKind::App:
      switch (cell.app) {
        case AppId::Dogear:
          return pda_icons::Icon::Dogear;
        case AppId::Goto:
          return pda_icons::Icon::Goto;
        case AppId::OnPoint:
          return pda_icons::Icon::OnPoint;
        case AppId::Calculator:
          return pda_icons::Icon::Calculator;
        case AppId::Calendar:
          return pda_icons::Icon::Calendar;
        case AppId::Clock:
          return pda_icons::Icon::Clock;
        case AppId::None:
          break;
      }
      break;
    case CellKind::Empty:
      break;
  }
  return pda_icons::Icon::Apps;
}

// Same layout as GfxRenderer::drawIcon (rotated rows, bit 0 = ink), with a
// chosen ink colour. An icon not built into this package draws nothing.
void drawPdaIcon(const GfxRenderer& renderer, const pda_icons::Icon icon, const int x, const int y,
                 const bool inkBlack) {
  const uint8_t* bitmap = pda_icons::bitmap(icon);
  if (!bitmap) return;
  const int size = pda_icons::sizeOf(icon);
  const int rowBytes = size / 8;
  for (int row = 0; row < size; ++row) {
    for (int col = 0; col < size; ++col) {
      const uint8_t byte = bitmap[row * rowBytes + (col >> 3)];
      if (((byte >> (7 - (col & 7))) & 1) == 0) renderer.drawPixel(x + size - 1 - row, y + col, inkBlack);
    }
  }
}

}  // namespace

void PdaHomeUi::setFocus(const int value) {
  focus = value;
  if (focus >= 0) column = focus % pda_home::COLUMNS;
}

void PdaHomeUi::prepare(const pda_home::Layout& newLayout, const pda_home::Service newService,
                        const char* const cellLabels[pda_home::CELLS], const Book* book, const bool isTouch) {
  layout = newLayout;
  service = newService;
  touch = isTouch;
  cardPresent = book != nullptr;
  width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();

  const int cardTop = STATUS_HEIGHT + CARD_TOP_GAP;
  const int cardHeight = touch ? CARD_HEIGHT_TOUCH : CARD_HEIGHT_BUTTONS;
  cardRect = Rect{12, cardTop, width - 24, cardHeight};
  const int coverHeight = cardHeight - 28 - CARD_STRIP;
  cover = Rect{SIDE + 8, cardTop + 12, coverHeight * 2 / 3, coverHeight};
  const int gridTop = cardTop + cardHeight + GRID_GAP;
  const int bottom = touch ? height : height - HINTS_HEIGHT;
  const int left = SIDE - 6;
  gridRect = Rect{left, gridTop, width - 2 * left, bottom - gridTop - 6};
  tileWidth = gridRect.width / pda_home::COLUMNS;
  tileHeight = gridRect.height / pda_home::ROWS;
  ModernPdaTheme::homeTabSpan(renderer, Rect{0, 0, width, STATUS_HEIGHT}, tabLeft, tabRight);

  // Prepared once: render() then draws without allocating.
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    fit(renderer, labels[cell], UI_12_FONT_ID, cellLabels[cell], tileWidth - 8);
  }
  const int textX = cover.x + cover.width + 20;
  const int textWidth = width - SIDE - 12 - textX;
  fit(renderer, kicker, UI_10_FONT_ID, tr(STR_CONTINUE_READING), textWidth, EpdFontFamily::BOLD);
  progress = book ? book->progress : -1;
  titleLines = 0;
  author[0] = '\0';
  resume[0] = '\0';
  if (book) {
    const auto lines =
        renderer.wrappedText(TITLE_FONT, book->title ? book->title : "", textWidth, 2, EpdFontFamily::BOLD);
    for (const auto& line : lines) store(title[titleLines++], line);
    fit(renderer, author, AUTHOR_FONT, book->author, textWidth, AUTHOR_STYLE);
    if (touch) {
      fit(renderer, resume, UI_12_FONT_ID, tr(STR_RESUME), textWidth - RESUME_TEXT_X - 16, EpdFontFamily::BOLD);
      resumeWidth = RESUME_TEXT_X + renderer.getTextWidth(UI_12_FONT_ID, resume, EpdFontFamily::BOLD) + 16;
    }
  } else {
    fit(renderer, title[0], UI_12_FONT_ID, tr(STR_NO_OPEN_BOOK), cardRect.width - 24, EpdFontFamily::BOLD);
    fit(renderer, title[1], UI_10_FONT_ID, tr(STR_START_READING), cardRect.width - 24);
  }
}

Rect PdaHomeUi::cellRect(const int cell) const {
  const int row = cell / pda_home::COLUMNS;
  const int col = cell % pda_home::COLUMNS;
  return Rect{gridRect.x + col * tileWidth, gridRect.y + row * tileHeight, tileWidth, tileHeight};
}

int PdaHomeUi::hitTest(const int x, const int y) const {
  if (cardPresent && x >= cardRect.x && x < cardRect.x + cardRect.width && y >= cardRect.y &&
      y < cardRect.y + cardRect.height) {
    return pda_home::CARD;
  }
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    if (!pda_home::focusable(layout, cell)) continue;
    const Rect r = cellRect(cell);
    if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height) return cell;
  }
  return pda_home::NONE;
}

void PdaHomeUi::drawHeaderBand() const {
  // Status (clock, battery) comes from the shared header; the tab is ours.
  GUI.drawHeader(renderer, Rect{0, 0, width, STATUS_HEIGHT}, nullptr, nullptr, false);
  renderer.fillRect(0, STATUS_HEIGHT - RULE, width, RULE, true);
  ModernPdaTheme::drawTitleTab(renderer, tabLeft, tabRight, STATUS_HEIGHT - RULE, tr(STR_HOME_SHORTCUT));
}

void PdaHomeUi::drawCard(const std::function<void(Rect)>& drawCover) const {
  if (focus == pda_home::CARD) {
    renderer.drawRoundedRect(cardRect.x, cardRect.y + 2, cardRect.width, cardRect.height - 4, 3, 12, true);
  }
  if (!cardPresent) {
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int y = cardRect.y + (cardRect.height - 2 * lineHeight) / 2;
    UITheme::drawCenteredText(renderer, cardRect, UI_12_FONT_ID, y, title[0], true, EpdFontFamily::BOLD);
    UITheme::drawCenteredText(renderer, cardRect, UI_10_FONT_ID, y + lineHeight, title[1]);
    return;
  }

  drawCover(cover);
  renderer.drawRect(cover.x, cover.y, cover.width, cover.height, 2, true);

  const int textX = cover.x + cover.width + 20;
  int y = cover.y - 2;
  renderer.drawText(UI_10_FONT_ID, textX, y, kicker, true, EpdFontFamily::BOLD);
  y += 28;
  const int titleStep = renderer.getLineHeight(TITLE_FONT) - TITLE_LINE_TIGHTEN;
  for (int i = 0; i < titleLines; ++i) {
    renderer.drawText(TITLE_FONT, textX, y, title[i], true, EpdFontFamily::BOLD);
    y += titleStep;
  }
  if (author[0]) renderer.drawText(AUTHOR_FONT, textX, y + 2, author, true, AUTHOR_STYLE);

  if (touch && resume[0]) {
    // Resume button; the tap target is the whole card.
    const int buttonY = cover.y + cover.height - RESUME_HEIGHT;
    renderer.fillRoundedRect(textX, buttonY, resumeWidth, RESUME_HEIGHT, 9, Color::Black);
    drawPdaIcon(renderer, pda_icons::Icon::Resume, textX + 10, buttonY + 4, false);
    const int textY = buttonY + (RESUME_HEIGHT - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
    renderer.drawText(UI_12_FONT_ID, textX + RESUME_TEXT_X, textY, resume, false, EpdFontFamily::BOLD);
  }

  if (progress >= 0) {
    // Progress strip: bar and percentage across the card.
    const int percentValue = std::clamp(progress, 0, 100);
    const int stripY = cover.y + cover.height + 12;
    const int x0 = cover.x;
    const int x1 = width - SIDE - 12;
    char percent[8];
    snprintf(percent, sizeof(percent), "%d%%", percentValue);
    renderer.drawText(UI_10_FONT_ID, x1 - renderer.getTextWidth(UI_10_FONT_ID, percent, EpdFontFamily::BOLD), stripY,
                      percent, true, EpdFontFamily::BOLD);
    const int percentWidth = renderer.getTextWidth(UI_10_FONT_ID, "100%", EpdFontFamily::BOLD);
    const int barWidth = x1 - percentWidth - 12 - x0;
    const int barY = stripY + 8;
    renderer.drawRect(x0, barY, barWidth, 10, 1, true);
    renderer.fillRect(x0 + 2, barY + 2, (barWidth - 4) * percentValue / 100, 6, true);
  }
}

void PdaHomeUi::drawTile(const int cell) const {
  const Rect r = cellRect(cell);
  const bool selected = cell == focus;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID) - 4;
  const int block = ICON_SIZE + ICON_LABEL_GAP + lineHeight;
  const int iconY = r.y + (r.height - block) / 2;
  if (selected) {
    renderer.fillRoundedRect(r.x + 3, iconY - TILE_PAD, r.width - 6, block + 2 * TILE_PAD + 2, 10, Color::Black);
  }
  drawPdaIcon(renderer, iconFor(layout.cells[cell], service), r.x + (r.width - ICON_SIZE) / 2, iconY, !selected);
  if (!labels[cell][0]) return;
  const Rect labelRect{r.x, 0, r.width, 0};
  UITheme::drawCenteredText(renderer, labelRect, UI_12_FONT_ID, iconY + ICON_SIZE + ICON_LABEL_GAP, labels[cell],
                            !selected);
}

void PdaHomeUi::render(const std::function<void(Rect)>& drawCover) const {
  drawHeaderBand();
  drawCard(drawCover);
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    if (pda_home::focusable(layout, cell)) drawTile(cell);
  }
}
