#include "ModernPdaTheme.h"

#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <string>
#include <vector>

#include "PdaText.h"
#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int POPUP_MAX_LINES = 3;
constexpr int TAB_TEXT_PADDING = 17;
constexpr int TAB_RADIUS = 10;
constexpr int TAB_BACK_GAP = 8;
constexpr int STATUS_GAP = 12;
constexpr int BATTERY_GLYPH_WIDTH = 16;  // BaseTheme::applyHeaderStatus
}  // namespace

void ModernPdaTheme::drawTitleTab(const GfxRenderer& renderer, const int left, const int right, const int ruleY,
                                  const char* title) {
  if (!title || !*title) return;
  const int maxWidth = right - left;
  if (maxWidth <= 2 * TAB_TEXT_PADDING) return;
  const int maxText = maxWidth - 2 * TAB_TEXT_PADDING;
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, title, EpdFontFamily::BOLD);
  pda_text::Fitted cut;
  const char* text = pda_text::fit(renderer, UI_12_FONT_ID, title, maxText, EpdFontFamily::BOLD, cut);
  if (!*text) return;
  const int width = std::min(textWidth, maxText) + 2 * TAB_TEXT_PADDING;
  const int y = ruleY - TAB_HEIGHT;
  renderer.fillRoundedRect(left, y, width, TAB_HEIGHT, TAB_RADIUS, false, true, false, false, Color::Black);
  const int textY = y + (TAB_HEIGHT - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
  renderer.drawText(UI_12_FONT_ID, left + TAB_TEXT_PADDING, textY, text, false, EpdFontFamily::BOLD);
}

void ModernPdaTheme::homeTabSpan(const GfxRenderer& renderer, const Rect band, int& left, int& right) {
  // Same props and band fitting the shared header uses, so the measured clock
  // and battery match what it draws.
  freeink::ui::HeaderProps props;
  applyHeaderStatus(renderer, props);
  const auto fitted = headerBand(renderer,
                                 freeink::ui::Rect{static_cast<int16_t>(band.x), static_cast<int16_t>(band.y),
                                                   static_cast<int16_t>(band.width), static_cast<int16_t>(band.height)},
                                 props);
  const int inset = props.status.edgeInset;
  left = band.x;
  if (props.status.clockText) {
    left = fitted.x + inset + renderer.getTextWidth(SMALL_FONT_ID, props.status.clockText) + STATUS_GAP;
  }
  int battery = BATTERY_GLYPH_WIDTH;
  if (props.status.battery.label) {
    battery += batteryPercentSpacing + renderer.getTextWidth(SMALL_FONT_ID, props.status.battery.label);
  }
  right = fitted.x + fitted.width - inset - battery - STATUS_GAP;
}

void ModernPdaTheme::drawHeader(const GfxRenderer& renderer, const Rect rect, const char* title, const char* subtitle,
                                const bool backButton) const {
  // A blank title keeps the shared header's back button and bottom rule.
  BaseTheme::drawHeader(renderer, rect, title ? " " : nullptr, subtitle, backButton);
  if (!title) return;
  const int ruleY = rect.y + rect.height - UITheme::getInstance().getMetrics().headerUnderlineSize;
  int left = rect.x;
  if (HeaderBackTapTarget::w > 0) left = HeaderBackTapTarget::x + HeaderBackTapTarget::w + TAB_BACK_GAP;
  // The subtitle shares the tab's row, right-aligned.
  int right = rect.x + rect.width - headerStatusInset();
  if (subtitle && *subtitle) {
    const int subtitleWidth =
        std::max(renderer.getTextWidth(SMALL_FONT_ID, subtitle), renderer.getTextWidth(UI_10_FONT_ID, subtitle));
    right -= subtitleWidth + STATUS_GAP;
  }
  drawTitleTab(renderer, left, right, ruleY, title);
}

Rect ModernPdaTheme::drawPopup(const GfxRenderer& renderer, const char* message) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int frame = metrics.popupFrameThickness;
  const int screenWidth = renderer.getScreenWidth();
  // A message wider than the panel wraps (up to three lines) inside the frame.
  const int maxText = screenWidth - 2 * (metrics.popupMarginX + frame + 8);
  int textWidth = renderer.getTextWidth(UI_12_FONT_ID, message, EpdFontFamily::BOLD);
  std::vector<std::string> lines;
  if (textWidth > maxText) {
    lines = renderer.wrappedText(UI_12_FONT_ID, message, maxText, POPUP_MAX_LINES, EpdFontFamily::BOLD);
    textWidth = 0;
    for (const auto& line : lines) {
      textWidth = std::max(textWidth, renderer.getTextWidth(UI_12_FONT_ID, line.c_str(), EpdFontFamily::BOLD));
    }
  }
  const int lineCount = lines.empty() ? 1 : static_cast<int>(lines.size());
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int w = textWidth + metrics.popupMarginX * 2;
  const int h = lineHeight * lineCount + metrics.popupMarginY * 2;
  const int x = (screenWidth - w) / 2;
  const int y = static_cast<int>(renderer.getScreenHeight() * metrics.popupTopOffsetRatio);

  // Double rule: a heavy outer frame and a hairline inside it.
  renderer.fillRect(x - frame, y - frame, w + frame * 2, h + frame * 2, true);
  renderer.fillRect(x, y, w, h, false);
  renderer.drawRect(x + 4, y + 4, w - 8, h - 8, true);

  const int textY = y + metrics.popupMarginY + metrics.popupTextBaselineOffsetY;
  if (lines.empty()) {
    renderer.drawText(UI_12_FONT_ID, x + (w - textWidth) / 2, textY, message, true, EpdFontFamily::BOLD);
  } else {
    for (int i = 0; i < lineCount; ++i) {
      const char* line = lines[i].c_str();
      const int lineX = x + (w - renderer.getTextWidth(UI_12_FONT_ID, line, EpdFontFamily::BOLD)) / 2;
      renderer.drawText(UI_12_FONT_ID, lineX, textY + i * lineHeight, line, true, EpdFontFamily::BOLD);
    }
  }
  renderer.displayBuffer();
  return Rect{x, y, w, h};
}
