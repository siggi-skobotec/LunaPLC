// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

namespace nsLunaPLC::nsDevice
{
/** Processing-only fixed policy. Delayed cycles never replay missed probes. */
struct sCanProbePolicy
{
    static constexpr uint32_t pending_limit_ms = 250U;
    static constexpr uint32_t silent_period_ms = 2000U;
    static constexpr uint32_t active_period_ms = 250U;
    static constexpr uint32_t quiet_before_recovery_ms = 500U;
    static bool recover(bool active, bool pending, uint32_t age, bool bus_off) noexcept
    { return !active && ((pending && age >= pending_limit_ms) || bus_off); }
    static uint32_t period(bool active) noexcept
    { return active ? active_period_ms : silent_period_ms; }
    static bool due(uint32_t now, uint32_t deadline) noexcept
    { return static_cast<int32_t>(now - deadline) >= 0; }
};
}
