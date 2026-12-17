#pragma once

#include <cstdint>
#include <functional>

#include "activities/home/HomeSlots.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;

// Fork: the Modern PDA Home (composition D): a reading card above a 3 x 3
// grid of 64 px icons. Holds Home's layout, focus and display text, so other
// themes' Home pays only for one pointer. Text is fitted once in prepare();
// render() draws without allocating (the cover comes through Home's snapshot).
class PdaHomeUi {
 public:
  struct Book {
    const char* title = nullptr;
    const char* author = nullptr;
    int progress = -1;  // percent, or -1 when unknown
  };

  explicit PdaHomeUi(GfxRenderer& renderer) : renderer(renderer) {}

  // Lays out for the board and fits every string. `labels` are the cell
  // labels; `book` is null when there is no recent book.
  void prepare(const pda_home::Layout& layout, pda_home::Service service, const char* const labels[pda_home::CELLS],
               const Book* book, bool touch);
  void render(const std::function<void(Rect)>& drawCover) const;

  const pda_home::Layout& getLayout() const { return layout; }
  pda_home::Service getService() const { return service; }
  bool hasCard() const { return cardPresent; }
  int getFocus() const { return focus; }
  // Direct moves (Left/Right, taps, restored focus) also set the column that
  // Up/Down keep.
  void setFocus(int value);
  void stepLinear(int dir) { setFocus(pda_home::stepLinear(layout, focus, dir, cardPresent)); }
  void stepRow(int dir) { focus = pda_home::stepRow(layout, focus, dir, cardPresent, column); }

  // Cover slot, for Home's snapshot and thumb height.
  Rect coverRect() const { return cover; }
  // Touch: CARD (anywhere on the card), a cell index, or NONE.
  int hitTest(int x, int y) const;

  static constexpr int STATUS_HEIGHT = 36;
  static constexpr int ICON_SIZE = 64;

 private:
  static constexpr int LABEL_BYTES = 64;
  static constexpr int LINE_BYTES = 160;

  GfxRenderer& renderer;
  pda_home::Layout layout;
  pda_home::Service service = pda_home::Service::None;
  bool touch = false;
  bool cardPresent = false;
  int focus = pda_home::NONE;
  int column = 0;
  int progress = -1;
  int titleLines = 0;
  int tabLeft = 0;
  int tabRight = 0;
  int width = 0;
  Rect cardRect;
  Rect cover;
  Rect gridRect;
  int tileWidth = 0;
  int tileHeight = 0;
  int resumeWidth = 0;
  char labels[pda_home::CELLS][LABEL_BYTES] = {};
  char kicker[LABEL_BYTES] = {};
  char resume[LABEL_BYTES] = {};
  // Title lines, or the two empty-state lines when there is no book.
  char title[2][LINE_BYTES] = {};
  char author[LINE_BYTES] = {};

  Rect cellRect(int cell) const;
  void drawHeaderBand() const;
  void drawCard(const std::function<void(Rect)>& drawCover) const;
  void drawTile(int cell) const;
};
