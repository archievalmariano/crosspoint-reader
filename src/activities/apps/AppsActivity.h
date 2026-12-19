#pragma once

#include <cstdint>
#include <optional>

#include "activities/UiListActivity.h"
#include "activities/apps/AppCatalog.h"
#include "activities/apps/AppRegistry.h"
#include "activities/home/HomeSlots.h"

/**
 * Launcher for custom firmware apps (GOTO/TOGO, ON POINT),
 * reached from the single Home "Apps" entry (Modern PDA: "More"). Rows come from the shared app
 * catalog (AppCatalog.cpp), ordered by each app's stable sort key.
 *
 * Every transition is a replace: an app's top-level Back returns here via
 * activityManager.goToApps(<its AppId>), and Back here returns to Home.
 */
class AppsActivity final : public UiListActivity {
 public:
  AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, AppId focus,
               std::optional<pda_home::Service> homeService = std::nullopt);

  void onEnter() override;

  // Upper bound on registered apps; sizes the row storage below.
  static constexpr int MAX_APPS = app_catalog::MAX_APPS;

 private:
  int listCount() const override { return appCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
  const char* headerTitle() const override;

  const AppId focus;
  const std::optional<pda_home::Service> homeService;
  // Modern PDA: Home's More (apps not on Home, with icons).
  bool more = false;
  int appCount = 0;
  // Row -> index into the app table, in sort-key order.
  uint8_t order[MAX_APPS]{};
  // Built once in onEnter(): labels are snapshotted there (GOTO/TOGO reads the
  // cached edition manifest), so repaints never touch the SD card.
  freeink::ui::ListItem rowItems[MAX_APPS]{};
};
