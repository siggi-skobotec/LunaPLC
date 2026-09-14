// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

namespace nsLunaPLC::nsCommunicationBuffer { class cUART; }
namespace nsLunaPLC::nsMonitor { class cLunaMonitorLoggingService; }

namespace nsLunaPLC::nsLogging
{
struct sLunaLogDiagnostics
{
    uint32_t dropped_chunks = 0U;
    uint32_t dropped_bytes = 0U;
    uint32_t panic_dropped_bytes = 0U;
};

/**
 * Route Zephyr's deferred log output through LunaMonitor's Logging service.
 *
 * The regular producer is Zephyr's single log-processing thread.  Output is
 * accepted into cUART's bounded TX ring or dropped as one complete formatter
 * chunk; it never waits for UART hardware and therefore cannot delay an SPS
 * cycle.  The stock polling UART backend is disabled only after this handover
 * succeeds, so early-boot diagnostics remain available.
 */
[[nodiscard]] bool attach(
    nsMonitor::cLunaMonitorLoggingService& service,
    nsCommunicationBuffer::cUART& panic_uart) noexcept;
[[nodiscard]] sLunaLogDiagnostics diagnostics() noexcept;

/** Prepare the attached UART for Zephyr LOG_PANIC() with one absolute deadline. */
void preparePanic(uint32_t deadline_cycles) noexcept;
}
