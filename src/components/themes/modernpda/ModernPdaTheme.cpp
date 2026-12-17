#include "ModernPdaTheme.h"

#include <GfxRenderer.h>

#include <algorithm>

#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int TAB_TEXT_PADDING = 17;
constexpr int TAB_RADIUS = 10;
constexpr int TAB_BACK_GAP = 8;
}  // namespace

void ModernPdaTheme::drawTitleTab(const GfxRenderer& renderer, const int x, const int ruleY, const char* title) {
  if (!title || !*title) return;
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, title, EpdFontFamily::BOLD);
  const int maxWidth = renderer.getScreenWidth() - x - 90;  // keep clear of the battery
  const int width = std::min(textWidth + 2 * TAB_TEXT_PADDING, std::max(0, maxWidth));
  if (width <= 0) return;
  const int y = ruleY - TAB_HEIGHT;
  renderer.fillRoundedRect(x, y, width, TAB_HEIGHT, TAB_RADIUS, false, true, false, false, Color::Black);
  const int textY = y + (TAB_HEIGHT - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
  renderer.drawText(UI_12_FONT_ID, x + TAB_TEXT_PADDING, textY, title, false, EpdFontFamily::BOLD);
}

void ModernPdaTheme::drawHeader(const GfxRenderer& renderer, const Rect rect, const char* title, const char* subtitle,
                                const bool backButton) const {
  // A blank title keeps the shared header's back button and bottom rule.
  BaseTheme::drawHeader(renderer, rect, title ? " " : nullptr, subtitle, backButton);
  if (!title) return;
  const int ruleY = rect.y + rect.height - UITheme::getInstance().getMetrics().headerUnderlineSize;
  int x = rect.x;
  if (HeaderBackTapTarget::w > 0) x = HeaderBackTapTarget::x + HeaderBackTapTarget::w + TAB_BACK_GAP;
  drawTitleTab(renderer, x, ruleY, title);
}

Rect ModernPdaTheme::drawPopup(const GfxRenderer& renderer, const char* message) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int frame = metrics.popupFrameThickness;
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, message, EpdFontFamily::BOLD);
  const int textHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int w = textWidth + metrics.popupMarginX * 2;
  const int h = textHeight + metrics.popupMarginY * 2;
  const int x = (renderer.getScreenWidth() - w) / 2;
  const int y = static_cast<int>(renderer.getScreenHeight() * metrics.popupTopOffsetRatio);

  // Double rule: a heavy outer frame and a hairline inside it.
  renderer.fillRect(x - frame, y - frame, w + frame * 2, h + frame * 2, true);
  renderer.fillRect(x, y, w, h, false);
  renderer.drawRect(x + 4, y + 4, w - 8, h - 8, true);

  const int textX = x + (w - textWidth) / 2;
  const int textY = y + metrics.popupMarginY + metrics.popupTextBaselineOffsetY;
  renderer.drawText(UI_12_FONT_ID, textX, textY, message, true, EpdFontFamily::BOLD);
  renderer.displayBuffer();
  return Rect{x, y, w, h};
}
