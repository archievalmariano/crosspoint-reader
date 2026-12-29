#pragma once

#include <cstdint>

#include "util/HomeButtonInput.h"

// X4 Pro defaults: Power click sleeps, Power double click toggles the light.
struct CrossPointSettings {
  enum SHORT_PWRBTN {
    IGNORE,
    SLEEP,
    PAGE_TURN,
    FORCE_REFRESH,
    FOOTNOTES,
    PWR_CONFIRM,
    CREATE_CLIPPING,
    PWR_BOOKMARK,
    PWR_SYNC,
    PWR_READER_MENU,
    PWR_FRONTLIGHT
  };
  enum { VIBRATION_OFF, VIBRATION_TOUCH_PAGE };
  enum { PREV_NEXT, NEXT_PREV, PREV_PREV, NEXT_NEXT, SIDE_BUTTONS_DISABLED };
  static bool hasPowerDoubleClick() { return true; }
  uint16_t getPowerButtonDuration() const { return shortPwrBtn == SLEEP ? 10 : 400; }
  uint8_t shortPwrBtn = SLEEP, doublePwrBtn = PWR_FRONTLIGHT;
  uint8_t vibration = VIBRATION_OFF, hapticIntensity = 0;
  uint8_t frontButtonBack = 0, frontButtonConfirm = 1, frontButtonLeft = 2, frontButtonRight = 3;
  bool frontButtonFollowOrientation = false, sideButtonFollowOrientation = false;
  uint8_t sideButtonLayout = PREV_NEXT;
  uint8_t homeButtonTapAction = 0, homeButtonDoubleTapAction = 0, homeButtonLongPressAction = 0;
};
inline CrossPointSettings SETTINGS;
