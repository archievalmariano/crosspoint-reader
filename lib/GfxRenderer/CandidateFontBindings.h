#pragma once

#ifdef BUSHUO_ENABLED
#include <EpdFontFamily.h>

#include <array>
#include <optional>

class SdCardFont;

// Non-owning fixed slots, accessed under the renderer lock. The whole pair is
// checked before publication and is released before its owner destroys a font.
class CandidateFontBindings {
 public:
  struct Entry {
    int id;
    SdCardFont* sd;
    EpdFontFamily family;
  };

  template <typename Occupied>
  bool bind(const void* owner, const Entry& first, const Entry& second, Occupied occupied) {
    if (!owner || owner_ || first.id == 0 || second.id == 0 || first.id == second.id || !first.sd || !second.sd ||
        first.sd == second.sd || occupied(first.id) || occupied(second.id))
      return false;
    entries_[0].emplace(first);
    entries_[1].emplace(second);
    owner_ = owner;
    return true;
  }

  void unbind(const void* owner) {
    if (owner_ != owner) return;
    entries_ = {};
    owner_ = nullptr;
  }

  const Entry* find(int id) const {
    for (const auto& entry : entries_) {
      if (entry && entry->id == id) return &*entry;
    }
    return nullptr;
  }

 private:
  std::array<std::optional<Entry>, 2> entries_{};
  const void* owner_ = nullptr;
};
#endif
