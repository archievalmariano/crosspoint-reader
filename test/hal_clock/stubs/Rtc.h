#pragma once
// Host stub of the SDK RTC: the test sets what the chip reads and whether a read fails.
#include <cstdint>

struct RtcStubDateTime {
  uint16_t year = 2000;
  uint8_t month = 1;
  uint8_t day = 1;
  uint8_t hour = 0;
  uint8_t minute = 0;
  uint8_t second = 0;
  uint8_t weekday = 0;
};

namespace rtc_stub {
inline bool present = true;
inline bool failReads = false;
inline RtcStubDateTime chip{};
inline int reads = 0;
}  // namespace rtc_stub

class Rtc {
 public:
  using DateTime = RtcStubDateTime;

  bool begin() { return rtc_stub::present; }
  bool now(DateTime& out) {
    ++rtc_stub::reads;
    if (rtc_stub::failReads) return false;
    out = rtc_stub::chip;
    return true;
  }
  bool set(const DateTime& dt) {
    rtc_stub::chip = dt;
    return true;
  }
};
