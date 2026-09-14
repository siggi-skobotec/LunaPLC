// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <atomic>
#include <cstdint>

namespace nsLunaPLC {
enum class ecOperatingProgram : uint8_t {
    setup = 0, main_loop = 1, shutdown = 2, emergency_stop = 3, safe = 4,
};
enum class ecShutdownResult : uint8_t { in_progress, complete, failed };

/** Fixed-storage operating-program arbiter. Requests may originate from ISR or
 * threads; only the scheduler calls beginCycle/completeCycle/reportResult.
 * No deadline on the total shutdown duration. The ordinary scheduler continues
 * to supervise every invocation. SAFE is published only after complete Output.
 * There is deliberately no API for returning to MainLoop or clearing a stop.
 */
class cOperatingProgram final {
public:
    void requestShutdown() noexcept { requests_.fetch_or(1U, std::memory_order_release); }
    void requestEmergencyStop() noexcept { requests_.fetch_or(2U, std::memory_order_release); }
    ecOperatingProgram state() const noexcept { return state_.load(std::memory_order_acquire); }
    bool failed() const noexcept { return failed_.load(std::memory_order_acquire); }

    // Called before the first Input, never during an active Main cycle.
    void beginCycle() noexcept {
        if (active_) return;
        const auto requested = requests_.load(std::memory_order_acquire);
        auto current = state();
        if ((requested & 2U) && !emergency_entered_) {
            current = ecOperatingProgram::emergency_stop;
            emergency_entered_ = true;
        } else if ((requested & 1U) &&
                   (current == ecOperatingProgram::setup || current == ecOperatingProgram::main_loop)) {
            current = ecOperatingProgram::shutdown;
        } else if (current == ecOperatingProgram::setup) {
            current = ecOperatingProgram::main_loop;
        }
        state_.store(current, std::memory_order_release);
        completed_ = false;
        active_ = true;
    }
    void reportResult(ecShutdownResult result) noexcept {
        if (!active_ || (state() != ecOperatingProgram::shutdown &&
                         state() != ecOperatingProgram::emergency_stop)) return;
        if (result != ecShutdownResult::in_progress && result != ecShutdownResult::complete)
            failed_.store(true, std::memory_order_release);
        completed_ = result == ecShutdownResult::complete;
    }
    // Called only after all Output callbacks and timing validation succeeded.
    void completeCycle() noexcept {
        if (!active_) return;
        if (completed_ && !failed()) {
            // An emergency arriving during Shutdown must execute its own cycle.
            if (state() != ecOperatingProgram::shutdown ||
                !(requests_.load(std::memory_order_acquire) & 2U)) {
                state_.store(ecOperatingProgram::safe, std::memory_order_release);
            }
        }
        active_ = false;
    }
private:
    std::atomic<uint8_t> requests_{0};
    std::atomic<ecOperatingProgram> state_{ecOperatingProgram::setup};
    std::atomic<bool> failed_{false};
    bool active_ = false, completed_ = false, emergency_entered_ = false;
};
}
