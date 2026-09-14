/* SPDX-License-Identifier: Apache-2.0 */
#ifndef LUNA_OS_MONITOR_CLUNAMONITORTASK_HPP_
#define LUNA_OS_MONITOR_CLUNAMONITORTASK_HPP_

#include "cLunaMonitor.hpp"
#include "luna_os/core/cTaskManager.hpp"

namespace nsLunaPLC::nsMonitor
{
class cLunaMonitorTask final : public cvCycleCallback
{
public:
    using tClock = uint64_t (*)(void*) noexcept;
    cLunaMonitorTask(cLunaMonitorManager& manager, tClock clock, void* clock_context) noexcept
        : cvCycleCallback(ecSchedulerTaskId::luna_monitor), manager_(manager),
          clock_(clock), clock_context_(clock_context) {}
    void onTaskManagerCycle(ecTaskQueue queue, uint32_t) override
    {
        if (queue == ecTaskQueue::fast_run && clock_ != nullptr)
        { manager_.process1kHz(clock_(clock_context_)); }
    }
private:
    cLunaMonitorManager& manager_;
    tClock clock_ = nullptr;
    void* clock_context_ = nullptr;
};
} // namespace nsLunaPLC::nsMonitor
#endif
