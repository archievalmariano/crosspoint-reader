#pragma once

#include <string>
#include <vector>

struct EpdFontFamily {
  enum Style { REGULAR };
};
struct HalDisplay {
  enum Refresh { FULL_REFRESH, HALF_REFRESH, FAST_REFRESH };
};
class SdCardFont;

class GfxRenderer {
 public:
  enum Orientation { Portrait, LandscapeClockwise, PortraitInverted, LandscapeCounterClockwise };
  static constexpr int panelWidth = 800, panelHeight = 480;
  struct Drawn {
    int font, x, y;
    std::string text;
  };

  Orientation orientation = Portrait;
  int smallAdvance = 5, uiAdvance = 7, smallLine = 18, uiLine = 24;
  mutable std::vector<Drawn> drawn;

  Orientation getOrientation() const { return orientation; }
  bool landscape() const { return orientation == LandscapeClockwise || orientation == LandscapeCounterClockwise; }
  int getScreenWidth() const { return landscape() ? panelWidth : panelHeight; }
  int getScreenHeight() const { return landscape() ? panelHeight : panelWidth; }
  void tapToLogical(float nx, float ny, int& outX, int& outY) const;

  int getTextWidth(int font, const char* text, EpdFontFamily::Style = EpdFontFamily::REGULAR) const;
  int getLineHeight(int font) const;
  int getFontAscenderSize(int) const { return 0; }
  std::string truncatedText(int fontId, const char* text, int maxWidth,
                            EpdFontFamily::Style style = EpdFontFamily::REGULAR) const;
  void drawText(int font, int x, int y, const char* text, bool = true) const { drawn.push_back({font, x, y, text}); }
  void clearScreen() const { drawn.clear(); }
  void fillRect(int, int, int, int) const {}
  void drawRect(int, int, int, int, bool) const {}
  void drawRect(int, int, int, int, int, bool) const {}
  mutable int refreshes[3] = {};
  void displayBuffer(HalDisplay::Refresh mode) const { ++refreshes[mode]; }
  bool bindCandidateFonts(const void*, int, SdCardFont&, int, SdCardFont&) const { return true; }
  void unbindCandidateFonts(const void*) const {}
};
