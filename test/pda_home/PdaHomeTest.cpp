#include <gtest/gtest.h>

#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

#include "UiThemeChoice.h"
#include "activities/home/HomeSlots.h"
#include "components/icons/pdaIcons.h"
#include "util/PowerButtonClickInput.h"

namespace {

using pda_home::Cell;
using pda_home::CellKind;
using pda_home::Layout;
using pda_home::Service;

// Packages: which apps each one builds in and can run.
struct Package {
  const char* name;
  std::vector<AppId> apps;
};
// X4 GOTO+DOGEAR (no RTC: no Clock, no ON POINT).
const Package X4_GD{"x4-gd", {AppId::Goto, AppId::Dogear, AppId::Calculator, AppId::Calendar}};
// X4 Pro GOTO+ON POINT+DOGEAR (RTC).
const Package PRO_GPD{"pro-gpd",
                      {AppId::Goto, AppId::OnPoint, AppId::Dogear, AppId::Calculator, AppId::Calendar, AppId::Clock}};
// A build with no standalone apps.
const Package TOOLS_ONLY{"tools", {AppId::Calculator, AppId::Calendar}};

Layout layoutFor(const Package& package, const Service service) {
  const auto available = [&package](const AppId id) {
    for (const AppId app : package.apps) {
      if (app == id) return true;
    }
    return false;
  };
  return pda_home::makeLayout(available, service);
}

// Readable cell list: core kinds by name, apps by id, "-" for empty.
std::string describe(const Layout& layout) {
  std::string out;
  for (int i = 0; i < pda_home::CELLS; ++i) {
    const Cell& cell = layout.cells[i];
    if (i) out += " ";
    switch (cell.kind) {
      case CellKind::Library:
        out += "Library";
        break;
      case CellKind::Files:
        out += "Files";
        break;
      case CellKind::Transfer:
        out += "Transfer";
        break;
      case CellKind::Settings:
        out += "Settings";
        break;
      case CellKind::Apps:
        out += "Apps";
        break;
      case CellKind::Service:
        out += "Service";
        break;
      case CellKind::Empty:
        out += "-";
        break;
      case CellKind::App:
        switch (cell.app) {
          case AppId::Dogear:
            out += "DOGEAR";
            break;
          case AppId::Goto:
            out += "GOTO";
            break;
          case AppId::OnPoint:
            out += "ON_POINT";
            break;
          case AppId::Calculator:
            out += "Calculator";
            break;
          case AppId::Calendar:
            out += "Calendar";
            break;
          case AppId::Clock:
            out += "Clock";
            break;
          case AppId::None:
            out += "?";
            break;
        }
        break;
    }
  }
  return out;
}

// ---- Slot rule: the approved compositions --------------------------------

TEST(PdaHomeSlots, X4WithoutService) {
  EXPECT_EQ(describe(layoutFor(X4_GD, Service::None)),
            "Library Files Transfer DOGEAR GOTO Calculator Calendar Settings Apps");
}

TEST(PdaHomeSlots, X4WithOpdsMovesCalendarToApps) {
  EXPECT_EQ(describe(layoutFor(X4_GD, Service::Opds)),
            "Library Files Transfer DOGEAR GOTO Calculator Service Settings Apps");
}

TEST(PdaHomeSlots, ProWithoutServiceUsesCalculatorInTheSpareCell) {
  EXPECT_EQ(describe(layoutFor(PRO_GPD, Service::None)),
            "Library Files Transfer DOGEAR GOTO ON_POINT Calculator Settings Apps");
}

TEST(PdaHomeSlots, ProWithOpdsMovesCalculatorToApps) {
  EXPECT_EQ(describe(layoutFor(PRO_GPD, Service::Opds)),
            "Library Files Transfer DOGEAR GOTO ON_POINT Service Settings Apps");
}

TEST(PdaHomeSlots, PluginsTakeTheSameCellAsOpds) {
  EXPECT_EQ(describe(layoutFor(PRO_GPD, Service::Plugins)), describe(layoutFor(PRO_GPD, Service::Opds)));
  EXPECT_EQ(describe(layoutFor(X4_GD, Service::Plugins)), describe(layoutFor(X4_GD, Service::Opds)));
}

TEST(PdaHomeSlots, ToolsOnlyBuildFillsWithToolsAndLeavesAGap) {
  EXPECT_EQ(describe(layoutFor(TOOLS_ONLY, Service::None)),
            "Library Files Transfer Calculator Calendar - - Settings Apps");
  EXPECT_EQ(describe(layoutFor(TOOLS_ONLY, Service::Opds)),
            "Library Files Transfer Calculator Calendar Service - Settings Apps");
}

// ---- Slot rule: invariants across packages and services -------------------

TEST(PdaHomeSlots, InvariantsHoldForEveryPackageAndService) {
  for (const Package* package : {&X4_GD, &PRO_GPD, &TOOLS_ONLY}) {
    for (const Service service : {Service::None, Service::Opds, Service::Plugins}) {
      SCOPED_TRACE(std::string(package->name) + " service=" + std::to_string(static_cast<int>(service)));
      const Layout layout = layoutFor(*package, service);
      // Fixed cells never move.
      EXPECT_EQ(layout.cells[0].kind, CellKind::Library);
      EXPECT_EQ(layout.cells[1].kind, CellKind::Files);
      EXPECT_EQ(layout.cells[2].kind, CellKind::Transfer);
      EXPECT_EQ(layout.cells[7].kind, CellKind::Settings);
      EXPECT_EQ(layout.cells[8].kind, CellKind::Apps);
      // The service appears exactly when configured.
      EXPECT_EQ(pda_home::cellForKind(layout, CellKind::Service) >= 0, service != Service::None);
      // Each app at most once; only available apps.
      for (const AppId id :
           {AppId::Dogear, AppId::Goto, AppId::OnPoint, AppId::Calculator, AppId::Calendar, AppId::Clock}) {
        int count = 0;
        for (const Cell& cell : layout.cells) count += cell.kind == CellKind::App && cell.app == id;
        EXPECT_LE(count, 1);
        bool built = false;
        for (const AppId app : package->apps) built = built || app == id;
        if (!built) EXPECT_EQ(count, 0);
      }
    }
  }
}

TEST(PdaHomeSlots, StandaloneAppsKeepTheirCellsWhenTheServiceToggles) {
  for (const Package* package : {&X4_GD, &PRO_GPD}) {
    const Layout without = layoutFor(*package, Service::None);
    const Layout with = layoutFor(*package, Service::Opds);
    for (const AppId id : pda_home::HOME_RANK) {
      EXPECT_EQ(pda_home::cellForApp(without, id), pda_home::cellForApp(with, id));
    }
  }
}

TEST(PdaHomeSlots, StandaloneAppsFollowTheFixedHomeRankNotTheAlphabet) {
  const Layout layout = layoutFor(PRO_GPD, Service::None);
  EXPECT_LT(pda_home::cellForApp(layout, AppId::Dogear), pda_home::cellForApp(layout, AppId::Goto));
  EXPECT_LT(pda_home::cellForApp(layout, AppId::Goto), pda_home::cellForApp(layout, AppId::OnPoint));
}

// ---- Navigation -----------------------------------------------------------

TEST(PdaHomeNav, LeftRightWalkCardThenCellsAndWrap) {
  const Layout layout = layoutFor(X4_GD, Service::None);
  int focus = pda_home::CARD;
  std::vector<int> seen;
  for (int i = 0; i < 10; ++i) {
    focus = pda_home::stepLinear(layout, focus, +1, true);
    seen.push_back(focus);
  }
  EXPECT_EQ(seen, (std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, pda_home::CARD}));
  EXPECT_EQ(pda_home::stepLinear(layout, pda_home::CARD, -1, true), 8);
}

