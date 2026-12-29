#pragma once

#include <array>
#include <optional>

#include "core/Review.h"

namespace bushuo {

struct Box {
  int x = 0, y = 0, width = 0, height = 0;
  int bottom() const { return y + height; }
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + width && py < y + height; }
  bool operator==(const Box&) const = default;
};

// One line of the first-open notice, drawn in Home's free space.
inline constexpr int noticeLineHeight = 34;

struct StudyLayout {
  Box prompt;
  Box card;
  Box text;
  Box notice;
  Box hint;
  std::array<Box, 8> buttons{};
};

StudyLayout layoutStudy(Box bounds, bool landscape, Screen screen, size_t actionCount);

}  // namespace bushuo
