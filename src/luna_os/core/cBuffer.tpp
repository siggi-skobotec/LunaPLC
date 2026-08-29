// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <cstddef>

/**
 * Fixed-storage SPSC ring. One context exclusively produces and one context
 * exclusively consumes. Acquire/release publication makes it safe for the
 * UART IRQ/thread pair without locks or allocation.
 */
template<typename T>
class cBuffer final
{
public:
    [[nodiscard]] bool setup(std::size_t capacity, T* storage) noexcept
    {
        if (capacity < 2U || storage == nullptr) { return false; }
        capacity_ = capacity;
        storage_ = storage;
        clear();
        return true;
    }
    void clear() noexcept
    {
        producer_.store(0U, std::memory_order_relaxed);
        consumer_.store(0U, std::memory_order_relaxed);
    }
    [[nodiscard]] bool isEmpty() const noexcept
    { return producer_.load(std::memory_order_acquire) == consumer_.load(std::memory_order_acquire); }
    [[nodiscard]] std::size_t get_used_size() const noexcept
    {
        const std::size_t in = producer_.load(std::memory_order_acquire);
        const std::size_t out = consumer_.load(std::memory_order_acquire);
        return in >= out ? in - out : capacity_ - out + in;
    }
    [[nodiscard]] std::size_t get_free_size() const noexcept
    { return capacity_ == 0U ? 0U : capacity_ - 1U - get_used_size(); }
    [[nodiscard]] bool push(const T& value) noexcept
    {
        const std::size_t in = producer_.load(std::memory_order_relaxed);
        const std::size_t next = in + 1U == capacity_ ? 0U : in + 1U;
        if (next == consumer_.load(std::memory_order_acquire)) { return false; }
        storage_[in] = value;
        producer_.store(next, std::memory_order_release);
        return true;
    }
    [[nodiscard]] bool pop(T& value) noexcept
    {
        const std::size_t out = consumer_.load(std::memory_order_relaxed);
        if (out == producer_.load(std::memory_order_acquire)) { return false; }
        value = storage_[out];
        consumer_.store(out + 1U == capacity_ ? 0U : out + 1U,
                        std::memory_order_release);
        return true;
    }
private:
    std::atomic<std::size_t> producer_{0U};
    std::atomic<std::size_t> consumer_{0U};
    std::size_t capacity_ = 0U;
    T* storage_ = nullptr;
};