TEST(PdaHomeNav, LeftRightSkipEmptyCellsAndTheMissingCard) {
  const Layout layout = layoutFor(TOOLS_ONLY, Service::None);  // cells 5 and 6 empty
  EXPECT_EQ(pda_home::stepLinear(layout, 4, +1, false), 7);
  EXPECT_EQ(pda_home::stepLinear(layout, 8, +1, false), 0);
  EXPECT_EQ(pda_home::stepLinear(layout, 7, -1, false), 4);
}

TEST(PdaHomeNav, FirstPressFromRestLandsOnAFocusableTarget) {
  const Layout layout = layoutFor(PRO_GPD, Service::None);
  EXPECT_EQ(pda_home::stepLinear(layout, pda_home::NONE, +1, true), pda_home::CARD);
  EXPECT_EQ(pda_home::stepLinear(layout, pda_home::NONE, -1, true), 8);
  EXPECT_EQ(pda_home::stepRow(layout, pda_home::NONE, +1, true, 0), pda_home::CARD);
  EXPECT_EQ(pda_home::stepRow(layout, pda_home::NONE, -1, true, 0), 6);
}

TEST(PdaHomeNav, UpDownMoveARowInTheRememberedColumn) {
  const Layout layout = layoutFor(X4_GD, Service::None);
  const int column = 2;                                        // set by the direct move to Transfer
  int focus = pda_home::stepRow(layout, 2, +1, true, column);  // Transfer -> Calculator
  EXPECT_EQ(focus, 5);
  focus = pda_home::stepRow(layout, focus, +1, true, column);  // -> Apps
  EXPECT_EQ(focus, 8);
  focus = pda_home::stepRow(layout, focus, +1, true, column);  // wraps to the card
  EXPECT_EQ(focus, pda_home::CARD);
  focus = pda_home::stepRow(layout, focus, +1, true, column);  // leaves the card in column 2
  EXPECT_EQ(focus, 2);
  focus = pda_home::stepRow(layout, focus, -1, true, column);
  EXPECT_EQ(focus, pda_home::CARD);
}

