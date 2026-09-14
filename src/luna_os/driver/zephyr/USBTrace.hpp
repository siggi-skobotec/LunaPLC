// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
/** Fixed-storage diagnostic snapshot. No recovery, logging or allocation.
 * Endpoint index = endpoint number + 16 for IN. Events are frozen on the
 * first UDC error or debug-IN transfer pending for 5 s with DTR asserted.
 * A freeze is evidence of stalled progress, not proof of a firmware defect.
 */
struct USBTraceSnapshot {
    uint32_t version, frozen, reason, event_count;
    uint32_t submitted, completed, enqueue_errors, completion_errors;
    uint32_t last_submit_ms, last_complete_ms;
    uint32_t hardware[8]; // sampled ms, ISTAT, ERRSTAT, CTL, STAT, ENDPT2, even BD, odd BD
    uint32_t events[8][5]; // sequence, uptime_ms, kind, endpoint, value
    uint32_t live[12]; // now, driver flags + registers + BDs (8), CDC state/TX/RX (3)
    uint32_t lifecycle[8][5]; // latest reset/enable/disable/abort events, never frozen
};
void setupUSBTrace() noexcept;
void snapshotUSBTrace(unsigned endpoint, unsigned offset, USBTraceSnapshot& out) noexcept;
