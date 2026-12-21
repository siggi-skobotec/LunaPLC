// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>

namespace nsGraphics {

// Single producer, single consumer. Caller serializes these short transitions,
// never the actual rendering or transfer. Slot storage belongs to the backend.
enum class ecBuffer : uint8_t { free, rendering, ready, transmitting };

template<size_t Count>
class cFrameQueue {
public:
    static constexpr int none = -1;
    int begin() noexcept
    {
        if (back_ != none) return none;
        for (size_t i = 0; i < Count; ++i) {
            if (state_[i] == ecBuffer::free) {
                state_[i] = ecBuffer::rendering;
                return back_ = int(i);
            }
        }
        return none;
    }
    void cancel() noexcept { release(back_); }
    void discardReady() noexcept { release(ready_); }
    // Only the producer can certify that all samples were written.
    bool publish() noexcept
    {
        if (back_ == none) return false;
        discardReady();
        ready_ = back_;
        state_[ready_] = ecBuffer::ready;
        back_ = none;
        return true;
    }
    int take() noexcept
    {
        if (front_ != none || ready_ == none) return none;
        front_ = ready_;
        state_[front_] = ecBuffer::transmitting;
        ready_ = none;
        return front_;
    }
    void complete() noexcept { release(front_); }
    bool busy() const noexcept { return front_ != none || ready_ != none; }
    bool transmitting() const noexcept { return front_ != none; }
    bool ready() const noexcept { return ready_ != none; }
    ecBuffer state(size_t i) const noexcept { return state_[i]; }
private:
    void release(int& slot) noexcept
    {
        if (slot != none) state_[slot] = ecBuffer::free;
        slot = none;
    }
    ecBuffer state_[Count]{};
    int back_ = none, ready_ = none, front_ = none;
};

} // namespace nsGraphics
