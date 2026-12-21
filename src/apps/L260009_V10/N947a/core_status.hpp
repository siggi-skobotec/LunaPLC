/* Luna-PLC 0.1.3; Iteration: 1; Created: 2026-09-14
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
#include <cstdint>
#include <zephyr/devicetree.h>
namespace n947 {
// Dedicated shared RAM, not either core's BSS/heap/stack. Core0 initializes before
// releasing CPU1; afterwards each aligned word has exactly one writer.
struct CoreStatus {
    volatile uint32_t core0_session;
    volatile uint32_t core1_session;
    volatile uint32_t core1_heartbeat;
    volatile uint32_t stop_request;
    volatile uint32_t stopped;
};
inline CoreStatus& status() noexcept {
    return *reinterpret_cast<CoreStatus*>(DT_REG_ADDR(DT_NODELABEL(core_ipc)));
}
}
