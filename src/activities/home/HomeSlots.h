#pragma once

// Modern PDA Home (composition D): the 3 x 3 slot rule, button navigation and
// origin-aware return. Pure and device-free so the host tests pin it exactly.
//
// Slot rule (approved 17 Dec 2026):
//   cells 0-2  Library, Files, Transfer (always)
//   cells 3-6  standalone apps by fixed home rank (DOGEAR, GOTO, ON POINT;
//              future apps append, never alphabetical), at most four
//   spare 3-6  Tools by priority (Calculator, Calendar, Clock); the optional
//              service slot (OPDS, or Plugins) takes the last spare cell
//   cell 7     Settings (always)
//   cell 8     More: the launcher, listing only the apps not on Home; left
//              empty when every available app is on Home (refined 19 Dec 2026)

#include <cstdint>

#include "activities/apps/AppRegistry.h"

namespace pda_home {

constexpr int COLUMNS = 3;
constexpr int ROWS = 3;
constexpr int CELLS = COLUMNS * ROWS;
constexpr int FLEX_FIRST = 3;
constexpr int FLEX_CELLS = 4;

// Fixed home rank for standalone apps. Future apps append here.
constexpr AppId HOME_RANK[] = {AppId::Dogear, AppId::Goto, AppId::OnPoint};
// Tools priority for spare cells.
#ifdef BUSHUO_ENABLED
// The candidate has Calculator's cell. Calculator is last, so More lists it.
constexpr AppId TOOL_PRIORITY[] = {AppId::Bushuo, AppId::Calendar, AppId::Clock, AppId::Calculator};
#else
constexpr AppId TOOL_PRIORITY[] = {AppId::Calculator, AppId::Calendar, AppId::Clock};
#endif
// Standalone apps never fill every spare cell, so a configured service always
// has a cell on Home (More lists apps only).
static_assert(sizeof(HOME_RANK) / sizeof(HOME_RANK[0]) < FLEX_CELLS, "the service needs a spare cell");

enum class CellKind : uint8_t { Empty, Library, Files, Transfer, App, Service, Settings, More };
// The optional service slot: Plugins while the plugin system is enabled,
// otherwise OPDS when a server is configured (same rule as the classic Home).
enum class Service : uint8_t { None, Opds, Plugins };

inline Service serviceFor(const bool pluginsEnabled, const bool hasOpdsServers) {
  if (pluginsEnabled) return Service::Plugins;
  return hasOpdsServers ? Service::Opds : Service::None;
}

struct Cell {
  CellKind kind = CellKind::Empty;
  AppId app = AppId::None;  // for CellKind::App
};

struct Layout {
  Cell cells[CELLS];
};

inline int cellForApp(const Layout& layout, const AppId id) {
  if (id == AppId::None) return -1;
  for (int i = 0; i < CELLS; ++i) {
    if (layout.cells[i].kind == CellKind::App && layout.cells[i].app == id) return i;
  }
  return -1;
}

inline bool onHome(const Layout& layout, const AppId id) { return cellForApp(layout, id) >= 0; }

// `available(id)` says whether the app is built in and runnable on this board.
template <typename IsAvailable>
inline Layout makeLayout(IsAvailable available, const Service service) {
  Layout layout;
  layout.cells[0].kind = CellKind::Library;
  layout.cells[1].kind = CellKind::Files;
  layout.cells[2].kind = CellKind::Transfer;
  layout.cells[7].kind = CellKind::Settings;

  int next = FLEX_FIRST;
  const int end = FLEX_FIRST + FLEX_CELLS;
  for (const AppId id : HOME_RANK) {
    if (next >= end) break;
    if (!available(id)) continue;
    layout.cells[next].kind = CellKind::App;
    layout.cells[next].app = id;
    ++next;
  }
  const int serviceCells = service == Service::None ? 0 : 1;
  for (const AppId id : TOOL_PRIORITY) {
    if (next >= end - serviceCells) break;
    if (!available(id)) continue;
    layout.cells[next].kind = CellKind::App;
    layout.cells[next].app = id;
    ++next;
  }
  if (serviceCells && next < end) {
    layout.cells[next].kind = CellKind::Service;
    ++next;
  }
  // More only when it has something to list.
  bool left = false;
  for (const AppId id : HOME_RANK) left = left || (available(id) && !onHome(layout, id));
  for (const AppId id : TOOL_PRIORITY) left = left || (available(id) && !onHome(layout, id));
  if (left) layout.cells[8].kind = CellKind::More;
  return layout;
}

inline int cellForKind(const Layout& layout, const CellKind kind) {
  for (int i = 0; i < CELLS; ++i) {
    if (layout.cells[i].kind == kind) return i;
  }
  return -1;
}

// ---- Button navigation --------------------------------------------------
// Focus is CARD (the reading card above row 1), NONE (touch boards at rest:
// no resting focus), or a cell index 0..8. Empty cells are never focused.
constexpr int CARD = -1;
constexpr int NONE = -2;

inline bool focusable(const Layout& layout, const int cell) {
  return cell >= 0 && cell < CELLS && layout.cells[cell].kind != CellKind::Empty;
}

// Left/Right: step through card, then cells 0..8, wrapping; empty cells skipped.
inline int stepLinear(const Layout& layout, const int focus, const int dir, const bool hasCard) {
  // Positions: 0 = card, 1..9 = cells 0..8.
  constexpr int POSITIONS = CELLS + 1;
  // From rest (NONE) the first press lands on the first target in that direction.
  int pos = focus >= 0 ? focus + 1 : 0;
  if (focus == NONE && dir > 0) pos = POSITIONS - 1;
  for (int i = 0; i < POSITIONS; ++i) {
    pos = (pos + dir + POSITIONS) % POSITIONS;
    if (pos == 0) {
      if (hasCard) return CARD;
      continue;
    }
    if (focusable(layout, pos - 1)) return pos - 1;
  }
  return focus;
}

// Up/Down: move a row in the remembered `column`, which the caller sets from
// direct moves (Left/Right, taps, restored focus) only, so a detour through a
// sparse row doesn't change it. The card sits above row 1 and spans all
// columns. Wraps vertically.
inline int stepRow(const Layout& layout, const int focus, const int dir, const bool hasCard, const int column) {
  // Rows: 0 = card, 1..3 = grid rows.
  constexpr int ROW_POSITIONS = ROWS + 1;
  int row;
  if (focus == CARD) {
    row = 0;
  } else if (focus >= 0) {
    row = focus / COLUMNS + 1;
  } else {
    // From rest: Down enters at the top (card, else row 1), Up at the bottom row.
    row = dir > 0 ? ROW_POSITIONS - 1 : 0;
  }
  for (int i = 0; i < ROW_POSITIONS; ++i) {
    row = (row + dir + ROW_POSITIONS) % ROW_POSITIONS;
    if (row == 0) {
      if (hasCard) return CARD;
      continue;
    }
    const int base = (row - 1) * COLUMNS;
    if (focusable(layout, base + column)) return base + column;
    // Same row, nearest focusable column (an empty spare cell).
    for (int d = 1; d < COLUMNS; ++d) {
      if (column - d >= 0 && focusable(layout, base + column - d)) return base + column - d;
      if (column + d < COLUMNS && focusable(layout, base + column + d)) return base + column + d;
    }
  }
  return focus;
}

// ---- Origin-aware return ------------------------------------------------
// An app opened from Home returns to Home; one opened from Apps returns to
// Apps. Every app already leaves through ActivityManager::goToApps(<its id>),
// so only that call consults the destination. Home also remembers its own
// last-selected entry, restored however Home is re-entered.
class ReturnRoute {
 public:
  // Home records which app it launched. Apps clears it.
  void launchedFromHome(const AppId app) { homeApp = app; }
  void launchedFromApps() { homeApp = AppId::None; }
  // True when goToApps(app) should go to Home instead: only for the app Home
  // launched, so a launch that never started cannot redirect another. Does
  // not consume: call arrived() once the transition is actually issued.
  bool returnsToHome(const AppId app) const { return app != AppId::None && app == homeApp; }
  void arrived() { homeApp = AppId::None; }
  bool isFromHome() const { return homeApp != AppId::None; }