TEST(PdaHomeNav, UpDownLandOnTheNearestFilledCellInARow) {
  const Layout layout = layoutFor(TOOLS_ONLY, Service::None);  // row 1: Calculator Calendar -
  EXPECT_EQ(pda_home::stepRow(layout, 2, +1, false, 2), 4);
}

TEST(PdaHomeNav, ASparseRowDoesNotChangeTheRememberedColumn) {
  // Codex M-06: Transfer, Down (Calendar: column 2 is empty), Down again
  // must reach Apps in column 2, not Settings.
  const Layout layout = layoutFor(TOOLS_ONLY, Service::None);
  const int column = 2;
  const int first = pda_home::stepRow(layout, 2, +1, false, column);
  EXPECT_EQ(first, 4);
  EXPECT_EQ(pda_home::stepRow(layout, first, +1, false, column), 8);
}

// ---- Origin-aware return --------------------------------------------------

// Simulates goToApps(app): which destination was issued, if any.
enum class Dest { Home, Apps, Stayed };
Dest back(pda_home::ReturnRoute& route, const AppId app, const bool homeAllocates = true,
          const bool appsAllocates = true) {
  Dest dest = Dest::Stayed;
  pda_home::returnFromApp(
      route, app,
      [&] {
        if (homeAllocates) dest = Dest::Home;
        return homeAllocates;
      },
      [&] {
        if (appsAllocates) dest = Dest::Apps;
        return appsAllocates;
      });
  return dest;
}

TEST(PdaHomeReturn, AppOpenedFromHomeReturnsToHome) {
  pda_home::ReturnRoute route;
  route.launchedFromHome(AppId::Goto);
  EXPECT_EQ(back(route, AppId::Goto), Dest::Home);
  EXPECT_FALSE(route.isFromHome());  // consumed by the return
}

