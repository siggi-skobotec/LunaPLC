// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
namespace nsLunaPLC {
/** Lifetime 10-kHz callback counters; cycles are DWT, gaps exceed 150 us.
 * Never interprets service gaps as an exact number of missed periods. */
struct sPitDiagnostics {
    uint32_t count = 0, gaps = 0, maximum_gap_cycles = 0;
    uint32_t maximum_cycles = 0, overruns = 0, maximum_tenth_cycles = 0;
    uint32_t frequency = 0;
};
sPitDiagnostics pitDiagnostics() noexcept;
bool pitReady() noexcept;
}
