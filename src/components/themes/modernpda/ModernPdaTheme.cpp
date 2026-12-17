#include "ModernPdaTheme.h"

#include <FreeInkUIGfxRenderer.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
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
  // Only an over-long title (a long translation or a large UI font) pays for the cut copy.
  std::string cut;
  if (textWidth > maxText) cut = renderer.truncatedText(UI_12_FONT_ID, title, maxText, EpdFontFamily::BOLD);
  const char* text = cut.empty() ? title : cut.c_str();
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

void ModernPdaTheme::drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                                     const char* btn4) const {
  if (buttonHintsHidden()) return;

  const GfxRenderer::Orientation orientation = renderer.getOrientation();
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);
  const int width = renderer.getScreenWidth();
  constexpr int height = ModernPdaMetrics::values.buttonHintsHeight;
  const int top = renderer.getScreenHeight() - height;
  const bool grayscale = renderer.getRenderMode() != GfxRenderer::BW && !renderer.grayPlanesAreAbsolute();
  // Zero gray-plane bits leave the monochrome bar from the base pass intact.
  renderer.fillRect(0, top, width, height, grayscale);
  if (!grayscale) {
    renderer.fillRect(0, top, width, 2, true);
    // Label centres follow the front buttons, as BaseTheme's boxes do.
    constexpr int boxWidth = 106;
    constexpr int narrow[] = {25, 130, 245, 350};
    constexpr int wide[] = {38, 154, 268, 384};
    const int* boxes = width >= 528 ? wide : narrow;
    const char* labels[] = {btn1, btn2, btn3, btn4};
    // Home's Back is Resume: the one bold hint, as in composition D.
    const char* resume = tr(STR_RESUME);
    for (int i = 0; i < 4; ++i) {
      if (i > 0) {
        const int divider = (boxes[i - 1] + boxWidth + boxes[i]) / 2;
        renderer.fillRect(divider, top + 10, 1, height - 18, true);
      }
      if (!labels[i] || !*labels[i]) continue;
      const bool bold = i == 0 && std::strcmp(labels[i], resume) == 0;
      const auto style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
      const int maxText = boxWidth - 8;
      std::string cut;
      if (renderer.getTextWidth(UI_10_FONT_ID, labels[i], style) > maxText) {
        cut = renderer.truncatedText(UI_10_FONT_ID, labels[i], maxText, style);
      }
      const char* text = cut.empty() ? labels[i] : cut.c_str();
      const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, text, style);
      const int textY = top + 2 + (height - 2 - renderer.getTextHeight(UI_10_FONT_ID)) / 2;
      renderer.drawText(UI_10_FONT_ID, boxes[i] + (boxWidth - textWidth) / 2, textY, text, true, style);
    }
  }
  renderer.setOrientation(orientation);
}
