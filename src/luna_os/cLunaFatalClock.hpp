// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

#include <zephyr/kernel.h>
#include <zephyr/sys_clock.h>

#if defined(CONFIG_CPU_CORTEX_M)
#include <cmsis_core.h>
#endif

namespace nsLunaPLC::nsFatalClock
{
/*
 * The regular Zephyr SysTick cycle accumulator is advanced by its interrupt.
 * Zephyr locks interrupts before calling the FATAL policy, so a multi-tick
 * deadline based on k_cycle_get_64() can stop progressing. Cortex-M DWT is a
 * free-running CPU counter and remains valid in that state. The supported
 * Luna MCU targets are Cortex-M; the fallback keeps other builds compilable
 * but those targets must validate their fatal-time source before enabling
 * automatic recovery.
 */
inline void start() noexcept
{
#if defined(CONFIG_CPU_CORTEX_M)
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
#if defined(CONFIG_CPU_CORTEX_M7)
    /* Cortex-M7 may implement the optional DWT Lock Access Register. */
    constexpr uint32_t lsr_present = 1UL << 0U;
    constexpr uint32_t lsr_access = 1UL << 1U;
    if ((DWT->LSR & lsr_present) != 0U &&
        (DWT->LSR & lsr_access) != 0U)
    { DWT->LAR = 0xC5ACCE55UL; }
#endif
    /* Keep the shared runtime timing counter monotonic. */
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
#endif
}

[[nodiscard]] inline uint32_t now() noexcept
{
#if defined(CONFIG_CPU_CORTEX_M)
    return DWT->CYCCNT;
#else
    return k_cycle_get_32();
#endif
}

[[nodiscard]] inline uint32_t deadlineAfterMs(uint32_t milliseconds) noexcept
{
    const uint64_t cycles =
#if defined(CONFIG_SOC_MCXA156) || defined(CONFIG_SOC_MCXA346) || defined(CONFIG_SOC_MCXN947)
        /* MCX kernel timers can run at 1 MHz; DWT counts CPU cycles. */
        (static_cast<uint64_t>(SystemCoreClock) * milliseconds) /
#else
        (static_cast<uint64_t>(sys_clock_hw_cycles_per_sec()) * milliseconds) /
#endif
        1000U;
    /* Durations are deliberately capped at 5 s, safely below half a 32-bit
     * wrap at the clock rates of the supported Cortex-M targets. */
    return now() + static_cast<uint32_t>(cycles);
}

[[nodiscard]] inline bool expired(uint32_t deadline) noexcept
{
    return static_cast<int32_t>(now() - deadline) >= 0;
}
}