TEST(PdaHomeReturn, AppOpenedFromAppsReturnsToApps) {
  pda_home::ReturnRoute route;
  route.launchedFromApps();
  EXPECT_EQ(back(route, AppId::Calendar), Dest::Apps);
}

TEST(PdaHomeReturn, HomeThenAppsThenAppReturnsToApps) {
  pda_home::ReturnRoute route;
  route.launchedFromApps();  // Home opened Apps; the app is launched from Apps
  EXPECT_EQ(back(route, AppId::Clock), Dest::Apps);
}

TEST(PdaHomeReturn, ReturnConsumesTheOriginSoALaterLauncherBackStaysInApps) {
  pda_home::ReturnRoute route;
  route.launchedFromHome(AppId::Dogear);
  EXPECT_EQ(back(route, AppId::Dogear), Dest::Home);
  EXPECT_EQ(back(route, AppId::Dogear), Dest::Apps);
}

TEST(PdaHomeReturn, ALaunchThatNeverStartedCannotRedirectAnotherApp) {
  // Codex M-02 (round 1): Home marks DOGEAR, its allocation fails, and later
  // another app (or the zero-argument Apps request) reaches goToApps.
  pda_home::ReturnRoute route;
  route.launchedFromHome(AppId::Dogear);
  EXPECT_FALSE(route.returnsToHome(AppId::None));
  EXPECT_EQ(back(route, AppId::Calendar), Dest::Apps);
}

TEST(PdaHomeReturn, AFailedReturnIsRetriedToTheSameDestination) {
  // Codex M-02 (round 2): Home, Apps and fallback Home all fail; the app stays
  // and its next Back still goes Home.
  pda_home::ReturnRoute route;
  route.launchedFromHome(AppId::Goto);
  EXPECT_EQ(back(route, AppId::Goto, false, false), Dest::Stayed);
  EXPECT_TRUE(route.isFromHome());
  EXPECT_EQ(back(route, AppId::Goto), Dest::Home);
}

TEST(PdaHomeReturn, WithoutMemoryForHomeTheReturnFallsBackToApps) {
  pda_home::ReturnRoute route;
  route.launchedFromHome(AppId::Goto);
  EXPECT_EQ(back(route, AppId::Goto, false, true), Dest::Apps);
  EXPECT_FALSE(route.isFromHome());
}

TEST(PdaHomeReturn, ReachingHomeAnotherWayDropsTheOrigin) {
  // The Home gesture, from GOTO itself or its Wi-Fi picker (goHome calls arrived()).
  pda_home::ReturnRoute route;
  route.launchedFromHome(AppId::Goto);
  route.arrived();
  EXPECT_EQ(back(route, AppId::Goto), Dest::Apps);
}

TEST(PdaHomeReturn, DefaultMeansApps) {
  pda_home::ReturnRoute route;
  EXPECT_EQ(back(route, AppId::Goto), Dest::Apps);  // other themes never mark a Home launch
}

// ---- Home's remembered entry ----------------------------------------------

TEST(PdaHomeFocus, TheLaunchedCellIsFocusedHoweverHomeIsReentered) {
  // Codex M-02 (round 2): GOTO opened from Home, left through its Wi-Fi
  // picker with the Home gesture: Home focuses GOTO's cell.
  const Layout layout = layoutFor(X4_GD, Service::None);
  const int gotoCell = pda_home::cellForApp(layout, AppId::Goto);
  ASSERT_GE(gotoCell, 0);
  pda_home::ReturnRoute route;
  route.rememberCell(layout.cells[gotoCell], Service::None);
  route.launchedFromHome(AppId::Goto);
  route.arrived();
  EXPECT_EQ(route.restoreFocus(layout, true, Service::None), gotoCell);
}

