#ifndef _RING_H
#define _RING_H

#include <stdint.h>
#include <atomic>

// A ring between one producer and one consumer: on the Teensy, loop()
// on one side and the CPU's batch interrupt on the other. Neither side ever
// waits, and N must be a power of two.
template <typename T, uint16_t N>
class Ring {
  static_assert((N & (N - 1)) == 0, "N must be a power of two");

  private:
    T buf[N];
    std::atomic<uint16_t> head{0};  // the producer's: where the next byte goes
    std::atomic<uint16_t> tail{0};  // the consumer's: the next byte to take

  public:
    bool push(const T &value) {
      uint16_t h = head.load(std::memory_order_relaxed);
      if ((uint16_t)(h - tail.load(std::memory_order_acquire)) >= N) return false;
      buf[h & (N - 1)] = value;
      head.store((uint16_t)(h + 1), std::memory_order_release);
      return true;
    }

    bool pop(T &value) {
      uint16_t t = tail.load(std::memory_order_relaxed);
      if (t == head.load(std::memory_order_acquire)) return false;
      value = buf[t & (N - 1)];
      tail.store((uint16_t)(t + 1), std::memory_order_release);
      return true;
    }

    bool empty() const { return tail.load(std::memory_order_acquire) == head.load(std::memory_order_acquire); }
    bool full() const { return (uint16_t)(head.load(std::memory_order_acquire) - tail.load(std::memory_order_acquire)) >= N; }
    uint16_t count() const { return (uint16_t)(head.load(std::memory_order_acquire) - tail.load(std::memory_order_acquire)); }

    // The consumer's way to throw away what is waiting.
    void drop() { tail.store(head.load(std::memory_order_acquire), std::memory_order_release); }
};

template <uint16_t N>
using ByteRing = Ring<uint8_t, N>;

#endif
