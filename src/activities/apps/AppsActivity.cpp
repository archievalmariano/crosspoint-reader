#include "AppsActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "activities/apps/AppCatalog.h"
#include "activities/home/HomeSlots.h"
#include "components/PdaHomeUi.h"
#include "components/UITheme.h"

namespace fui = freeink::ui;

AppsActivity::AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const AppId focus,
                           const std::optional<pda_home::Service> homeService)
    : UiListActivity("Apps", renderer, mappedInput), focus(focus), homeService(homeService) {}

void AppsActivity::onEnter() {
  UiListActivity::onEnter();

  // Under Modern PDA this is Home's More: it lists only the apps not on Home
  // (the layout of the Home that opened it, or else the one Home would build
  // now), each with its Home icon. If that leaves nothing (only reachable by
  // an app's Back), it lists every app.
  more = UITheme::hasPdaHome();
  pda_home::Layout home;
  if (more) {
    home = pda_home::makeLayout(app_catalog::isAvailable, homeService.value_or(pda_home::serviceFor(
                                                              SETTINGS.pluginsEnabled != 0, OPDS_STORE.hasServers())));
  }

  // Rows cover only the apps this board can run; `tableIndex` maps back to the catalog.
  int tableCount = 0;
  const app_catalog::AppDescriptor* const APP_TABLE = app_catalog::all(tableCount);
  app_registry::AppKey keys[MAX_APPS];
  uint8_t tableIndex[MAX_APPS];
  appCount = 0;
  for (int pass = more ? 0 : 1; pass < 2 && appCount == 0; ++pass) {
    const bool skipHome = pass == 0;
    for (int i = 0; i < tableCount && appCount < MAX_APPS; ++i) {
      if (APP_TABLE[i].available && !APP_TABLE[i].available()) continue;
      if (skipHome && pda_home::onHome(home, APP_TABLE[i].key.id)) continue;
      keys[appCount] = APP_TABLE[i].key;
      tableIndex[appCount] = static_cast<uint8_t>(i);
      ++appCount;
    }
  }
  uint8_t sorted[MAX_APPS];
  app_registry::sortedOrder(keys, appCount, sorted);

  for (int row = 0; row < appCount; ++row) {
    order[row] = tableIndex[sorted[row]];
    fui::ListItem item;
    item.label = APP_TABLE[order[row]].label();
    item.actionValue = static_cast<int16_t>(row);
    if (more) item.icon = PdaHomeUi::listIcon(keys[sorted[row]].id);
    // Only the Tools set gets a heading; the standalone apps sit under the
    // screen's own "Apps" title.
    const auto group = keys[sorted[row]].group;
    if (group == app_registry::AppGroup::Tools && (row == 0 || keys[sorted[row - 1]].group != group)) {
      item.sectionHeading = tr(STR_TOOLS);
    }
    rowItems[row] = item;
  }

  // The first screen build pulls the viewport to this row (ListNav follow-on-build).
  nav.selected = app_registry::rowForApp(keys, sorted, appCount, focus);
}

const char* AppsActivity::headerTitle() const { return more ? tr(STR_MORE) : tr(STR_APPS); }

void AppsActivity::activateIndex(const int index) {
  if (index < 0 || index >= appCount) return;
  // The activated row leaves this screen; a lingering flash would gray an
  // unrelated element on the next render.
  app.clearTapFlash();
  nav.selected = index;
  int tableCount = 0;
  const app_catalog::AppDescriptor* const APP_TABLE = app_catalog::all(tableCount);
  // Opened from the launcher: its top-level Back returns here.
  activityManager.noteAppLaunchedFromApps();
  APP_TABLE[order[index]].launch();
}

void AppsActivity::onBackButton() { activityManager.goHome(HomeMenuItem::APPS); }

void AppsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  // Content: the safe area minus the header band GUI.drawHeader paints.
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)), static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rowItems;
  props.count = static_cast<uint16_t>(appCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  if (more) props.iconSize = PdaHomeUi::LIST_ICON_SIZE;
  syncListViewport(screen, props);
  screen.list(props);
}
