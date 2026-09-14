// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

namespace nsLunaPLC
{
bool binaryPanicActive() noexcept;
/** Terminal central entry; never returns. Thread mode may keep monitor PIT alive. */
[[noreturn]] void enterBinaryPanic(unsigned int reason, const void* esf = nullptr) noexcept;
/** Publish a consistent fixed diagnostic record in normal processing context. */
void cacheFatalCan(unsigned bus, uint32_t rx, uint32_t drops,
                   uint32_t tx, uint32_t errors) noexcept;
void recordFatalLocation(uint32_t pc) noexcept;
struct sLunaRetainedFatalSnapshot
{
    bool valid = false;
    uint32_t boot_sequence = 0U;
    uint32_t reason = 0U;
    uint32_t luna_code = 0U;
    int32_t param1 = 0;
    int32_t param2 = 0;
    uint64_t uptime_ms = 0U;
};

/** Retain the Luna event which intentionally enters Zephyr's fatal path. */
void recordFatalSystemMessage(
    uint32_t code, int32_t param1, int32_t param2, uint64_t uptime_ms) noexcept;
/** Non-destructive boot-time/runtime view of the retained warm-reset record. */
[[nodiscard]] sLunaRetainedFatalSnapshot retainedFatalSnapshot() noexcept;
}
