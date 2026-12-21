/*
 * Project: Luna-PLC 0.1.3
 * File: cHfTick.hpp; Iteration: 1; Created: 2026-09-14
 * Bounded hardware-event cadence; prepared actions execute in timer ISR context.
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nsLunaPLC {
/** Single-owner divider. Counts serviced interrupts only; never replays gaps. */
class cHfTick {
public:
    static constexpr std::size_t capacity = 8;
    struct Action {
        // Static lifetime, bounded register/atomic operations only. No logs,
        // waiting, allocation, application policy or normal ADC read APIs.
        void (*invoke)(void*) noexcept = nullptr;
        void* context = nullptr;
        uint32_t every_ticks = 1;
    };

    // Setup only, before the timer is enabled. Copies descriptors, not contexts.
    // Failed configuration leaves the previous state unchanged.
    bool configure(uint32_t hz, const Action* actions = nullptr,
                   std::size_t count = 0) noexcept {
        if (hz < 1000 || hz % 1000 != 0 || count > capacity ||
            (count && !actions)) { return false; }
        for (std::size_t i = 0; i < count; ++i) {
            if (!actions[i].invoke || !actions[i].every_ticks) { return false; }
        }
        divisor_ = hz / 1000;
        phase_ = 0;
        count_ = count;
        for (std::size_t i = 0; i < count; ++i) {
            actions_[i] = actions[i];
            remaining_[i] = actions[i].every_ticks;
        }
        return true;
    }

    // ISR only. Time accounting precedes action execution in the caller.
    bool advance() noexcept {
        if (++phase_ != divisor_) { return false; }
        phase_ = 0;
        return true;
    }
    // ISR only; a disabled interval freezes action phases, never accumulates work.
    void runActions() noexcept {
        for (std::size_t i = 0; i < count_; ++i) {
            if (--remaining_[i] == 0) {
                remaining_[i] = actions_[i].every_ticks;
                actions_[i].invoke(actions_[i].context);
            }
        }
    }
private:
    uint32_t divisor_ = 1, phase_ = 0;
    std::size_t count_ = 0;
    std::array<Action, capacity> actions_{};
    std::array<uint32_t, capacity> remaining_{};
};
}
