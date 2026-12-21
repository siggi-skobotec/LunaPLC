// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <cstddef>

namespace nsLunaPLC {
enum class ecMcuRecovery : uint8_t { unsupported, local_soc_reset, host_supervised };
struct sMcuWatchdogSnapshot {
    ecMcuRecovery recovery;
    bool armed;
    uint32_t feeds;
    uint32_t failures;
};
struct sMcuMemorySnapshot { bool valid; uint32_t free_bytes, total_bytes; };
/** Configured addressable memory, separate from allocator-free bytes. */
struct sMcuHardwareSnapshot {
    uint32_t cpu_hz = 0, ram_bytes = 0, flash_bytes = 0;
    uint8_t cores = 0;
};
/** System-lifetime platform API. No virtual calls from the timer ISR.
 * Setup arms an exclusively owned watchdog; completedMainCycle runs in the
 * scheduler thread, never in an ISR. Fatal publication is bounded plain-memory
 * work, with interrupts already locked; it must not allocate, log or wait.
 * Platform implementations own all private hardware/OS state. No delete API.
 */
class vLunaMcu {
public:
    virtual const char* name() const noexcept = 0;
    virtual sMcuHardwareSnapshot hardwareSnapshot() const noexcept { return {}; }
    /** Setup-only factory ID, bytes in increasing hardware-address order.
     * Returns actual length, or zero if unsupported/capacity insufficient.
     * Never substitutes a build ID or an all-zero/all-FF identity. */
    virtual std::size_t uniqueId(uint8_t*, std::size_t) const noexcept { return 0U; }
    /** Current image heap only; not physical SRAM capacity or stack headroom. */
    virtual sMcuMemorySnapshot heapSnapshot() const noexcept = 0;
    virtual bool configureWatchdog(uint32_t timeout_ms) noexcept = 0;
    /** Setup-only policy transition after a successfully verified boot.
     * Stop inherited supervision only if no runtime watchdog has been booked.
     * Unsupported targets return false. Never call from FATAL, a cyclic task,
     * or during an unconfirmed boot trial. Later maintenance may book anew. */
    virtual bool stopInheritedWatchdog() noexcept { return false; }
    virtual bool feedWatchdog(uint64_t now_ms) noexcept = 0;
    virtual void completedMainCycle(uint64_t now_ms) noexcept = 0;
    virtual void communicationProgress() noexcept = 0;
    virtual void publishFatal(uint32_t reason, uint32_t code, int32_t p1,
                              int32_t p2, uint64_t uptime_ms) noexcept = 0;
    virtual sMcuWatchdogSnapshot watchdogSnapshot() const noexcept = 0;
protected:
    ~vLunaMcu() = default;
};
/** Compile-time selected singleton; trivial/static construction only. */
vLunaMcu& platformMcu() noexcept;
}
