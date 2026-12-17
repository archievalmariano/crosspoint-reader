#pragma once

#include <Arduino.h>
#include <Rtc.h>

class HalClock;
extern HalClock halClock;  // Singleton

class HalClock {
 public:
  // A UTC calendar reading from the RTC (getDateTime). The HAL type keeps
  // callers independent from the RTC chip/SDK implementation.
  struct DateTime {
    uint16_t year = 2000;
    uint8_t month = 1;
    uint8_t day = 1;
    uint8_t hour = 0;
    uint8_t minute = 0;
    uint8_t second = 0;
    uint8_t weekday = 0;  // 0 = Sunday
  };

 private:
  bool _available = false;
  mutable Rtc _sdkRtc;
  // The RTC keeps UTC; local time comes from newlib's localtime_r under the
  // POSIX TZ rule set via setTimezone(), so zones with DST are correct
  // year-round. Cached as a UTC epoch to keep the RTC bus quiet.
  mutable time_t _cachedUtc = 0;
  mutable bool _hasCachedTime = false;
  mutable unsigned long _lastPollMs = 0;
  mutable unsigned long _lastReadMs = 0;  // millis() of the last successful chip read

  static constexpr unsigned long CLOCK_POLL_MS = 10000;  // 10 seconds

  // The cached UTC epoch, refreshed from the chip at most every CLOCK_POLL_MS,
  // or on every call with forcePoll. False only when the RTC has never been readable.
  bool cachedUtc(time_t& out, bool forcePoll = false) const;

 public:
  // Call after BoardConfig has selected the active device.
  void begin();

  // True if an RTC is present on this device
  bool isAvailable() const { return _available; }

  // Set the POSIX TZ rule (e.g. "CET-1CEST,M3.5.0,M10.5.0/3") applied to every
  // read. nullptr/empty falls back to UTC. Drops the read cache so the change
  // shows immediately.
  void setTimezone(const char* posixTz);

  // Current UTC epoch from the RTC, the clock the status bar shows, advanced by the time since
  // the last successful chip read. Returns false if RTC is not available or no read has
  // succeeded for a few polls, so a failing chip is not taken for a stopped clock.
  bool utcNow(time_t& out) const;

  // Current wall-clock time in the configured timezone. `forcePoll` bypasses
  // the short read cache for exact minute/schedule boundaries.
  // Returns false if RTC is not available.
  bool localTime(struct tm& out, bool forcePoll = false) const;

  // The current UTC date and time, independent of the configured timezone
  // (ON POINT applies each route's own fixed offset). `forcePoll` as above.
  bool getDateTime(DateTime& dateTime, bool forcePoll = false) const;

  // Format the local time into a caller-provided buffer.
  // 24h mode produces "HH:MM" (needs >=6 bytes); 12h mode produces "H:MM AM"/"HH:MM PM" (needs >=9 bytes).
  // Returns false if RTC is not available.
  bool formatTime(char* buf, size_t bufSize, bool use12Hour = false) const;

  // Sync the RTC from an NTP server. Requires WiFi to be connected.
  // Blocks for up to ~5s while waiting for SNTP response.
  // Returns true if the RTC was successfully updated.
  //
  // Debouncing (skip if already synced once) is enforced by the caller, not here,
  // so the HAL stays free of any app-layer settings dependency.
  bool syncFromNTP();
};
