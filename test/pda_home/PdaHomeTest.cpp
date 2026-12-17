#include <gtest/gtest.h>

#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

#include "UiThemeChoice.h"
#include "activities/home/HomeSlots.h"
#include "components/icons/pdaIcons.h"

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
  int column = 0;
  EXPECT_EQ(pda_home::stepRow(layout, pda_home::NONE, +1, true, column), pda_home::CARD);
}

TEST(PdaHomeNav, UpDownMoveARowAndRememberTheColumn) {
  const Layout layout = layoutFor(X4_GD, Service::None);
  int column = 0;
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
  int column = 2;
  EXPECT_EQ(pda_home::stepRow(layout, 2, +1, false, column), 4);
}

// ---- Origin-aware return --------------------------------------------------

TEST(PdaHomeReturn, AppOpenedFromHomeReturnsToHomeFocusedOnIt) {
  pda_home::ReturnRoute route;
  route.launchedFromHome();
  EXPECT_TRUE(route.returnToHome(AppId::Goto));
  EXPECT_EQ(route.takeHomeFocus(), AppId::Goto);
  EXPECT_EQ(route.takeHomeFocus(), AppId::None);  // consumed
}

TEST(PdaHomeReturn, AppOpenedFromAppsReturnsToApps) {
  pda_home::ReturnRoute route;
  route.launchedFromApps();
  EXPECT_FALSE(route.returnToHome(AppId::Calendar));
  EXPECT_EQ(route.takeHomeFocus(), AppId::None);
}

TEST(PdaHomeReturn, HomeThenAppsThenAppReturnsToApps) {
  pda_home::ReturnRoute route;
  route.launchedFromApps();  // Home -> Apps
  route.launchedFromApps();  // Apps -> app
  EXPECT_FALSE(route.returnToHome(AppId::Clock));
}

TEST(PdaHomeReturn, ReturnConsumesTheOriginSoALaterLauncherBackStaysInApps) {
  pda_home::ReturnRoute route;
  route.launchedFromHome();
  EXPECT_TRUE(route.returnToHome(AppId::Dogear));
  EXPECT_FALSE(route.returnToHome(AppId::Dogear));
}

TEST(PdaHomeReturn, DefaultAndResetMeanApps) {
  pda_home::ReturnRoute route;
  EXPECT_FALSE(route.returnToHome(AppId::Goto));  // other themes never mark a Home launch
  route.launchedFromHome();
  route.reset();  // e.g. the Home gesture went Home directly
  EXPECT_FALSE(route.returnToHome(AppId::Goto));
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
  constexpr int size = pda_icons::SIZE;
  for (int i = 0; i < static_cast<int>(pda_icons::Icon::Count); ++i) {
    SCOPED_TRACE(names[i]);
    const auto reference = readPbm(std::string(PDA_ICON_REFERENCE_DIR) + "/" + names[i] + ".pbm");
    ASSERT_EQ(static_cast<int>(reference.size()), size);
    const uint8_t* bitmap = pda_icons::bitmap(static_cast<pda_icons::Icon>(i));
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

// ---- Theme setting: persisted values map by value, not menu position -------

// Persisted values (CrossPointSettings::UI_THEME): append-only.
constexpr uint8_t CLASSIC = 0, LYRA = 1, LYRA_3 = 2, RAFF = 3, COVER_GRID = 4, MODERN_PDA = 5, THEME_COUNT = 6;
// Menus as SettingsList builds them: without PSRAM (X4) and with it (X4 Pro).
constexpr uint8_t MENU_NO_PSRAM[] = {CLASSIC, LYRA, LYRA_3, RAFF, MODERN_PDA};
constexpr uint8_t MENU_PSRAM[] = {CLASSIC, LYRA, LYRA_3, RAFF, COVER_GRID, MODERN_PDA};

TEST(PdaThemeSetting, ModernPdaRoundTripsOnBothBoards) {
  for (const auto& menu : {std::vector<uint8_t>(std::begin(MENU_NO_PSRAM), std::end(MENU_NO_PSRAM)),
                           std::vector<uint8_t>(std::begin(MENU_PSRAM), std::end(MENU_PSRAM))}) {
    for (uint8_t index = 0; index < menu.size(); ++index) {
      const uint8_t value = ui_theme_choice::valueForIndex(menu.data(), menu.size(), index, LYRA);
      EXPECT_EQ(ui_theme_choice::indexForValue(menu.data(), menu.size(), value, 1), index);
      EXPECT_EQ(ui_theme_choice::sanitize(value, THEME_COUNT, LYRA), value);  // survives a save and load
    }
    // The last entry is Modern PDA on both boards, stored as 5.
    EXPECT_EQ(ui_theme_choice::valueForIndex(menu.data(), menu.size(), menu.size() - 1, LYRA), MODERN_PDA);
  }
}

TEST(PdaThemeSetting, CoverGridSavedOnABoardWithoutPsramShowsAsLyra) {
  EXPECT_EQ(ui_theme_choice::indexForValue(MENU_NO_PSRAM, 5, COVER_GRID, 1), 1);
}

TEST(PdaThemeSetting, UnknownStoredValuesLoadAsLyra) {
  EXPECT_EQ(ui_theme_choice::sanitize(6, THEME_COUNT, LYRA), LYRA);
  EXPECT_EQ(ui_theme_choice::sanitize(255, THEME_COUNT, LYRA), LYRA);
  EXPECT_EQ(ui_theme_choice::valueForIndex(MENU_PSRAM, 6, 9, LYRA), LYRA);
}

}  // namespace
