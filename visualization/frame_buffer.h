#ifndef FRAME_BUFFER_H
#define FRAME_BUFFER_H

#include "signal_type.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <vector>

// A lock-free single-producer single-consumer (SPSC) ring buffer for collecting
// and consuming audio samples without allocating or locking on the audio thread.
class FrameBuffer {
 public:
  // Once the buffer exceeds `max_size`, new samples will be dropped to bound
  // memory usage if the consumer lags.
  explicit FrameBuffer(std::size_t max_size)
      : capacity_(std::max<std::size_t>(max_size, 1) + 1),
        ring_(capacity_, 0.0f) {}

  // Consume all currently buffered samples into `dst`. Reuses `dst`'s capacity.
  void Consume(std::vector<SignalType>* dst) {
    dst->clear();
    const std::size_t head = head_.load(std::memory_order_acquire);
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    if (head == tail) {
      return;
    }

    if (head > tail) {
      dst->insert(dst->end(), ring_.begin() + static_cast<std::ptrdiff_t>(tail),
                  ring_.begin() + static_cast<std::ptrdiff_t>(head));
    } else {
      dst->insert(dst->end(), ring_.begin() + static_cast<std::ptrdiff_t>(tail),
                  ring_.end());
      dst->insert(dst->end(), ring_.begin(),
                  ring_.begin() + static_cast<std::ptrdiff_t>(head));
    }
    tail_.store(head, std::memory_order_release);
  }

  // Add a single sample from the producer thread.
  void Add(SignalType signal) {
    const std::size_t head = head_.load(std::memory_order_relaxed);
    const std::size_t next_head = (head + 1) % capacity_;
    if (next_head == tail_.load(std::memory_order_acquire)) {
      return;
    }
    ring_[head] = signal;
    head_.store(next_head, std::memory_order_release);
  }

  // Add a block of samples from the producer thread.
  void AddBlock(const SignalType* samples, unsigned int count) {
    std::size_t head = head_.load(std::memory_order_relaxed);
    const std::size_t tail = tail_.load(std::memory_order_acquire);
    const std::size_t free_slots =
        (tail + capacity_ - head - 1) % capacity_;
    const std::size_t to_write =
        std::min<std::size_t>(count, free_slots);

    for (std::size_t i = 0; i < to_write; ++i) {
      ring_[head] = samples[i];
      head = (head + 1) % capacity_;
    }
    head_.store(head, std::memory_order_release);
  }

 private:
  const std::size_t capacity_;
  std::vector<SignalType> ring_;
  std::atomic<std::size_t> head_{0};
  std::atomic<std::size_t> tail_{0};
};

#endif /* FRAME_BUFFER_H */
