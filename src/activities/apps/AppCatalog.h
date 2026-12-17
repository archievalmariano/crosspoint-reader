#pragma once

#include "activities/apps/AppRegistry.h"

// The apps built into this package, shared by the Apps launcher and the
// Modern PDA Home. Each app is present only when its package flag is built in
// (scripts/git_branch.py); the order here is irrelevant to the launcher, which
// sorts by key.
namespace app_catalog {

// Upper bound on built-in apps; sizes the launcher's row storage.
constexpr int MAX_APPS = 8;

struct AppDescriptor {
  app_registry::AppKey key;
  const char* (*label)();
  void (*launch)();
  bool (*available)();  // nullptr = always listed
};

// All built-in descriptors, including ones this board cannot run.
const AppDescriptor* all(int& count);
// The descriptor for `id`, or nullptr when it is not built in.
const AppDescriptor* find(AppId id);
// Built in and runnable on this board (e.g. Clock and ON POINT need an RTC).
bool isAvailable(AppId id);

}  // namespace app_catalog
