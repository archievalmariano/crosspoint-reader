#include <gtest/gtest.h>

#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

#include "UiThemeChoice.h"
#include "activities/home/HomeSlots.h"
#include "components/icons/pdaIcons.h"
#include "components/themes/modernpda/PdaCardLayout.h"
#include "components/themes/modernpda/PdaTextCore.h"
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
      case CellKind::More:
        out += "More";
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

// Navigation tests use a full bottom row whatever the package leaves in More.
Layout withMore(Layout layout) {
  layout.cells[8].kind = CellKind::More;
  return layout;
}

// ---- Slot rule: the approved compositions --------------------------------

TEST(PdaHomeSlots, X4WithoutServiceHasEveryAppOnHomeSoNoMore) {
  EXPECT_EQ(describe(layoutFor(X4_GD, Service::None)),
            "Library Files Transfer DOGEAR GOTO Calculator Calendar Settings -");
}

TEST(PdaHomeSlots, X4WithOpdsMovesCalendarToMore) {
  EXPECT_EQ(describe(layoutFor(X4_GD, Service::Opds)),
            "Library Files Transfer DOGEAR GOTO Calculator Service Settings More");
}

TEST(PdaHomeSlots, ProWithoutServiceUsesCalculatorInTheSpareCell) {
  EXPECT_EQ(describe(layoutFor(PRO_GPD, Service::None)),
            "Library Files Transfer DOGEAR GOTO ON_POINT Calculator Settings More");
}

TEST(PdaHomeSlots, ProWithOpdsMovesCalculatorToMore) {
  EXPECT_EQ(describe(layoutFor(PRO_GPD, Service::Opds)),
            "Library Files Transfer DOGEAR GOTO ON_POINT Service Settings More");
}

TEST(PdaHomeSlots, PluginsTakeTheSameCellAsOpds) {
  EXPECT_EQ(describe(layoutFor(PRO_GPD, Service::Plugins)), describe(layoutFor(PRO_GPD, Service::Opds)));
  EXPECT_EQ(describe(layoutFor(X4_GD, Service::Plugins)), describe(layoutFor(X4_GD, Service::Opds)));
}

