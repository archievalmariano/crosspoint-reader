#pragma once

#include <HalStorage.h>

class EpdFont {};

class SdCardFont {
 public:
  using ReadVerifier = bool (*)(HalFile&, const void*);
  bool loadChecked(const char*, ReadVerifier, const void*) { return true; }
  EpdFont* getEpdFont() { return &font_; }
  template <typename... Args>
  int prewarm(Args...) {
    return 0;
  }

 private:
  EpdFont font_;
};
