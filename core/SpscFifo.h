#pragma once
// Single-producer / single-consumer lock-free ring buffer.
// Producer: the operating system's MIDI thread. Consumer: the app.
// No locks, no allocation after construction.

#include <atomic>
#include <cstddef>
#include <memory>

namespace swtd::br41nrod
{
    template <typename T>
    class SpscFifo
    {
    public:
        explicit SpscFifo (size_t capacityPowerOfTwo)
            : capacity (roundUp (capacityPowerOfTwo)), mask (capacity - 1), slots (new T[capacity]) {}

        // Called from the producer thread only. Returns false when full (event is dropped).
        bool push (const T& item) noexcept
        {
            const auto w = writePos.load (std::memory_order_relaxed);
            const auto r = readPos.load (std::memory_order_acquire);
            if (w - r >= capacity)
            {
                dropped.fetch_add (1, std::memory_order_relaxed);
                return false;
            }
            slots[w & mask] = item;
            writePos.store (w + 1, std::memory_order_release);
            return true;
        }

        // Called from the consumer thread only.
        bool pop (T& out) noexcept
        {
            const auto r = readPos.load (std::memory_order_relaxed);
            const auto w = writePos.load (std::memory_order_acquire);
            if (r == w)
                return false;
            out = slots[r & mask];
            readPos.store (r + 1, std::memory_order_release);
            return true;
        }

        size_t size() const noexcept
        {
            return writePos.load (std::memory_order_acquire) - readPos.load (std::memory_order_acquire);
        }

        size_t getCapacity() const noexcept { return capacity; }
        size_t getDropped() const noexcept  { return dropped.load (std::memory_order_relaxed); }

    private:
        static size_t roundUp (size_t n)
        {
            size_t p = 1;
            while (p < n) p <<= 1;
            return p < 2 ? 2 : p;
        }

        const size_t capacity, mask;
        std::unique_ptr<T[]> slots;
        alignas (64) std::atomic<size_t> writePos { 0 };
        alignas (64) std::atomic<size_t> readPos { 0 };
        alignas (64) std::atomic<size_t> dropped { 0 };
    };
}
