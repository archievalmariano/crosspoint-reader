#pragma once

#include <MappedInputManager.h>

namespace bushuo {

// Owns one touch at a time, from the finger landing to its release.
//
// 不说 has no key controls: only the glass is read here. A touch starts only
// after a sample on the current screen showed no finger, so a finger that was
// already down when the screen was painted, returned or rotated cannot act.
class StudyInput {
 public:
  using Sample = MappedInputManager::TouchSample;
  enum class Event { None, Tap, Back };
  static constexpr uint32_t tapLimitMs = 500;  // InputManager::TOUCH_LONG_PRESS_MS

  // The screen finished painting. An earlier touch belongs to the old screen.
  void painted(uint32_t at);
  // `shown`: the panel shows the current screen. `rejectLongTouch`: a tap must be
  // shorter than tapLimitMs, also if the finger moved too much for a long press.
  Event take(const Sample& sample, bool shown, bool rejectLongTouch);

 private:
  enum class State { WaitClear, Clear, Touching };
  State state_ = State::WaitClear;
  uint32_t paintedAt_ = 0;
  uint32_t poll_ = 0;
  bool afterPaint_ = false;
};

}  // namespace bushuo
