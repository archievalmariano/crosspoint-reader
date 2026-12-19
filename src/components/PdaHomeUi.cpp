#include "PdaHomeUi.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "SuiteSerifFonts.h"
#include "components/UITheme.h"
#include "components/icons/pdaIcons.h"
#include "components/themes/modernpda/ModernPdaTheme.h"
#include "components/themes/modernpda/PdaText.h"
#include "fontIds.h"

namespace {

constexpr int SIDE = 20;
constexpr int CARD_TOP_GAP = 10;
constexpr int CARD_HEIGHT_BUTTONS = 250;
constexpr int CARD_HEIGHT_TOUCH = 280;
constexpr int CARD_STRIP = 36;
constexpr int GRID_GAP = 10;
constexpr int ICON_LABEL_GAP = 12;
constexpr int TILE_PAD = 12;
constexpr int RULE = 2;
constexpr int RESUME_HEIGHT = 40;
constexpr int RESUME_TEXT_X = 50;
constexpr int TITLE_MAX_LINES = 3;
constexpr int KICKER_STEP = 28;    // "Continue Reading" to the title
constexpr int AUTHOR_GAP = 2;      // title to author
constexpr int TEXT_CLEARANCE = 6;  // text to the Resume button or progress strip
constexpr int STRIP_GAP = 12;      // cover to progress strip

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

using pda_text::fit;
using pda_text::Fitted;
using pda_text::wrapLines;

}  // namespace

bool PdaHomeUi::appIcon(const AppId app, pda_icons::Icon& icon) {
  switch (app) {
    case AppId::Dogear:
      icon = pda_icons::Icon::Dogear;
      return true;
    case AppId::Goto:
      icon = pda_icons::Icon::Goto;
      return true;
    case AppId::OnPoint:
      icon = pda_icons::Icon::OnPoint;
      return true;
    case AppId::Calculator:
      icon = pda_icons::Icon::Calculator;
      return true;
    case AppId::Calendar:
      icon = pda_icons::Icon::Calendar;
      return true;
    case AppId::Clock:
      icon = pda_icons::Icon::Clock;
      return true;
    case AppId::None:
      break;
  }
  return false;
}

freeink::ui::BitmapRef PdaHomeUi::listIcon(const AppId app) {
  pda_icons::Icon icon;
  if (!appIcon(app, icon)) return {};
  const uint8_t* bitmap = pda_icons::bitmap(icon);
  if (!bitmap) return {};
  const auto size = static_cast<uint16_t>(pda_icons::sizeOf(icon));
  return freeink::ui::BitmapRef{bitmap, size, size, freeink::ui::BitmapFormat::Mask1, true};
}

namespace {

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
    case CellKind::More:
      return pda_icons::Icon::Apps;
    case CellKind::Service:
      return service == pda_home::Service::Plugins ? pda_icons::Icon::Plugins : pda_icons::Icon::Opds;
    case CellKind::App: {
      pda_icons::Icon icon;
      if (PdaHomeUi::appIcon(cell.app, icon)) return icon;
      break;
    }
    case CellKind::Empty:
      break;
  }
  return pda_icons::Icon::Apps;
}

// Row-major, bit 0 = ink (pdaIcons.h), in a chosen ink colour. An icon not
// built into this package draws nothing.
void drawPdaIcon(const GfxRenderer& renderer, const pda_icons::Icon icon, const int x, const int y,
                 const bool inkBlack) {
  const uint8_t* bitmap = pda_icons::bitmap(icon);
  if (!bitmap) return;
  const int size = pda_icons::sizeOf(icon);
  const int rowBytes = size / 8;
  for (int row = 0; row < size; ++row) {
    for (int col = 0; col < size; ++col) {
      const uint8_t byte = bitmap[row * rowBytes + (col >> 3)];
      if (((byte >> (7 - (col & 7))) & 1) == 0) renderer.drawPixel(x + col, y + row, inkBlack);
    }
  }
}

}  // namespace

