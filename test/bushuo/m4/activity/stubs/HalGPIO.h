#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

inline unsigned long clockMs = 1000;
inline unsigned long millis() { return clockMs; }

#define FREEINK_CAP_TOUCH 1

// State of the SDK input driver. The members below come from the SDK source.
struct InputManager {
  static constexpr uint8_t BTN_POWER = 6;
  static constexpr unsigned long TOUCH_SWIPE_MAX_MS = 700;
  static constexpr unsigned long TOUCH_LONG_PRESS_MS = 500;
  static constexpr int TOUCH_SWIPE_MIN_PX = 60;
  static constexpr int TOUCH_TAP_SLOP_PX = 28;
  struct Point {
    int x = 0, y = 0;
    unsigned long timestamp = 0;
  };

  uint8_t pressedEvents = 0, releasedEvents = 0, currentState = 0, lastState = 0;
  unsigned long buttonPressStart = 0, buttonPressFinish = 0, powerButtonPressStart = 0, powerButtonPressFinish = 0;
  Point touchDownPoint, touchUpPoint;
  unsigned long lastTouchHeldDurationMs = 0;
  bool touchPressed = false, touchPressedEvent = false, touchReleasedEvent = false, touchSuppressed = false;
  bool touchMultiContactSequence = false, touchMovedBeyondTapSlop = false, touchMovedBeyondTapReleaseSlop = false;
  bool touchLongPressEvent = false, touchLongPressFired = false;
  void* _asyncMultiTouchSwipeQueue = nullptr;
  void* _asyncMultiTouchRotationQueue = nullptr;
  void* _asyncMultiTouchPinchQueue = nullptr;

  void normalizeTouchPoint(int x, int y, float& nx, float& ny) const {
    nx = (x + 0.5f) / 800;
    ny = (y + 0.5f) / 480;
  }
  static int absInt(int value) { return std::abs(value); }
  void cancelMultiTouchGesture() {}

  static constexpr unsigned long DEBOUNCE_DELAY = 5;
  unsigned long lastDebounceTime = 0;
  // The debounce step of InputManager::update(), for one raw button reading.
  void debounce(uint8_t state, unsigned long currentTime);
  bool isDebouncePending() const { return lastState != currentState; }

  void applyStateChange(uint8_t state, unsigned long currentTime);
  bool isPressed(uint8_t button) const;
  bool wasPressed(uint8_t button) const;
  bool wasReleased(uint8_t button) const;
  bool wasAnyPressed() const;
  bool wasAnyReleased() const;
  unsigned long getHeldTime() const;
  unsigned long getPowerButtonHeldTime() const;
  bool isTouchPressed() const;
  bool wasTouchPressedAt(float& nx, float& ny) const;
  bool wasTouchTap(float& nx, float& ny) const;
  bool wasTouchReleased() const;
  bool isTouchTapCandidate(float& nx, float& ny, unsigned long& heldMs) const;
  bool isTouchHeldAt(float& nx, float& ny) const;
  bool wasTouchLongPress(float& nx, float& ny) const;
  bool wasSwipe(float& nxStart, float& nyStart, float& nxEnd, float& nyEnd) const;
  void suppressTouchContact();
};
inline void xQueueReset(void*) {}

// Fingers and six keys, sampled once for each update() as on the X4 Pro.
class HalGPIO : public InputManager {
 public:
  static constexpr uint8_t BTN_BACK = 0, BTN_CONFIRM = 1, BTN_LEFT = 2, BTN_RIGHT = 3, BTN_UP = 4, BTN_DOWN = 5;

  uint8_t keys = 0;     // as read from the pins
  bool settled = true;  // false: the SDK debounces `keys`, as on the device
  bool finger = false;
  bool secondFinger = false;
  int fingerX = 0, fingerY = 0;  // panel pixels

  void update() {
    pressedEvents = releasedEvents = 0;
    settled ? applyStateChange(keys, millis()) : debounce(keys, millis());
    if (!touchPressed && !touchReleasedEvent) touchSuppressed = touchLongPressFired = touchMultiContactSequence = false;
    touchPressedEvent = touchReleasedEvent = touchLongPressEvent = false;
    if (finger) {
      touchUpPoint = {fingerX, fingerY, millis()};
      if (!touchPressed) {
        touchPressed = touchPressedEvent = true;
        touchDownPoint = touchUpPoint;
        touchMovedBeyondTapSlop = touchMovedBeyondTapReleaseSlop = false;
      }
      const int moved =
          std::max(std::abs(touchUpPoint.x - touchDownPoint.x), std::abs(touchUpPoint.y - touchDownPoint.y));
      touchMovedBeyondTapSlop |= moved > TOUCH_TAP_SLOP_PX;
      touchMovedBeyondTapReleaseSlop |= moved >= TOUCH_SWIPE_MIN_PX;
      // From startMultiTouchGesture(): two contacts end every one-finger gesture.
      if (secondFinger)
        touchMultiContactSequence = touchMovedBeyondTapSlop = touchMovedBeyondTapReleaseSlop = touchLongPressFired =
            true;
      if (!touchMovedBeyondTapSlop && !touchLongPressFired && !touchSuppressed &&
          millis() - touchDownPoint.timestamp >= TOUCH_LONG_PRESS_MS)
        touchLongPressFired = touchLongPressEvent = true;
    } else if (touchPressed) {
      touchPressed = false;
      touchReleasedEvent = true;
      lastTouchHeldDurationMs = millis() - touchDownPoint.timestamp;
    }
  }

  bool hasTouch() const { return true; }
  bool hasHomeKey() const { return true; }
  bool wasHomeKeyPressed() const { return false; }
  bool wasHomeKeyTapped() const { return false; }
  bool wasHomeKeyLongPressed() const { return false; }
  bool wasCapacitivePagePressed() const { return false; }
  bool isCapacitivePagePressed(uint8_t) const { return false; }
  bool isPowerButtonPhysicallyPressed() const { return keys & (1 << BTN_POWER); }
  bool wasTouchDown(float& nx, float& ny) const { return wasTouchPressedAt(nx, ny); }
  bool isButtonChangePending() const { return isDebouncePending(); }
  bool isTouchContactDown() const { return isTouchPressed(); }
  unsigned long lastTouchHeldMs() const { return lastTouchHeldDurationMs; }
};
