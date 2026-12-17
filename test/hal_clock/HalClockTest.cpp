// The merged HalClock: upstream 2.1.0's cached RTC reads (cachedUtc, utcNow) with
// the fork's forcePoll and UTC getDateTime. ON POINT reads departures through
// getDateTime(..., forcePoll = true), so a forced read must always reach the chip,
// and the UTC reading must not depend on the configured timezone.
#include <gtest/gtest.h>

#include <ctime>

#include "HalClock.h"

namespace {

using hal_clock_test::nowMs;

Rtc::DateTime at(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second) {
  Rtc::DateTime dt;
  dt.year = year;
  dt.month = month;
  dt.day = day;
  dt.hour = hour;
  dt.minute = minute;
  dt.second = second;
  return dt;
}

class HalClockTest : public ::testing::Test {
 protected:
  void SetUp() override {
    rtc_stub::present = true;
    rtc_stub::failReads = false;
    rtc_stub::reads = 0;
    rtc_stub::chip = at(2026, 12, 18, 7, 59, 59);
    nowMs = 1000;
    clock = HalClock{};
    clock.begin();
    clock.setTimezone("SGT-8");  // the firmware's rule for Manila
  }

  HalClock clock;
};

TEST_F(HalClockTest, UnavailableRtcReadsNothing) {
  rtc_stub::present = false;
  HalClock absent;
  absent.begin();
  HalClock::DateTime dt;
  struct tm local {};
  time_t utc = 0;
  EXPECT_FALSE(absent.isAvailable());
  EXPECT_FALSE(absent.getDateTime(dt, true));
  EXPECT_FALSE(absent.localTime(local));
  EXPECT_FALSE(absent.utcNow(utc));
}

TEST_F(HalClockTest, ForcedReadCrossesTheDepartureMinuteInsideTheCacheWindow) {
  HalClock::DateTime dt;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  EXPECT_EQ(dt.hour, 7);
  EXPECT_EQ(dt.minute, 59);
  EXPECT_EQ(dt.second, 59);

  // One second later, well inside the 10 s cache window, the chip has rolled over.
  rtc_stub::chip = at(2026, 12, 18, 8, 0, 0);
  nowMs += 1000;

  struct tm cached {};
  ASSERT_TRUE(clock.localTime(cached));  // unforced: may serve the cache
  EXPECT_EQ(cached.tm_min, 59);

  ASSERT_TRUE(clock.getDateTime(dt, true));  // ON POINT's read
  EXPECT_EQ(dt.hour, 8);
  EXPECT_EQ(dt.minute, 0);
  EXPECT_EQ(dt.second, 0);
}

TEST_F(HalClockTest, EveryForcedReadReachesTheChip) {
  HalClock::DateTime dt;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  ASSERT_TRUE(clock.getDateTime(dt, true));
  ASSERT_TRUE(clock.getDateTime(dt, true));
  EXPECT_EQ(rtc_stub::reads, 3);

  struct tm local {};
  ASSERT_TRUE(clock.localTime(local));  // unforced, within the window: cached
  EXPECT_EQ(rtc_stub::reads, 3);
  nowMs += 10000;
  ASSERT_TRUE(clock.localTime(local));  // window elapsed: re-read
  EXPECT_EQ(rtc_stub::reads, 4);
}

TEST_F(HalClockTest, DateTimeIsUtcWhateverTheTimezoneAndLocalTimeAppliesIt) {
  HalClock::DateTime dt;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  struct tm local {};
  ASSERT_TRUE(clock.localTime(local, true));
  EXPECT_EQ(dt.hour, 7);
  EXPECT_EQ(local.tm_hour, 15);  // UTC+8

  clock.setTimezone("CET-1CEST,M3.5.0,M10.5.0/3");
  ASSERT_TRUE(clock.getDateTime(dt, true));
  ASSERT_TRUE(clock.localTime(local, true));
  EXPECT_EQ(dt.hour, 7);
  EXPECT_EQ(local.tm_hour, 8);  // CET in December
}

TEST_F(HalClockTest, LocalDateRollsIntoTheNewYearBeforeUtcDoes) {
  // 2026-12-31 16:00 UTC is 2027-01-01 00:00 in Manila: the 2027 holiday table applies.
  rtc_stub::chip = at(2026, 12, 31, 16, 0, 0);
  HalClock::DateTime dt;
  struct tm local {};
  ASSERT_TRUE(clock.getDateTime(dt, true));
  ASSERT_TRUE(clock.localTime(local, true));
  EXPECT_EQ(dt.year, 2026);
  EXPECT_EQ(dt.day, 31);
  EXPECT_EQ(dt.weekday, 4);  // Thursday
  EXPECT_EQ(local.tm_year + 1900, 2027);
  EXPECT_EQ(local.tm_mon, 0);
  EXPECT_EQ(local.tm_mday, 1);
  EXPECT_EQ(local.tm_hour, 0);
}

TEST_F(HalClockTest, FailedForcedReadKeepsTheLastGoodReading) {
  HalClock::DateTime dt;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  rtc_stub::failReads = true;
  rtc_stub::chip = at(2026, 12, 18, 9, 0, 0);
  nowMs += 1000;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  EXPECT_EQ(dt.hour, 7);
  EXPECT_EQ(dt.minute, 59);
}

TEST_F(HalClockTest, NoReadingEverIsNoTime) {
  rtc_stub::failReads = true;
  HalClock::DateTime dt;
  struct tm local {};
  EXPECT_FALSE(clock.getDateTime(dt, true));
  EXPECT_FALSE(clock.localTime(local));
}

TEST_F(HalClockTest, ForcedReadsKeepUpstreamsUtcNowFresh) {
  // utcNow advances the cached reading by the time since the last successful chip
  // read and gives up after three missed polls; a forced read counts as a chip read.
  HalClock::DateTime dt;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  time_t first = 0;
  ASSERT_TRUE(clock.utcNow(first));

  rtc_stub::failReads = true;
  nowMs += 25000;
  time_t later = 0;
  ASSERT_TRUE(clock.utcNow(later));
  EXPECT_EQ(later - first, 25);

  nowMs += 10000;  // 35 s since the last good read
  EXPECT_FALSE(clock.utcNow(later));

  rtc_stub::failReads = false;
  ASSERT_TRUE(clock.getDateTime(dt, true));
  EXPECT_TRUE(clock.utcNow(later));
}

TEST_F(HalClockTest, TimezoneChangeDropsTheCache) {
  struct tm local {};
  ASSERT_TRUE(clock.localTime(local));
  const int readsBefore = rtc_stub::reads;
  clock.setTimezone("UTC0");
  ASSERT_TRUE(clock.localTime(local));
  EXPECT_EQ(rtc_stub::reads, readsBefore + 1);
  EXPECT_EQ(local.tm_hour, 7);
}

}  // namespace
