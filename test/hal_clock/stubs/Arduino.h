#pragma once
// Host stub: a controllable millis() for lib/hal/HalClock.cpp.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace hal_clock_test {
inline unsigned long nowMs = 1;
}  // namespace hal_clock_test

inline unsigned long millis() { return hal_clock_test::nowMs; }
inline void delay(unsigned long ms) { hal_clock_test::nowMs += ms; }
inline void configTzTime(const char*, const char*, const char*) {}