  // Home's last-selected entry: a cell's content, the card, or none.
  void rememberCard() {
    remembered = Remembered::Card;
    cell = Cell{};
  }
  // `service` is Home's service, so a remembered OPDS cell doesn't match Plugins.
  void rememberCell(const Cell& value, const Service service) {
    remembered = Remembered::Cell;
    cell = value;
    cellService = value.kind == CellKind::Service ? service : Service::None;
  }
  // The entry's index in `layout`, CARD, or NONE when nothing is remembered or
  // the entry is no longer on Home (e.g. the service changed).
  int restoreFocus(const Layout& layout, const bool hasCard, const Service service) const {
    if (remembered == Remembered::Card) return hasCard ? CARD : NONE;
    if (remembered != Remembered::Cell) return NONE;
    if (cell.kind == CellKind::Service && cellService != service) return NONE;
    for (int i = 0; i < CELLS; ++i) {
      if (layout.cells[i].kind == cell.kind && layout.cells[i].app == cell.app) return i;
    }
    return NONE;
  }

 private:
  enum class Remembered : uint8_t { Nothing, Card, Cell };
  AppId homeApp = AppId::None;
  Remembered remembered = Remembered::Nothing;
  Cell cell{};
  Service cellService = Service::None;
};

// goToApps(app): an app's top-level Back. Each attempt returns true once its
// transition is issued. The origin is consumed only then, so a failed return
// (no memory) is retried the same way by the next Back.
template <typename ToHome, typename ToApps>
bool returnFromApp(ReturnRoute& route, const AppId app, ToHome&& toHome, ToApps&& toApps) {
  if ((route.returnsToHome(app) && toHome()) || toApps()) {
    route.arrived();
    return true;
  }
  return false;
}

}  // namespace pda_home
