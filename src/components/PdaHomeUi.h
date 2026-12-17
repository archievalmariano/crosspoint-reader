#pragma once

#include <functional>

#include "activities/home/HomeSlots.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;

// Fork: draws the Modern PDA Home (composition D): a reading card above a
// 3 x 3 grid of 64 px icons. Layout only; HomeActivity owns state and input.
// No heap use: the cover comes through the activity's existing snapshot.
class PdaHomeUi {
 public:
  struct Card {
    bool present = false;
    const char* title = nullptr;
    const char* author = nullptr;
    int progress = -1;  // percent, or -1 when unknown
  };
  struct Labels {
    const char* cells[pda_home::CELLS] = {};
    pda_home::Service service = pda_home::Service::None;  // which icon the service cell shows
  };

  explicit PdaHomeUi(GfxRenderer& renderer) : renderer(renderer) {}

  // Touch boards show a Resume button on the card and no resting focus;
  // button boards show button hints and focus the card by default.
  void layout(bool touch);
  // `drawCover` paints the cover into the rect it is given (from the SD thumb
  // or the snapshot); the card frames it.
  void render(const pda_home::Layout& layout, const Labels& labels, const Card& card, int focus,
              const std::function<void(Rect)>& drawCover) const;

  // Cover slot, for the activity's cover snapshot and thumb height.
  Rect coverRect() const { return cover; }
  // Touch hit-testing in screen coordinates: CARD (card or Resume), a cell
  // index, or NONE.
  int hitTest(const pda_home::Layout& layout, bool hasCard, int x, int y) const;

  static constexpr int STATUS_HEIGHT = 36;
  static constexpr int ICON_SIZE = 64;

 private:
  GfxRenderer& renderer;
  bool touch = false;
  int width = 0;
  int height = 0;
  Rect cardRect;
  Rect cover;
  Rect gridRect;
  int tileWidth = 0;
  int tileHeight = 0;

  Rect cellRect(int cell) const;
  void drawHeaderBand() const;
  void drawCard(const Card& card, bool focused, const std::function<void(Rect)>& drawCover) const;
  void drawTile(int cell, const pda_home::Cell& content, pda_home::Service service, const char* label,
                bool selected) const;
};
