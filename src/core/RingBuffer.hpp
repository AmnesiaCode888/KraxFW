#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

// Fixed-capacity single-threaded ring buffer with zero dynamic allocation.
// Capacity must be a power of two so modulo compiles to a single mask.
template <typename T, size_t Capacity>
class RingBuffer {
    static_assert(Capacity >= 2, "RingBuffer capacity must be >= 2");
    static_assert((Capacity & (Capacity - 1)) == 0, "RingBuffer capacity must be a power of 2");

public:
    bool push(const T& item) {
        const size_t head = head_;
        const size_t next = (head + 1u) & kMask;
        if (next == tail_) {
            ++dropped_;
            return false;
        }
        buf_[head] = item;
        head_ = next;
        return true;
    }

    // Overwrite oldest item when full (ideal for rolling log buffers)
    void pushOverwrite(const T& item) {
        const size_t head = head_;
        const size_t next = (head + 1u) & kMask;
        if (next == tail_) {
            tail_ = (tail_ + 1u) & kMask;
            ++dropped_;
        }
        buf_[head] = item;
        head_ = next;
    }

    bool pop(T& out) {
        const size_t tail = tail_;
        if (tail == head_) {
            return false;
        }
        out = buf_[tail];
        tail_ = (tail + 1u) & kMask;
        return true;
    }

    bool peek(T& out) const {
        if (tail_ == head_) {
            return false;
        }
        out = buf_[tail_];
        return true;
    }

    void clear() {
        head_ = 0;
        tail_ = 0;
    }

    size_t size() const { return (head_ - tail_) & kMask; }
    bool empty() const { return head_ == tail_; }
    bool full() const { return ((head_ + 1u) & kMask) == tail_; }
    static constexpr size_t capacity() { return Capacity - 1u; }
    uint32_t dropped() const { return dropped_; }

private:
    static constexpr size_t kMask = Capacity - 1u;
    T buf_[Capacity];
    size_t head_ = 0;
    size_t tail_ = 0;
    uint32_t dropped_ = 0;
};

} // namespace krax
