#include "PdaHomeUi.h"

#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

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

// Same layout as GfxRenderer::drawIcon (rotated rows, bit 0 = ink), but with
// a chosen ink colour and an optional 2:1 downsample for the 32 px original.
void drawPdaIcon(const GfxRenderer& renderer, const pda_icons::Icon icon, const int x, const int y, const bool inkBlack,
                 const bool half = false) {
  const uint8_t* bitmap = pda_icons::bitmap(icon);
  constexpr int size = pda_icons::SIZE;
  constexpr int rowBytes = size / 8;
  const int step = half ? 2 : 1;
  for (int row = 0; row < size; row += step) {
    for (int col = 0; col < size; col += step) {
      const uint8_t byte = bitmap[row * rowBytes + (col >> 3)];
      if (((byte >> (7 - (col & 7))) & 1) == 0) {
        renderer.drawPixel(x + (size - 1 - row) / step, y + col / step, inkBlack);
      }
    }
  }
}

void drawRightText(const GfxRenderer& renderer, const int font, const int right, const int y, const char* text,
                   const EpdFontFamily::Style style) {
  renderer.drawText(font, right - renderer.getTextWidth(font, text, style), y, text, true, style);
}

}  // namespace

void PdaHomeUi::layout(const bool isTouch) {
  touch = isTouch;
  width = renderer.getScreenWidth();
  height = renderer.getScreenHeight();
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
}

Rect PdaHomeUi::cellRect(const int cell) const {
  const int row = cell / pda_home::COLUMNS;
  const int col = cell % pda_home::COLUMNS;
  return Rect{gridRect.x + col * tileWidth, gridRect.y + row * tileHeight, tileWidth, tileHeight};
}

