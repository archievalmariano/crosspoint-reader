#include "StudyInput.h"

namespace bushuo {

void StudyInput::painted(uint32_t at) {
  state_ = State::WaitClear;
  paintedAt_ = at;
  afterPaint_ = false;
}

StudyInput::Event StudyInput::take(const Sample& s, bool shown, bool rejectLongTouch) {
  const bool continuous = s.poll == poll_ + 1;
  poll_ = s.poll;
  if (!afterPaint_) afterPaint_ = static_cast<int32_t>(s.at - paintedAt_) > 0;
  if (!continuous || !shown || !afterPaint_) state_ = State::WaitClear;
  if (!shown || !afterPaint_) return Event::None;

  if (s.contact) {
    if (state_ == State::Clear) state_ = State::Touching;
    if (s.longPress && rejectLongTouch) state_ = State::WaitClear;
    return Event::None;
  }
  const bool lifted = state_ == State::Touching;
  state_ = State::Clear;
  if (!lifted || (s.tapped && rejectLongTouch && s.heldMs >= tapLimitMs)) return Event::None;
  return s.back ? Event::Back : s.tapped ? Event::Tap : Event::None;
}

}  // namespace bushuo
