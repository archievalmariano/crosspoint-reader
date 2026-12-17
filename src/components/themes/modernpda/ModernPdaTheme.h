#pragma once

#include "components/themes/BaseTheme.h"

// Fork: the optional Modern PDA theme (composition D). Secondary screens get
// theme-compatible treatments only: a title tab on theme-drawn headers, a
// bottom rule, inverted list selection with bold titles, and a double-ruled
// popup. Its Home is drawn by PdaHomeUi. BaseTheme gains nothing.
namespace ModernPdaMetrics {
constexpr ThemeMetrics make() {
  ThemeMetrics m = BaseMetrics::values;
  m.listRowHeight = 40;
  m.listWithSubtitleRowHeight = 60;
  m.listSidePadding = 16;
  m.listSelectionStyle = 0;  // invert fill
  m.listTitleBold = true;
  m.headerUnderlineSize = 2;
  m.headerTitleAlign = 0;  // left (the title itself is drawn as a tab)
  m.menuRowHeight = 48;
  m.tabBarHeight = 44;
  m.popupFrameThickness = 2;
  m.popupMarginX = 22;
  m.popupMarginY = 18;
  m.popupTextBold = true;
  return m;
}
constexpr ThemeMetrics values = make();
}  // namespace ModernPdaMetrics

class ModernPdaTheme : public BaseTheme {
 public:
  // Status (clock, battery), the touch back button and the bottom rule come
  // from the shared header; the title is drawn as an inverted tab on the rule.
  void drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle = nullptr,
                  bool backButton = true) const override;
  Rect drawPopup(const GfxRenderer& renderer, const char* message) const override;
  // One hint bar: a full-width rule with dividers between the labels.
  void drawButtonHints(GfxRenderer& renderer, const char* btn1, const char* btn2, const char* btn3,
                       const char* btn4) const override;

  static constexpr int TAB_HEIGHT = 34;
  // Draws the title tab between `left` and `right`, its bottom edge on
  // `ruleY`. A title too wide for that span is cut with an ellipsis.
  static void drawTitleTab(const GfxRenderer& renderer, int left, int right, int ruleY, const char* title);
  // Span the Home tab may use inside a one-row status band: after the shared
  // header's clock (when shown) and before its battery.
  static void homeTabSpan(const GfxRenderer& renderer, Rect band, int& left, int& right);
};
