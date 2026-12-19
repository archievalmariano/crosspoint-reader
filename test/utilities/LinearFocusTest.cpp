#include <gtest/gtest.h>

#include <vector>

#include "util/LinearFocus.h"

// Fork: two-button boards step through every item and wrap.
TEST(LinearFocus, ForwardVisitsEveryItemThenWraps) {
  constexpr int count = 18;  // the calculator's keys
  std::vector<int> seen;
  int index = 0;
  for (int i = 0; i < count; ++i) {
    seen.push_back(index);
    index = linear_focus::step(index, +1, count);
  }
  EXPECT_EQ(index, 0);
  for (int i = 0; i < count; ++i) EXPECT_EQ(seen[i], i);
}

TEST(LinearFocus, BackwardWrapsToTheLastItem) {
  EXPECT_EQ(linear_focus::step(0, -1, 12), 11);
  EXPECT_EQ(linear_focus::step(11, +1, 12), 0);
  EXPECT_EQ(linear_focus::step(5, -1, 12), 4);
}

TEST(LinearFocus, NoFocusEntersAtTheNearEnd) {
  EXPECT_EQ(linear_focus::step(-1, +1, 12), 0);
  EXPECT_EQ(linear_focus::step(-1, -1, 12), 11);
  EXPECT_EQ(linear_focus::step(12, +1, 12), 0);
}

TEST(LinearFocus, EmptyGridKeepsTheIndex) { EXPECT_EQ(linear_focus::step(-1, +1, 0), -1); }

static_assert(linear_focus::step(17, +1, 18) == 0, "usable at compile time");
