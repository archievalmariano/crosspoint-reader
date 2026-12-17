#pragma once

#include <cstddef>
#include <cstdint>

// Fork: maps the UI theme menu to persisted values. The menu differs by board
// (Cover Grid needs PSRAM), so positions and stored values can differ.
namespace ui_theme_choice {

// A stored value outside the known themes loads as `fallback`.
constexpr uint8_t sanitize(const uint8_t stored, const uint8_t themeCount, const uint8_t fallback) {
  return stored < themeCount ? stored : fallback;
}

// Menu index of `value`; `fallbackIndex` when the board does not offer it.
inline uint8_t indexForValue(const uint8_t* values, const size_t count, const uint8_t value,
                             const uint8_t fallbackIndex) {
  for (size_t i = 0; i < count; ++i) {
    if (values[i] == value) return static_cast<uint8_t>(i);
  }
  return fallbackIndex;
}

inline uint8_t valueForIndex(const uint8_t* values, const size_t count, const uint8_t index,
                             const uint8_t fallbackValue) {
  return index < count ? values[index] : fallbackValue;
}

}  // namespace ui_theme_choice
