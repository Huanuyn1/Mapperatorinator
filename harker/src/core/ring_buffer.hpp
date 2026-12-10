#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace harker {

// Single-producer single-consumer ring buffer. One thread may push while another
// pops without locking, which is what the audio thread needs. Capacity must be a
// power of two.
template <typename T, std::size_t Capacity>
class SpscRing {
  static_assert(Capacity > 0 && (Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");

 public:
  // Returns false when the ring is full.
  bool try_push(const T& value) noexcept {
    const std::size_t write = write_.load(std::memory_order_relaxed);
    const std::size_t read = read_.load(std::memory_order_acquire);
    if (write - read >= Capacity) return false;
    slots_[write & kMask] = value;
    write_.store(write + 1, std::memory_order_release);
    return true;
  }

  // Returns false when the ring is empty.
  bool try_pop(T& out) noexcept {
    const std::size_t read = read_.load(std::memory_order_relaxed);
    const std::size_t write = write_.load(std::memory_order_acquire);
    if (read == write) return false;
    out = slots_[read & kMask];
    read_.store(read + 1, std::memory_order_release);
    return true;
  }

 private:
  static constexpr std::size_t kMask = Capacity - 1;

  // Keep the two indices on separate cache lines so the threads do not contend.
  alignas(64) std::atomic<std::size_t> write_{0};
  alignas(64) std::atomic<std::size_t> read_{0};
  std::array<T, Capacity> slots_{};
};

}  // namespace harker
