#pragma once

#include <vector>

#include "components/UiAppHelpers.h"

class GfxRenderer;

// The published table and its gate, without the shared app's painting.
class UiAppHost {
 public:
  struct Hit {
    freeink::ui::Rect box;
    freeink::ui::ActionEvent event;
  };
  struct UiScreen {
    std::vector<Hit> hits;
    UiScreen& frame() { return *this; }
    void hit(freeink::ui::Rect box, freeink::ui::ActionId action, int16_t value, freeink::ui::InputMask) {
      freeink::ui::ActionEvent event;
      event.action = action;
      event.value = value;
      hits.push_back({box, event});
    }
  };
  struct App {
    void (*handler)(const freeink::ui::ActionEvent&, void*) = nullptr;
    void (*publish)(UiScreen&, void*) = nullptr;
    void* user = nullptr;
    void on(freeink::ui::ActionId, void (*fn)(const freeink::ui::ActionEvent&, void*), void*) { handler = fn; }
    void setScreen(void (*fn)(UiScreen&, void*), void* context) {
      publish = fn;
      user = context;
    }
    void clearTapFlash() {}
  };

  explicit UiAppHost(const GfxRenderer&) {}
  void resetUi() { ready_ = false; }
  void renderUi() {
    screen_.hits.clear();
    app.publish(screen_, app.user);
    ready_ = true;
  }
  void route(const freeink::ui::InputSnapshot& snap) {
    if (!ready_ || !snap.touchReleased) return;
    for (const auto& hit : screen_.hits) {
      if (hit.box.contains(snap.touchX, snap.touchY)) return app.handler(hit.event, app.user);
    }
  }
  void closeRouting() { ready_ = false; }
  bool routingReady() const { return ready_; }
  App app;

 private:
  UiScreen screen_;
  bool ready_ = false;
};
