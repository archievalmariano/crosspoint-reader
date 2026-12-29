#pragma once

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

#include "Memory.h"

namespace bushuo {

// A move-only buffer. Allocation is explicit and checked. Logical resize,
// append and insertion never allocate.
template <typename T, size_t Limit>
class Buffer {
 public:
  static_assert(std::is_trivially_copyable_v<T> && std::is_nothrow_default_constructible_v<T>);

  Buffer() = default;
  Buffer(Buffer&& other) noexcept { swap(other); }
  Buffer& operator=(Buffer&& other) noexcept {
    Buffer prior;
    prior.swap(other);
    swap(prior);
    return *this;
  }

  bool borrow(std::span<T> storage) {
    if (storage.size() > Limit || storage_ || borrowed_) return false;
    borrowed_ = storage.data();
    capacity_ = storage.size();
    return true;
  }

  bool prepare(size_t capacity) {
    if (capacity > Limit) return false;
    if (capacity <= capacity_) return true;
    if (borrowed_) return false;
    auto storage = makeUniqueNoThrow<T[]>(capacity);
    if (!storage) return false;
    std::copy_n(data(), size_, storage.get());
    storage_ = std::move(storage);
    capacity_ = capacity;
    return true;
  }

  bool resize(size_t count) {
    if (count > capacity_) return false;
    size_ = count;
    return true;
  }

  bool assign(std::span<const T> values) {
    if (!resize(values.size())) return false;
    if (values.data() != data()) std::copy_n(values.data(), size_, data());
    return true;
  }

  bool append(const T& value) { return insert(size_, value); }

  bool insert(size_t index, const T& value) {
    if (index > size_ || size_ == capacity_) return false;
    const T copy = value;
    std::move_backward(data() + index, end(), end() + 1);
    data()[index] = copy;
    ++size_;
    return true;
  }

  void swap(Buffer& other) noexcept {
    storage_.swap(other.storage_);
    std::swap(borrowed_, other.borrowed_);
    std::swap(size_, other.size_);
    std::swap(capacity_, other.capacity_);
  }

  void clear() { size_ = 0; }
  size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }
  T* data() { return borrowed_ ? borrowed_ : (storage_ ? storage_.get() : &empty_); }
  const T* data() const { return borrowed_ ? borrowed_ : (storage_ ? storage_.get() : &empty_); }
  T* begin() { return data(); }
  T* end() { return data() + size_; }
  const T* begin() const { return data(); }
  const T* end() const { return data() + size_; }
  T& operator[](size_t index) { return data()[index]; }
  const T& operator[](size_t index) const { return data()[index]; }
  std::span<const T> view() const { return {data(), size_}; }

  bool operator==(const Buffer& other) const { return std::equal(begin(), end(), other.begin(), other.end()); }

 private:
  inline static T empty_{};
  std::unique_ptr<T[]> storage_;
  T* borrowed_ = nullptr;
  size_t size_ = 0;
  size_t capacity_ = 0;
};

}  // namespace bushuo
