#include "StudyLayout.h"

#include <algorithm>

namespace bushuo {
namespace {
constexpr int gap = 9;
constexpr int controlHeight = 54;
constexpr int statusHeight = 22;

Box cell(Box row, int index, int count) {
  const int usable = row.width - (count - 1) * gap;
  const int x = row.x + usable * index / count + index * gap;
  return {x, row.y, usable * (index + 1) / count - usable * index / count, row.height};
}

void row(StudyLayout& out, Box bounds, size_t first, size_t count) {
  for (size_t i = 0; i < count; ++i)
    out.buttons[first + i] = cell(bounds, static_cast<int>(i), static_cast<int>(count));
}
}  // namespace

StudyLayout layoutStudy(Box b, bool landscape, Screen screen, size_t actionCount) {
  StudyLayout out;
  const auto n = std::min(actionCount, out.buttons.size());
  const int bottom = b.bottom() - 2 * statusHeight - gap;
  out.notice = {b.x, bottom + gap, b.width, statusHeight};
  out.hint = {b.x, out.notice.bottom(), b.width, statusHeight};
  out.text = {b.x, b.y, b.width, bottom - b.y};
  if (screen == Screen::About) {
    // About does not draw a separate candidate notice; reclaim that row.
    out.text.height = out.hint.y - gap - b.y;
    return out;
  }
  if (screen == Screen::Home) {
    // Continue, when present, is a dedicated first row. Use the remaining grid for modes and secondary actions.
    const bool resume = n == 5;
    const int columns = landscape ? 2 : 1;
    const int height = landscape ? 62 : 78;
    if (resume) out.buttons[0] = {b.x, b.y, b.width, height};
    for (size_t i = resume; i < n; ++i) {
      const int index = static_cast<int>(i) - resume;
      const int y = b.y + (static_cast<int>(resume) + index / columns) * (height + gap);
      out.buttons[i] = cell({b.x, y, b.width, height}, index % columns, columns);
    }
    if (n) out.text.y = out.buttons[n - 1].bottom() + gap;
    out.text.height = bottom - out.text.y;
    return out;
  }

  if (screen == Screen::Question || screen == Screen::Answer) {
    Box commands{b.x, bottom, b.width, controlHeight};
    if (landscape) {
      const int width = b.width * 55 / 100;
      out.text.width = width;
      commands.x = b.x + width + 2 * gap;
      commands.width = b.width - width - 2 * gap;
    }
    out.prompt = {b.x, b.y, out.text.width, 30};
    out.card = {b.x, b.y + 36, out.text.width, landscape ? 106 : 134};
    out.text.y = out.card.bottom() + gap;
    if (screen == Screen::Question) {
      commands.y = landscape ? b.y + 50 : out.text.y + 75;
      for (size_t i = 0; i < n; ++i) {
        out.buttons[i] = commands;
        commands.y += controlHeight + gap;
      }
    } else {
      commands.y = landscape ? b.y + 44 : bottom - 3 * controlHeight - 2 * gap;
      row(out, commands, 0, std::min(n, size_t{3}));
      commands.y += controlHeight + gap;
      if (n > 3) out.buttons[3] = commands;
      commands.y += controlHeight + gap;
      if (n > 4) row(out, commands, 4, n - 4);
    }
    const int textBottom = landscape || screen == Screen::Question ? bottom : out.buttons[0].y - gap;
    out.text.height = textBottom - out.text.y;
    return out;
  }

  if (n) {
    const int actionY = bottom - controlHeight;
    row(out, {b.x, actionY, b.width, controlHeight}, 0, n);
    out.text.height = actionY - gap - b.y;
  }
  return out;
}

}  // namespace bushuo
