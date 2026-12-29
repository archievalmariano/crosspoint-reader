#pragma once

#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "GfxRenderer.h"
#include "MappedInputManager.h"
#include "activities/apps/AppRegistry.h"

template <typename... Args>
inline void ignoreLog(const Args&...) {}
#define LOG_INF(...) ignoreLog(__VA_ARGS__)
#define LOG_DBG(...) ignoreLog(__VA_ARGS__)
#define LOG_ERR(...) ignoreLog(__VA_ARGS__)

class RenderLock {
 public:
  enum class Mode { Blocking, Try };
  static inline bool painting = false;  // the render task owns the lock
  explicit RenderLock(Mode mode = Mode::Blocking) : owns_(mode == Mode::Blocking || !painting) {}
  bool ownsLock() const { return owns_; }

 private:
  bool owns_;
};

class Activity;
struct ActivityManager {
  Activity* current = nullptr;
  bool handleForcedRefresh();
  uint32_t visits = 1;
  int exits = 0;  // requests to open Apps; the test decides if one can be allocated
  uint32_t visit() const { return visits; }
  void goToApps(AppId id) {
    assert(id == AppId::Bushuo);
    ++exits;
  }
};
inline ActivityManager activityManager;

class Activity {
 public:
  Activity(std::string, GfxRenderer& renderer, MappedInputManager& input) : renderer(renderer), mappedInput(input) {}
  virtual ~Activity() = default;
  virtual void onEnter() {}
  virtual void onExit() {}
  virtual void prepareForSleep() {}
  virtual void loop() {}
  virtual bool handleForcedRefresh() { return false; }
  virtual void render(RenderLock&&) {}
  void requestUpdate() { updateRequested = true; }
  bool updateRequested = false;

 protected:
  GfxRenderer& renderer;
  MappedInputManager& mappedInput;
};

inline bool ActivityManager::handleForcedRefresh() { return current && current->handleForcedRefresh(); }
