#pragma once

// Fork: one-axis focus for boards whose only navigation keys are a pair
// (BoardConfig::hasHorizontalKeys() is false, e.g. the X4 Pro). Each press
// steps through a grid's items in reading order and wraps, so every item stays
// reachable, as on Modern PDA Home and the on-screen keyboard.
namespace linear_focus {

// The index after stepping `delta` (+1 or -1) through `count` items. With no
// item focused (index out of range), forward lands on the first item and back
// on the last.
constexpr int step(const int index, const int delta, const int count) {
  if (count <= 0) return index;
  if (index < 0 || index >= count) return delta > 0 ? 0 : count - 1;
  return ((index + delta) % count + count) % count;
}

}  // namespace linear_focus
