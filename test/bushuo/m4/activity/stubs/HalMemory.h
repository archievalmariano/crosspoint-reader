#pragma once

struct HalMemory {
  struct Heap {
    unsigned freeBytes = 0, minFreeBytes = 0, largestBlockBytes = 0;
  };
  static Heap getInternalHeap() { return {}; }
  static Heap getPsramHeap() { return {}; }
};
