// Runs the shipped launcher catalog and Home slot rule, with and without the
// candidate. Output lists every Home layout so the two builds can be compared.
#include <HalClock.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "activities/ActivityManager.h"
#include "activities/apps/AppCatalog.h"
#include "activities/home/HomeSlots.h"

ActivityManager activityManager;
HalClock halClock;

namespace {
void check(bool result, const char* detail) {
  if (result) return;
  std::fprintf(stderr, "%s\n", detail);
  std::abort();
}

#ifdef BUSHUO_ENABLED
// The same filter and order as AppsActivity::onEnter under the Modern PDA theme.
std::vector<AppId> more(const pda_home::Layout& home) {
  int count = 0;
  const auto* apps = app_catalog::all(count);
  std::vector<app_registry::AppKey> keys;
  for (int i = 0; i < count; ++i) {
    const AppId id = apps[i].key.id;
    if (app_catalog::isAvailable(id) && !pda_home::onHome(home, id)) keys.push_back(apps[i].key);
  }
  uint8_t order[app_catalog::MAX_APPS];
  app_registry::sortedOrder(keys.data(), keys.size(), order);
  std::vector<AppId> rows;
  for (size_t i = 0; i < keys.size(); ++i) rows.push_back(keys[order[i]].id);
  return rows;
}

// The owner's Home and More for the installed X4 Pro: clock, no service.
void checkInstalledLayout(const pda_home::Layout& home) {
  using pda_home::CellKind;
  constexpr CellKind kinds[] = {CellKind::Library, CellKind::Files, CellKind::Transfer, CellKind::App, CellKind::App,
                                CellKind::App,     CellKind::App,   CellKind::Settings, CellKind::More};
  constexpr AppId ids[] = {AppId::None,    AppId::None,   AppId::None, AppId::Dogear, AppId::Goto,
                           AppId::OnPoint, AppId::Bushuo, AppId::None, AppId::None};
  for (int cell = 0; cell < pda_home::CELLS; ++cell) {
    check(home.cells[cell].kind == kinds[cell] && home.cells[cell].app == ids[cell], "the owner's Home layout");
  }
  check(more(home) == std::vector<AppId>{AppId::Calculator, AppId::Calendar, AppId::Clock}, "the owner's More list");
}
#endif
}  // namespace

int main() {
  using namespace pda_home;
  for (const bool clock : {true, false}) {
    halClock.available = clock;
    for (const auto service : {Service::None, Service::Opds, Service::Plugins}) {
      const Layout home = makeLayout(app_catalog::isAvailable, service);
      std::printf("clock=%d service=%d:", clock, static_cast<int>(service));
      for (int cell = 0; cell < CELLS; ++cell) {
        std::printf(" %d/%d", static_cast<int>(home.cells[cell].kind), static_cast<int>(home.cells[cell].app));
      }
      std::printf("\n");
#ifdef BUSHUO_ENABLED
      if (clock && service == Service::None) checkInstalledLayout(home);
      const auto rows = more(home);
      const auto listed = [&](AppId id) { return std::count(rows.begin(), rows.end(), id) == 1; };
      check(home.cells[8].kind == CellKind::More && listed(AppId::Calculator), "More always lists Calculator");
      check(listed(AppId::Bushuo) != onHome(home, AppId::Bushuo), "the candidate is on Home or in More");
      check(onHome(home, AppId::Bushuo) == !(clock && service != Service::None), "only a service takes its cell");
#endif
    }
  }

  int count = 0;
  const auto* apps = app_catalog::all(count);
  check(count <= app_catalog::MAX_APPS, "catalog exceeds the launcher rows");
#ifdef BUSHUO_ENABLED
  check(count == 7, "the candidate joins the complete suite");
  const auto* entry = app_catalog::find(AppId::Bushuo);
  check(entry && std::strcmp(entry->label(), STR_BUSHUO_LAUNCHER) == 0, "launcher label");
  entry->launch();
  check(activityManager.bushuo == 1 && activityManager.other == 0, "the entry opens only the candidate");

  // Its top-level Back returns to the screen that opened it.
  ReturnRoute route;
  route.launchedFromHome(AppId::Goto);
  route.launchedFromApps();
  int home = 0, moreVisits = 0;
  const auto toHome = [&] { return ++home > 0; };
  check(!returnFromApp(route, AppId::Bushuo, toHome, [] { return false; }), "a failed return reports failure");
  check(returnFromApp(route, AppId::Bushuo, toHome, [&] { return ++moreVisits > 0; }), "the next Back retries");
  check(home == 0 && moreVisits == 1, "opened from More, the candidate returns to More");
  route.launchedFromHome(AppId::Bushuo);
  check(returnFromApp(route, AppId::Bushuo, toHome, [&] { return ++moreVisits > 0; }), "the return from Home's cell");
  check(home == 1 && moreVisits == 1, "opened from Home, the candidate returns to Home");
#else
  check(count == 6, "the release suite is unchanged");
#endif
  for (int i = 0; i < count; ++i) {
    if (std::strcmp(apps[i].key.sortKey, "BUSHUO") != 0) apps[i].launch();
  }
  check(activityManager.other == 6, "every suite app still launches");
}
