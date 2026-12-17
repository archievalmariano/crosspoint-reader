#pragma once

#include <cstddef>
#include <cstdint>

// Fork: maps the UI theme menu to persisted values. The menu differs by board
// (Cover Grid needs PSRAM), so positions and stored values can differ.
// Host-testable: CrossPointSettings.cpp asserts these match its UI_THEME enum.
namespace ui_theme_choice {

constexpr uint8_t CLASSIC = 0;
constexpr uint8_t LYRA = 1;
constexpr uint8_t LYRA_3_COVERS = 2;
constexpr uint8_t ROUNDEDRAFF = 3;
constexpr uint8_t COVER_GRID = 4;
constexpr uint8_t MODERN_PDA = 5;
constexpr uint8_t THEME_COUNT = 6;
// Lyra's position in every menu.
constexpr uint8_t LYRA_INDEX = 1;

// Stored values in menu order; returns the count. Cover Grid only with PSRAM;
// Modern PDA last, on every board.
inline size_t menuValues(const bool coverGrid, uint8_t (&values)[THEME_COUNT]) {
  size_t count = 0;
  values[count++] = CLASSIC;
  values[count++] = LYRA;
  values[count++] = LYRA_3_COVERS;
  values[count++] = ROUNDEDRAFF;
  if (coverGrid) values[count++] = COVER_GRID;
  values[count++] = MODERN_PDA;
  return count;
}

// A stored value outside the known themes loads as Lyra.
constexpr uint8_t sanitize(const uint8_t stored) { return stored < THEME_COUNT ? stored : LYRA; }

// Menu index of `value`; Lyra's index when the board does not offer it.
inline uint8_t indexForValue(const bool coverGrid, const uint8_t value) {
  uint8_t values[THEME_COUNT];
  const size_t count = menuValues(coverGrid, values);
  for (size_t i = 0; i < count; ++i) {
    if (values[i] == value) return static_cast<uint8_t>(i);
  }
  return LYRA_INDEX;
}

inline uint8_t valueForIndex(const bool coverGrid, const uint8_t index) {
  uint8_t values[THEME_COUNT];
  const size_t count = menuValues(coverGrid, values);
  return index < count ? values[index] : LYRA;
}

}  // namespace ui_theme_choice