TEST(PdaHomeSlots, ToolsOnlyBuildFillsWithToolsAndLeavesAGap) {
  EXPECT_EQ(describe(layoutFor(TOOLS_ONLY, Service::None)),
            "Library Files Transfer Calculator Calendar - - Settings -");
  EXPECT_EQ(describe(layoutFor(TOOLS_ONLY, Service::Opds)),
            "Library Files Transfer Calculator Calendar Service - Settings -");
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
      // More exactly when an available app is not on Home.
      bool left = false;
      for (const AppId id : package->apps) left = left || !pda_home::onHome(layout, id);
      EXPECT_EQ(layout.cells[8].kind, left ? CellKind::More : CellKind::Empty);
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
  const Layout layout = withMore(layoutFor(X4_GD, Service::None));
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
  const Layout layout = withMore(layoutFor(TOOLS_ONLY, Service::None));  // cells 5 and 6 empty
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
  const Layout layout = withMore(layoutFor(X4_GD, Service::None));
  const int column = 2;                                        // set by the direct move to Transfer
  int focus = pda_home::stepRow(layout, 2, +1, true, column);  // Transfer -> Calculator
  EXPECT_EQ(focus, 5);
  focus = pda_home::stepRow(layout, focus, +1, true, column);  // -> More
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
  // must reach More in column 2, not Settings.
  const Layout layout = withMore(layoutFor(TOOLS_ONLY, Service::None));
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

TEST(PdaHomeFocus, AnAppOpenedThroughMoreFocusesTheMoreCell) {
  const Layout layout = layoutFor(PRO_GPD, Service::None);
  const int appsCell = pda_home::cellForKind(layout, CellKind::More);
  ASSERT_EQ(appsCell, 8);
  pda_home::ReturnRoute route;
  route.rememberCell(layout.cells[appsCell], Service::None);
  route.launchedFromApps();
  EXPECT_EQ(route.restoreFocus(layout, true, Service::None), appsCell);
}

TEST(PdaHomeFocus, TheRememberedCellFollowsItsContentNotItsPosition) {
  // OPDS appears and moves Calendar to More: the remembered Calendar is gone.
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

// ---- More: what Home leaves to the launcher --------------------------------

TEST(PdaHomeMore, EveryAppHasAHomeRankOrAToolPriority) {
  // More appears only for ranked apps, so an unranked app would be unreachable.
  for (const AppId id :
       {AppId::Dogear, AppId::Goto, AppId::OnPoint, AppId::Calculator, AppId::Calendar, AppId::Clock}) {
    int found = 0;
    for (const AppId ranked : pda_home::HOME_RANK) found += ranked == id;
    for (const AppId tool : pda_home::TOOL_PRIORITY) found += tool == id;
    EXPECT_EQ(found, 1) << static_cast<int>(id);
  }
}

TEST(PdaHomeMore, TheProListsCalendarAndClockInMore) {
  const Layout layout = layoutFor(PRO_GPD, Service::None);
  std::vector<AppId> more;
  for (const AppId id : PRO_GPD.apps) {
    if (!pda_home::onHome(layout, id)) more.push_back(id);
  }
  EXPECT_EQ(more, (std::vector<AppId>{AppId::Calendar, AppId::Clock}));
}

TEST(PdaHomeMore, ServiceRuleMatchesTheClassicHome) {
  EXPECT_EQ(pda_home::serviceFor(false, false), Service::None);
  EXPECT_EQ(pda_home::serviceFor(false, true), Service::Opds);
  EXPECT_EQ(pda_home::serviceFor(true, false), Service::Plugins);
  EXPECT_EQ(pda_home::serviceFor(true, true), Service::Plugins);
}

// ---- Reading-card title: line breaking -------------------------------------

// 10 px per character (UTF-8 continuation bytes are free).
int fakeWidth(const char* text) {
  int width = 0;
  for (; *text; ++text) width += pda_text::isContinuation(*text) ? 0 : 10;
  return width;
}

std::vector<std::string> wrap(const char* text, const int maxWidth, const int maxLines) {
  pda_text::Fitted lines[3];
  const int count = pda_text::wrapLinesBy(fakeWidth, text, maxWidth, lines, maxLines);
  std::vector<std::string> out;
  for (int i = 0; i < count; ++i) out.emplace_back(lines[i].text);
  return out;
}

using Lines = std::vector<std::string>;

TEST(PdaTitleWrap, FitsOnOneLineUnchanged) { EXPECT_EQ(wrap("Dune", 100, 3), Lines{"Dune"}); }

TEST(PdaTitleWrap, BreaksAfterAHyphenRatherThanBeforeTheWord) {
  // "The Three-Body Problem" at 13 characters a line.
  EXPECT_EQ(wrap("The Three-Body Problem", 130, 3), (Lines{"The Three-", "Body Problem"}));
}

TEST(PdaTitleWrap, BreaksBeforeSpacesAndUsesAThirdLineWhenAllowed) {
  EXPECT_EQ(wrap("One Hundred Years of Solitude", 110, 3), (Lines{"One Hundred", "Years of", "Solitude"}));
  EXPECT_EQ(wrap("One Hundred Years of Solitude", 110, 2), (Lines{"One Hundred", "Years of S\xE2\x80\xA6"}));
}

TEST(PdaTitleWrap, BreaksAfterDashesAndSlashes) {
  EXPECT_EQ(wrap("Either\xE2\x80\x94Or Again", 80, 3), (Lines{"Either\xE2\x80\x94", "Or Again"}));
  EXPECT_EQ(wrap("Live/Work Spaces", 60, 3), (Lines{"Live/", "Work", "Spaces"}));
}

TEST(PdaTitleWrap, ALongWordIsCutInsideIt) {
  EXPECT_EQ(wrap("Extraordinarily", 50, 3), (Lines{"Extra", "ordin", "arily"}));
  EXPECT_EQ(wrap("Extraordinarily", 50, 2), (Lines{"Extra", "ordi\xE2\x80\xA6"}));
}

TEST(PdaTitleWrap, ALeadingHyphenOrSpaceIsNotABreak) {
  EXPECT_EQ(wrap("-ism and more", 60, 3), (Lines{"-ism", "and", "more"}));
  EXPECT_EQ(wrap("  Dune", 100, 3), Lines{"Dune"});
}

TEST(PdaTitleWrap, NothingForNoRoom) {
  EXPECT_TRUE(wrap("Dune", 100, 0).empty());
  EXPECT_TRUE(wrap("Dune", 5, 3).empty());
  EXPECT_TRUE(wrap(nullptr, 100, 3).empty());
  EXPECT_TRUE(wrap("", 100, 3).empty());
}

TEST(PdaTitleWrap, MultibyteCharactersAreNeverSplit) {
  // Each \xC3\xA9 is one 10 px character.
  EXPECT_EQ(wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 20, 2),
            (Lines{"\xC3\xA9\xC3\xA9", "\xC3\xA9\xE2\x80\xA6"}));
}

TEST(PdaTitleWrap, APunctuationBreakNeverCutsATitleThatFitWithoutIt) {
  // Codex r11: "AI-" / "Internation…" would hide a title the 18 Dec rule showed whole.
  EXPECT_EQ(wrap("AI-Internationalization", 130, 2), (Lines{"AI-Internatio", "nalization"}));
  EXPECT_EQ(wrap("AI\xE2\x80\x94Internationalization", 130, 2), (Lines{"AI\xE2\x80\x94Internatio", "nalization"}));
  EXPECT_EQ(wrap("AI/Internationalization", 130, 2), (Lines{"AI/Internatio", "nalization"}));
}

TEST(PdaTitleWrap, NeverAdvancesPastTheBufferUnseen) {
  // Codex r11: 'A', 95 two-byte combining marks, 'Z' (192 bytes); 'Z' must not vanish.
  std::string text = "A";
  for (int i = 0; i < 95; ++i) text += "\xCC\x81";
  text += "Z";
  const Lines two = wrap(text.c_str(), 100000, 2);
  ASSERT_EQ(two.size(), 2u);
  EXPECT_EQ(two[0].size(), 191u);
  EXPECT_EQ(two[1], "Z");
  const Lines one = wrap(text.c_str(), 100000, 1);
  ASSERT_EQ(one.size(), 1u);
  EXPECT_EQ(one[0].substr(one[0].size() - 3), "\xE2\x80\xA6");
}

// The 18 Dec two-line rule (35829c0c `wrapTwo`), measured by `fakeWidth`.
size_t baseShown(const std::string& title, const int maxWidth) {
  const char* text = title.c_str();
  const size_t length = title.size();
  if (length < pda_text::FIT_BYTES && fakeWidth(text) <= maxWidth) return length;
  pda_text::Fitted scratch;
  const size_t prefix = pda_text::fitPrefixBy(fakeWidth, text, length, maxWidth, "", scratch);
  if (prefix == 0) return 0;
  size_t cut = prefix;
  if (prefix < length && text[prefix] != ' ') {
    for (size_t i = prefix; i > 0; --i) {
      if (text[i - 1] == ' ') {
        cut = i - 1;
        break;
      }
    }
    if (cut == prefix || cut == 0) cut = prefix;
  }
  size_t rest = cut;
  while (text[rest] == ' ') ++rest;
  if (!text[rest]) return length;
  if (length - rest < pda_text::FIT_BYTES && fakeWidth(text + rest) <= maxWidth) return length;
  return rest + pda_text::fitPrefixBy(fakeWidth, text + rest, length - rest, maxWidth, pda_text::ELLIPSIS, scratch);
}

TEST(PdaTitleWrap, EveryTitleTheBaseShowedWholeStaysWhole) {
  // Deterministic sample of words joined by spaces, hyphens, dashes and slashes.
  const char* joins[] = {" ", " ", "-", "\xE2\x80\x94", "/"};
  uint32_t seed = 12345;
  const auto next = [&seed](const uint32_t n) {
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) % n;
  };
  int checked = 0;
  for (int trial = 0; trial < 5000; ++trial) {
    std::string title;
    const int words = 1 + static_cast<int>(next(5));
    for (int w = 0; w < words; ++w) {
      if (w > 0) title += joins[next(5)];
      const int letters = 1 + static_cast<int>(next(14));
      for (int c = 0; c < letters; ++c) title += static_cast<char>('a' + next(26));
    }
    const int maxWidth = 60 + 10 * static_cast<int>(next(10));
    if (baseShown(title, maxWidth) < title.size()) continue;
    ++checked;
    for (const int maxLines : {2, 3}) {
      std::string shown;
      for (const auto& line : wrap(title.c_str(), maxWidth, maxLines)) shown += line;
      std::string expected;
      for (const char ch : title) {
        if (ch != ' ') expected += ch;
      }
      std::string got;
      for (const char ch : shown) {
        if (ch != ' ') got += ch;
      }
      EXPECT_EQ(got, expected) << title << " @" << maxWidth << " x" << maxLines;
    }
  }
  EXPECT_GT(checked, 1000);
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

// Reading card line budget (Composition C: no kicker). Line heights are the
// fonts' advanceY: Noto Serif 18 = 51 (step 43), Noto Serif 12 = 34; the UI
// fallback is Ubuntu 12 = 30 (step 28) and Ubuntu 10 = 25.
constexpr int SERIF_TITLE = 51, SERIF_STEP = 43, SERIF_AUTHOR = pda_card::AUTHOR_GAP + 34;
constexpr int UI_TITLE = 30, UI_STEP = 28, UI_AUTHOR = pda_card::AUTHOR_GAP + 25;

int lines(const bool touch, const int title, const int step, const int author) {
  return pda_card::titleLines(pda_card::titleTop(), pda_card::textBottom(touch), title, step, author);
}

TEST(PdaCardLayout, CoverAndCardGeometryAreUnchanged) {
  EXPECT_EQ(pda_card::cardTop(), 46);
  EXPECT_EQ(pda_card::coverTop(), 58);
  EXPECT_EQ(pda_card::coverHeight(true), 216);
  EXPECT_EQ(pda_card::coverHeight(false), 186);
  EXPECT_EQ(pda_card::textBottom(true), 228);   // above the Resume button
  EXPECT_EQ(pda_card::textBottom(false), 250);  // above the progress strip
}

TEST(PdaCardLayout, TheTitleStartsLevelWithTheCover) { EXPECT_EQ(pda_card::titleTop(), pda_card::coverTop() - 2); }

TEST(PdaCardLayout, ThreeSerifLinesAndTheAuthorFitAboveResume) {
  EXPECT_EQ(lines(true, SERIF_TITLE, SERIF_STEP, SERIF_AUTHOR), 3);
  EXPECT_LE(pda_card::titleTop() + 3 * SERIF_STEP + SERIF_AUTHOR, pda_card::textBottom(true));
}

TEST(PdaCardLayout, ThreeLinesOnEveryBoardFontAndAuthorCase) {
  for (const bool touch : {true, false}) {
    EXPECT_EQ(lines(touch, SERIF_TITLE, SERIF_STEP, SERIF_AUTHOR), 3) << touch;
    EXPECT_EQ(lines(touch, SERIF_TITLE, SERIF_STEP, 0), 3) << touch;
    EXPECT_EQ(lines(touch, UI_TITLE, UI_STEP, UI_AUTHOR), 3) << touch;
    EXPECT_EQ(lines(touch, UI_TITLE, UI_STEP, 0), 3) << touch;
  }
}

TEST(PdaCardLayout, TheOldKickerLeftOnlyTwoLinesOnTouch) {
  // bc505250 started the title 28 px lower, under "Continue Reading".
  EXPECT_EQ(pda_card::titleLines(pda_card::titleTop() + 28, pda_card::textBottom(true), SERIF_TITLE, SERIF_STEP,
                                 SERIF_AUTHOR),
            2);
}

TEST(PdaCardLayout, TheBudgetShrinksToFitAndNeverBelowOneLine) {
  // Exactly enough for two lines and the author, one pixel short of three.
  const int top = 0;
  EXPECT_EQ(pda_card::titleLines(top, 2 * SERIF_STEP + SERIF_AUTHOR, SERIF_TITLE, SERIF_STEP, SERIF_AUTHOR), 2);
  EXPECT_EQ(pda_card::titleLines(top, 3 * SERIF_STEP + SERIF_AUTHOR - 1, SERIF_TITLE, SERIF_STEP, SERIF_AUTHOR), 2);
  EXPECT_EQ(pda_card::titleLines(top, 3 * SERIF_STEP + SERIF_AUTHOR, SERIF_TITLE, SERIF_STEP, SERIF_AUTHOR), 3);
  // Without an author the last line needs its full height.
  EXPECT_EQ(pda_card::titleLines(top, 2 * SERIF_STEP + SERIF_TITLE - 1, SERIF_TITLE, SERIF_STEP, 0), 2);
  EXPECT_EQ(pda_card::titleLines(top, 0, SERIF_TITLE, SERIF_STEP, SERIF_AUTHOR), 1);
}

TEST(PdaHomeIcons, HeaderDecodesToTheReferencePixelsRowMajor) {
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
    // Row-major (FreeInkUI Mask1): bitmap (row, col) is screen (col, row).
    int mismatches = 0;
    int ink = 0;
    for (int row = 0; row < size; ++row) {
      for (int col = 0; col < size; ++col) {
        const bool bitInk = ((bitmap[row * (size / 8) + (col >> 3)] >> (7 - (col & 7))) & 1) == 0;
        const int u = col;
        const int v = row;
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