PdaHomeUi::PdaHomeUi(GfxRenderer& renderer, const PdaHomeState& state) : renderer(renderer), state(state) {
  width = renderer.getScreenWidth();
  height = renderer.getScreenHeight();
  const int cardTop = STATUS_HEIGHT + CARD_TOP_GAP;
  const int cardHeight = state.touch ? CARD_HEIGHT_TOUCH : CARD_HEIGHT_BUTTONS;
  cardRect = Rect{12, cardTop, width - 24, cardHeight};
  const int coverHeight = cardHeight - 28 - CARD_STRIP;
  cover = Rect{SIDE + 8, cardTop + 12, coverHeight * 2 / 3, coverHeight};
  const int gridTop = cardTop + cardHeight + GRID_GAP;
  const int bottom = state.hints ? height - HINTS_HEIGHT : height;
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

int PdaHomeUi::hitTest(const int x, const int y) const {
  if (state.card && x >= cardRect.x && x < cardRect.x + cardRect.width && y >= cardRect.y &&
      y < cardRect.y + cardRect.height) {
    return pda_home::CARD;
  }
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    if (!pda_home::focusable(state.layout, cell)) continue;
    const Rect r = cellRect(cell);
    if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height) return cell;
  }
  return pda_home::NONE;
}

void PdaHomeUi::drawHeaderBand() const {
  // Status only (date and time, battery) from the shared header, over the
  // rule. Home carries no title tab: the screen itself says it is Home.
  const Rect band{0, 0, width, STATUS_HEIGHT};
  GUI.drawHeader(renderer, band, nullptr, nullptr, false);
  renderer.fillRect(0, STATUS_HEIGHT - RULE, width, RULE, true);
}