TEST(PdaHomeFocus, AnAppOpenedThroughAppsFocusesTheAppsCell) {
  const Layout layout = layoutFor(X4_GD, Service::None);
  const int appsCell = pda_home::cellForKind(layout, CellKind::Apps);
  pda_home::ReturnRoute route;
  route.rememberCell(layout.cells[appsCell], Service::None);
  route.launchedFromApps();
  EXPECT_EQ(route.restoreFocus(layout, true, Service::None), appsCell);
}

TEST(PdaHomeFocus, TheRememberedCellFollowsItsContentNotItsPosition) {
  // OPDS appears and moves Calendar to Apps: the remembered Calendar is gone.
  const Layout without = layoutFor(X4_GD, Service::None);
  const Layout with = layoutFor(X4_GD, Service::Opds);
  const int calendar = pda_home::cellForApp(without, AppId::Calendar);
  ASSERT_GE(calendar, 0);
  ASSERT_LT(pda_home::cellForApp(with, AppId::Calendar), 0);
  pda_home::ReturnRoute route;
  route.rememberCell(without.cells[calendar], Service::None);
  EXPECT_EQ(route.restoreFocus(with, true, Service::Opds), pda_home::NONE);
}

TEST(PdaHomeFocus, ARememberedServiceDoesNotMatchItsReplacement) {
  // Codex M-07 (round 3): OPDS remembered, then Plugins takes the cell.
  const Layout opds = layoutFor(X4_GD, Service::Opds);
  const Layout plugins = layoutFor(X4_GD, Service::Plugins);
  const int cell = pda_home::cellForKind(opds, CellKind::Service);
  ASSERT_GE(cell, 0);
  pda_home::ReturnRoute route;
  route.rememberCell(opds.cells[cell], Service::Opds);
  EXPECT_EQ(route.restoreFocus(opds, true, Service::Opds), cell);
  EXPECT_EQ(route.restoreFocus(plugins, true, Service::Plugins), pda_home::NONE);
}

TEST(PdaHomeFocus, TheCardIsRememberedOnlyWhileThereIsABook) {
  const Layout layout = layoutFor(X4_GD, Service::None);
  pda_home::ReturnRoute route;
  EXPECT_EQ(route.restoreFocus(layout, true, Service::None), pda_home::NONE);  // nothing yet
  route.rememberCard();
  EXPECT_EQ(route.restoreFocus(layout, true, Service::None), pda_home::CARD);
  EXPECT_EQ(route.restoreFocus(layout, false, Service::None), pda_home::NONE);
}

// ---- Input ownership: a Power click still being classified ----------------

TEST(PdaHomeInput, APowerClickIsPendingUntilItsSingleClickIsEmitted) {
  // Codex M-01 (round 3): the click is released on Apps, Home appears, and the
  // single click is emitted 500 ms later. Home arms only once nothing is pending,
  // on the frame that emits it, and skips that frame.
  PowerButtonClickInput click;
  EXPECT_EQ(click.update(1000, true, false, 50), PowerButtonClickInput::Click::None);
  EXPECT_EQ(click.update(1060, false, true, 60), PowerButtonClickInput::Click::None);
  EXPECT_TRUE(click.isPending());
  EXPECT_EQ(click.update(1300, false, false, 0), PowerButtonClickInput::Click::None);
  EXPECT_TRUE(click.isPending());
  EXPECT_EQ(click.update(1600, false, false, 0), PowerButtonClickInput::Click::Single);
  EXPECT_FALSE(click.isPending());
}

// ---- Icons: the generated header decodes to the approved pixels -----------

std::vector<std::vector<int>> readPbm(const std::string& path) {
  std::ifstream in(path);
  std::string magic;
  int w = 0;
  int h = 0;
  in >> magic >> w >> h;
  std::vector<std::vector<int>> px(h, std::vector<int>(w));
  for (auto& row : px) {
    for (auto& value : row) in >> value;
  }
  EXPECT_EQ(magic, "P1");
  return px;
}