int PdaHomeUi::hitTest(const pda_home::Layout& layout, const bool hasCard, const int x, const int y) const {
  if (hasCard && x >= cardRect.x && x < cardRect.x + cardRect.width && y >= cardRect.y &&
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
  // Status (clock, battery) from the shared header; the band and its tab are ours.
  GUI.drawHeader(renderer, Rect{0, 0, width, STATUS_HEIGHT}, nullptr, nullptr, false);
  renderer.fillRect(0, STATUS_HEIGHT - RULE, width, RULE, true);
  // Keep the tab clear of a left-hand header clock.
  int tabX = 0;
  freeink::ui::HeaderProps props;
  BaseTheme::applyHeaderStatus(renderer, props);
  if (props.status.clockText) {
    const int inset = props.status.edgeInset >= 0 ? props.status.edgeInset : BaseTheme::headerStatusInset();
    tabX = inset + renderer.getTextWidth(SMALL_FONT_ID, props.status.clockText) + 12;
  }
  ModernPdaTheme::drawTitleTab(renderer, tabX, STATUS_HEIGHT - RULE, tr(STR_HOME_SHORTCUT));
}

void PdaHomeUi::drawCard(const Card& card, const bool focused, const std::function<void(Rect)>& drawCover) const {
  if (focused) {
    renderer.drawRoundedRect(cardRect.x, cardRect.y + 2, cardRect.width, cardRect.height - 4, 3, 12, true);
  }
  if (!card.present) {
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int y = cardRect.y + (cardRect.height - 2 * lineHeight) / 2;
    UITheme::drawCenteredText(renderer, cardRect, UI_12_FONT_ID, y, tr(STR_NO_OPEN_BOOK), true, EpdFontFamily::BOLD);
    UITheme::drawCenteredText(renderer, cardRect, UI_10_FONT_ID, y + lineHeight, tr(STR_START_READING));
    return;
  }

  drawCover(cover);
  renderer.drawRect(cover.x, cover.y, cover.width, cover.height, 2, true);

  const int textX = cover.x + cover.width + 20;
  const int maxWidth = width - SIDE - 12 - textX;
  int y = cover.y - 2;
  renderer.drawText(UI_10_FONT_ID, textX, y, tr(STR_CONTINUE_READING), true, EpdFontFamily::BOLD);
  y += 28;

  const int titleStep = renderer.getLineHeight(TITLE_FONT) - TITLE_LINE_TIGHTEN;
  const auto lines = renderer.wrappedText(TITLE_FONT, card.title ? card.title : "", maxWidth, 2, EpdFontFamily::BOLD);
  for (const auto& line : lines) {
    renderer.drawText(TITLE_FONT, textX, y, line.c_str(), true, EpdFontFamily::BOLD);
    y += titleStep;
  }
  if (card.author && *card.author) {
    const auto author = renderer.wrappedText(AUTHOR_FONT, card.author, maxWidth, 1, AUTHOR_STYLE);
    if (!author.empty()) renderer.drawText(AUTHOR_FONT, textX, y + 2, author.front().c_str(), true, AUTHOR_STYLE);
  }

  if (touch) {
    // Resume button: the tap target is the whole card.
    const char* resume = tr(STR_RESUME);
    const int buttonY = cover.y + cover.height - 40;
    const int buttonWidth = 50 + renderer.getTextWidth(UI_12_FONT_ID, resume, EpdFontFamily::BOLD) + 16;
    renderer.fillRoundedRect(textX, buttonY, buttonWidth, 40, 9, Color::Black);
    drawPdaIcon(renderer, pda_icons::Icon::Resume, textX + 10, buttonY + 4, false, true);
    const int textY = buttonY + (40 - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
    renderer.drawText(UI_12_FONT_ID, textX + 50, textY, resume, false, EpdFontFamily::BOLD);
  }

  if (card.progress >= 0) {
    // Progress strip: bar and percentage across the card's full width.
    const int stripY = cover.y + cover.height + 12;
    const int x0 = cover.x;
    const int x1 = width - SIDE - 12;
    char percent[8];
    snprintf(percent, sizeof(percent), "%d%%", std::clamp(card.progress, 0, 100));
    drawRightText(renderer, UI_10_FONT_ID, x1, stripY, percent, EpdFontFamily::BOLD);
    const int percentWidth = renderer.getTextWidth(UI_10_FONT_ID, "100%", EpdFontFamily::BOLD);
    const int barWidth = x1 - percentWidth - 12 - x0;
    const int barY = stripY + 8;
    renderer.drawRect(x0, barY, barWidth, 10, 1, true);
    renderer.fillRect(x0 + 2, barY + 2, (barWidth - 4) * std::clamp(card.progress, 0, 100) / 100, 6, true);
  }
}

void PdaHomeUi::drawTile(const int cell, const pda_home::Cell& content, const pda_home::Service service,
                         const char* label, const bool selected) const {
  const Rect r = cellRect(cell);
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID) - 4;
  const int block = ICON_SIZE + ICON_LABEL_GAP + lineHeight;
  const int iconY = r.y + (r.height - block) / 2;
  if (selected) {
    renderer.fillRoundedRect(r.x + 3, iconY - TILE_PAD, r.width - 6, block + 2 * TILE_PAD + 2, 10, Color::Black);
  }
  drawPdaIcon(renderer, iconFor(content, service), r.x + (r.width - ICON_SIZE) / 2, iconY, !selected);
  if (!label) return;
  // One line; a label too wide for the tile is cut by wrappedText's ellipsis.
  const auto lines = renderer.wrappedText(UI_12_FONT_ID, label, r.width - 8, 1);
  if (lines.empty()) return;
  const Rect labelRect{r.x, 0, r.width, 0};
  UITheme::drawCenteredText(renderer, labelRect, UI_12_FONT_ID, iconY + ICON_SIZE + ICON_LABEL_GAP,
                            lines.front().c_str(), !selected);
}

void PdaHomeUi::render(const pda_home::Layout& layout, const Labels& labels, const Card& card, const int focus,
                       const std::function<void(Rect)>& drawCover) const {
  drawHeaderBand();
  drawCard(card, focus == pda_home::CARD, drawCover);
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    if (!pda_home::focusable(layout, cell)) continue;
    drawTile(cell, layout.cells[cell], labels.service, labels.cells[cell], cell == focus);
  }
}