void PdaHomeUi::drawCard(const std::function<void(Rect)>& drawCover) const {
  if (state.focus == pda_home::CARD) {
    renderer.drawRoundedRect(cardRect.x, cardRect.y + 2, cardRect.width, cardRect.height - 4, 3, 12, true);
  }
  Fitted buffer;
  if (!state.card) {
    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
    const int y = cardRect.y + (cardRect.height - 2 * lineHeight) / 2;
    const int maxWidth = cardRect.width - 24;
    UITheme::drawCenteredText(renderer, cardRect, UI_12_FONT_ID, y,
                              fit(renderer, UI_12_FONT_ID, tr(STR_NO_OPEN_BOOK), maxWidth, EpdFontFamily::BOLD, buffer),
                              true, EpdFontFamily::BOLD);
    UITheme::drawCenteredText(
        renderer, cardRect, UI_10_FONT_ID, y + lineHeight,
        fit(renderer, UI_10_FONT_ID, tr(STR_START_READING), maxWidth, EpdFontFamily::REGULAR, buffer));
    return;
  }

  drawCover(cover);
  renderer.drawRect(cover.x, cover.y, cover.width, cover.height, 2, true);

  const int textX = cover.x + cover.width + 20;
  const int textWidth = width - SIDE - 12 - textX;
  int y = cover.y - 2;
  renderer.drawText(UI_10_FONT_ID, textX, y,
                    fit(renderer, UI_10_FONT_ID, tr(STR_CONTINUE_READING), textWidth, EpdFontFamily::BOLD, buffer),
                    true, EpdFontFamily::BOLD);
  y += KICKER_STEP;
  // The title takes as many lines (up to three) as fit above the author and
  // the Resume button, or above the progress strip on button boards.
  const bool hasAuthor = state.author && *state.author;
  const int titleLine = renderer.getLineHeight(TITLE_FONT);
  const int titleStep = titleLine - TITLE_LINE_TIGHTEN;
  const int authorBox = hasAuthor ? AUTHOR_GAP + renderer.getLineHeight(AUTHOR_FONT) : 0;
  const int textBottom =
      (state.touch ? cover.y + cover.height - RESUME_HEIGHT : cover.y + cover.height + STRIP_GAP) - TEXT_CLEARANCE;
  int maxLines = TITLE_MAX_LINES;
  while (maxLines > 1 &&
         y + (hasAuthor ? maxLines * titleStep + authorBox : (maxLines - 1) * titleStep + titleLine) > textBottom) {
    --maxLines;
  }
  Fitted lines[TITLE_MAX_LINES];
  const int count = wrapLines(renderer, TITLE_FONT, state.title, textWidth, EpdFontFamily::BOLD, lines, maxLines);
  for (int i = 0; i < count; ++i) {
    renderer.drawText(TITLE_FONT, textX, y, lines[i].text, true, EpdFontFamily::BOLD);
    y += titleStep;
  }
  if (hasAuthor) {
    renderer.drawText(AUTHOR_FONT, textX, y + AUTHOR_GAP,
                      fit(renderer, AUTHOR_FONT, state.author, textWidth, AUTHOR_STYLE, buffer), true, AUTHOR_STYLE);
  }

  if (state.touch) {
    // Resume button; the tap target is the whole card.
    const char* resume =
        fit(renderer, UI_12_FONT_ID, tr(STR_RESUME), textWidth - RESUME_TEXT_X - 16, EpdFontFamily::BOLD, buffer);
    if (*resume) {
      const int buttonY = cover.y + cover.height - RESUME_HEIGHT;
      const int buttonWidth = RESUME_TEXT_X + renderer.getTextWidth(UI_12_FONT_ID, resume, EpdFontFamily::BOLD) + 16;
      renderer.fillRoundedRect(textX, buttonY, buttonWidth, RESUME_HEIGHT, 9, Color::Black);
      drawPdaIcon(renderer, pda_icons::Icon::Resume, textX + 10, buttonY + 4, false);
      const int textY = buttonY + (RESUME_HEIGHT - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
      renderer.drawText(UI_12_FONT_ID, textX + RESUME_TEXT_X, textY, resume, false, EpdFontFamily::BOLD);
    }
  }

  if (state.progress >= 0) {
    // Progress strip: bar and percentage across the card.
    const int percentValue = std::clamp<int>(state.progress, 0, 100);
    const int stripY = cover.y + cover.height + STRIP_GAP;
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
  const bool selected = cell == state.focus;
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID) - 4;
  const int block = ICON_SIZE + ICON_LABEL_GAP + lineHeight;
  const int iconY = r.y + (r.height - block) / 2;
  if (selected) {
    renderer.fillRoundedRect(r.x + 3, iconY - TILE_PAD, r.width - 6, block + 2 * TILE_PAD + 2, 10, Color::Black);
  }
  drawPdaIcon(renderer, iconFor(state.layout.cells[cell], state.service), r.x + (r.width - ICON_SIZE) / 2, iconY,
              !selected);
  Fitted buffer;
  const char* label = fit(renderer, UI_12_FONT_ID, state.labels[cell], r.width - 8, EpdFontFamily::REGULAR, buffer);
  if (!*label) return;
  UITheme::drawCenteredText(renderer, Rect{r.x, 0, r.width, 0}, UI_12_FONT_ID, iconY + ICON_SIZE + ICON_LABEL_GAP,
                            label, !selected);
}

void PdaHomeUi::drawHints(const char* const hints[4], const char* resume) const {
  // Composition D: a full-width rule over four equal segments, divided, with
  // the Resume action in bold. Home owns the whole screen, so the bar can
  // clear its band. Like every theme's hints, it is drawn in portrait, under
  // the front buttons.
  const auto orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  const int barWidth = renderer.getScreenWidth();
  const int top = renderer.getScreenHeight() - HINTS_HEIGHT;
  renderer.fillRect(0, top, barWidth, HINTS_HEIGHT, false);
  renderer.fillRect(0, top, barWidth, RULE, true);
  const int segment = barWidth / 4;
  Fitted buffer;
  for (int i = 0; i < 4; ++i) {
    if (i > 0) renderer.fillRect(i * segment, top + 10, 1, HINTS_HEIGHT - 18, true);
    if (!hints[i] || !*hints[i]) continue;
    const auto style = hints[i] == resume ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    const char* label = fit(renderer, UI_10_FONT_ID, hints[i], segment - 8, style, buffer);
    UITheme::drawCenteredText(renderer, Rect{i * segment, 0, segment, 0}, UI_10_FONT_ID, top + 10, label, true, style);
  }
  renderer.setOrientation(orientation);
}

void PdaHomeUi::render(const std::function<void(Rect)>& drawCover, const char* const hints[4],
                       const char* resume) const {
  drawHeaderBand();
  drawCard(drawCover);
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    if (pda_home::focusable(state.layout, cell)) drawTile(cell);
  }
  if (state.hints && hints) drawHints(hints, resume);
}
