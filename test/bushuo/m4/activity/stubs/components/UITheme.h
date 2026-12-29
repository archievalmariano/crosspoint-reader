#pragma once

#include "GfxRenderer.h"
#include "components/HeaderBackTapTarget.h"

struct Rect {
  int x, y, width, height;
};

struct UITheme {
  static UITheme& getInstance() {
    static UITheme theme;
    return theme;
  }
  Rect getHeaderRect(const GfxRenderer& renderer) const { return {0, 30, renderer.getScreenWidth(), 58}; }
  Rect getScreenSafeArea(const GfxRenderer& renderer) const {
    return {0, 0, renderer.getScreenWidth(), renderer.getScreenHeight()};
  }
  void drawHeader(const GfxRenderer&, Rect rect, const char*, const char*, bool) const {
    HeaderBackTapTarget::set(rect.x + 11, rect.y + 5, 48, 48);
  }
};
#define GUI UITheme::getInstance()