TEST(PdaHomeIcons, HeaderDecodesToTheReferencePixelsInDrawIconLayout) {
  const char* names[] = {"library",  "files", "transfer", "dogear",  "goto",        "onpoint", "calculator",
                         "calendar", "clock", "opds",     "plugins", "preferences", "apps",    "book"};
  static_assert(sizeof(names) / sizeof(names[0]) == static_cast<int>(pda_icons::Icon::Count));
  for (int i = 0; i < static_cast<int>(pda_icons::Icon::Count); ++i) {
    SCOPED_TRACE(names[i]);
    const auto icon = static_cast<pda_icons::Icon>(i);
    const int size = pda_icons::sizeOf(icon);
    EXPECT_EQ(size, icon == pda_icons::Icon::Resume ? 32 : 64);
    const auto reference = readPbm(std::string(PDA_ICON_REFERENCE_DIR) + "/" + names[i] + ".pbm");
    ASSERT_EQ(static_cast<int>(reference.size()), size);
    const uint8_t* bitmap = pda_icons::bitmap(icon);
    ASSERT_NE(bitmap, nullptr);  // PDA_ICONS_ALL builds every icon
    // GfxRenderer::drawIcon plots bitmap (row, col) at screen (size - 1 - row, col).
    int mismatches = 0;
    int ink = 0;
    for (int row = 0; row < size; ++row) {
      for (int col = 0; col < size; ++col) {
        const bool bitInk = ((bitmap[row * (size / 8) + (col >> 3)] >> (7 - (col & 7))) & 1) == 0;
        const int u = size - 1 - row;
        const int v = col;
        mismatches += bitInk != (reference[v][u] == 1);
        ink += bitInk;
      }
    }
    EXPECT_EQ(mismatches, 0);
    EXPECT_GT(ink, 0);
  }
}

// ---- Theme setting: the production menu maps by value ---------------------

using namespace ui_theme_choice;

TEST(PdaThemeSetting, MenusPerBoard) {
  uint8_t values[THEME_COUNT];
  ASSERT_EQ(menuValues(false, values), 5u);  // X4: no Cover Grid
  EXPECT_EQ(std::vector<uint8_t>(values, values + 5),
            (std::vector<uint8_t>{CLASSIC, LYRA, LYRA_3_COVERS, ROUNDEDRAFF, MODERN_PDA}));
  ASSERT_EQ(menuValues(true, values), 6u);  // X4 Pro
  EXPECT_EQ(std::vector<uint8_t>(values, values + 6),
            (std::vector<uint8_t>{CLASSIC, LYRA, LYRA_3_COVERS, ROUNDEDRAFF, COVER_GRID, MODERN_PDA}));
}

TEST(PdaThemeSetting, EveryMenuEntryRoundTripsOnBothBoards) {
  for (const bool coverGrid : {false, true}) {
    uint8_t values[THEME_COUNT];
    const size_t count = menuValues(coverGrid, values);
    for (uint8_t index = 0; index < count; ++index) {
      const uint8_t value = valueForIndex(coverGrid, index);
      EXPECT_EQ(indexForValue(coverGrid, value), index);
      EXPECT_EQ(sanitize(value), value);  // survives a save and load
    }
    EXPECT_EQ(valueForIndex(coverGrid, static_cast<uint8_t>(count - 1)), MODERN_PDA);
  }
}

TEST(PdaThemeSetting, CoverGridSavedOnABoardWithoutPsramShowsAsLyra) {
  EXPECT_EQ(indexForValue(false, COVER_GRID), LYRA_INDEX);
  EXPECT_EQ(sanitize(COVER_GRID), COVER_GRID);  // kept on the card for a PSRAM board
}

TEST(PdaThemeSetting, UnknownValuesLoadAsLyra) {
  EXPECT_EQ(sanitize(6), LYRA);
  EXPECT_EQ(sanitize(255), LYRA);
  EXPECT_EQ(valueForIndex(true, 9), LYRA);
}

}  // namespace
