#pragma once

#include <FreeInkUICore.h>

#include <cstdint>
#include <functional>

#include "activities/home/HomeSlots.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;
namespace pda_icons {
enum class Icon : uint8_t;
}

// Fork: Modern PDA Home state, held in HomeActivity (under 100 bytes, no
// allocation of its own). Strings point at storage that outlives the visit:
// translations, app labels, and Home's recent-book entry.
struct PdaHomeState {
  pda_home::Layout layout;
  pda_home::Service service = pda_home::Service::None;
  bool touch = false;
  bool hints = false;  // the front-button hint bar is shown (BaseTheme::buttonHintsHidden)
  bool card = false;   // a recent book exists
  int8_t focus = pda_home::NONE;
  int8_t column = 0;  // kept by Up/Down; set by direct moves
  int16_t progress = -1;
  const char* labels[pda_home::CELLS] = {};
  const char* title = nullptr;
  const char* author = nullptr;

  // Direct moves (Left/Right, taps, restored focus) also set the column.
  void setFocus(const int value) {
    focus = static_cast<int8_t>(value);
    if (value >= 0) column = static_cast<int8_t>(value % pda_home::COLUMNS);
  }
  void stepLinear(const int dir) { setFocus(pda_home::stepLinear(layout, focus, dir, card)); }
  void stepRow(const int dir) { focus = static_cast<int8_t>(pda_home::stepRow(layout, focus, dir, card, column)); }
};

// Fork: draws the Modern PDA Home (composition D): a reading card above a 3 x 3
// grid of 64 px icons, and its hint bar. Text is fitted on the stack while
// drawing, so a repaint allocates nothing; the cover comes through Home's
// existing snapshot.
class PdaHomeUi {
 public:
  PdaHomeUi(GfxRenderer& renderer, const PdaHomeState& state);

  // Hints are the mapped front-button labels (null or empty = none); the one
  // equal to `resume` is bold. Button boards only.
  void render(const std::function<void(Rect)>& drawCover, const char* const hints[4], const char* resume) const;

  Rect coverRect() const { return cover; }
  // Touch: CARD (anywhere on the card), a cell index, or NONE.
  int hitTest(int x, int y) const;

  // The icon art for an app (false for none).
  static bool appIcon(AppId app, pda_icons::Icon& icon);
  // An app's grid icon for a FreeInkUI list row (empty when not built in).
  // Drawn at LIST_ICON_SIZE it samples back to the approved 32 px art.
  static freeink::ui::BitmapRef listIcon(AppId app);
  static constexpr int LIST_ICON_SIZE = 32;

  static constexpr int STATUS_HEIGHT = 36;
  static constexpr int ICON_SIZE = 64;
  static constexpr int HINTS_HEIGHT = 40;

 private:
  GfxRenderer& renderer;
  const PdaHomeState& state;
  int width = 0;
  int height = 0;
  Rect cardRect;
  Rect cover;
  Rect gridRect;
  int tileWidth = 0;
  int tileHeight = 0;

  Rect cellRect(int cell) const;
  void drawHeaderBand() const;
  void drawCard(const std::function<void(Rect)>& drawCover) const;
  void drawTile(int cell) const;
  void drawHints(const char* const hints[4], const char* resume) const;
};
