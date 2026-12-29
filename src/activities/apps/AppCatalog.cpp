#include "AppCatalog.h"

#include <HalClock.h>
#include <I18n.h>

#include "activities/ActivityManager.h"
#ifdef GOTO_ENABLED
#include "activities/goto/GotoEditionSource.h"
#endif

namespace {

#ifdef GOTO_ENABLED
// GOTO's label follows the cached current edition (no network). Its sort key
// stays "GOTO" so the row never moves when the label reads TOGO.
const char* gotoLabel() { return cachedCurrentIsTogo() ? tr(STR_TOGO) : tr(STR_GOTO); }
#endif

// Declaration order is irrelevant: rows are sorted by key in onEnter(). Each
// app is present only when its package flag is built in (scripts/git_branch.py).
constexpr app_catalog::AppDescriptor APP_TABLE[] = {
#ifdef BUSHUO_ENABLED
    {{AppId::Bushuo, "BUSHUO"}, [] { return tr(STR_BUSHUO_LAUNCHER); }, [] { activityManager.goToBushuo(); }, nullptr},
#endif
    // The Tools set ships in every package, listed under its own heading.
    {{AppId::Calculator, "CALCULATOR", app_registry::AppGroup::Tools},
     [] { return tr(STR_CALCULATOR); },
     [] { activityManager.goToCalculator(); },
     nullptr},
    {{AppId::Calendar, "CALENDAR", app_registry::AppGroup::Tools},
     [] { return tr(STR_CALENDAR); },
     [] { activityManager.goToCalendar(); },
     nullptr},
    // The time needs a real-time clock, so Clock is listed only on boards with an RTC.
    {{AppId::Clock, "CLOCK", app_registry::AppGroup::Tools},
     [] { return tr(STR_CLOCK); },
     [] { activityManager.goToClock(); },
     [] { return halClock.isAvailable(); }},
#ifdef GOTO_ENABLED
    {{AppId::Goto, "GOTO"}, gotoLabel, [] { activityManager.goToGoto(); }, nullptr},
#endif
#ifdef ON_POINT_ENABLED
    // Departure times need wall-clock time, so ON POINT is listed only on boards with an RTC.
    {{AppId::OnPoint, "ON POINT"},
     [] { return tr(STR_ON_POINT); },
     [] { activityManager.goToOnPoint(); },
     [] { return halClock.isAvailable(); }},
#endif
#ifdef DOGEAR_ENABLED
    {{AppId::Dogear, "DOGEAR"}, [] { return tr(STR_DOGEAR); }, [] { activityManager.goToDogear(); }, nullptr},
#endif
};
constexpr int APP_COUNT = sizeof(APP_TABLE) / sizeof(APP_TABLE[0]);
static_assert(APP_COUNT <= app_catalog::MAX_APPS, "raise app_catalog::MAX_APPS");

}  // namespace

namespace app_catalog {

const AppDescriptor* all(int& count) {
  count = APP_COUNT;
  return APP_TABLE;
}

const AppDescriptor* find(const AppId id) {
  for (const auto& app : APP_TABLE) {
    if (app.key.id == id) return &app;
  }
  return nullptr;
}

bool isAvailable(const AppId id) {
  const AppDescriptor* app = find(id);
  return app && (!app->available || app->available());
}

}  // namespace app_catalog
