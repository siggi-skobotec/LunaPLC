// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>

namespace nsL260009Rpmsg
{
struct sDiagnostics
{
    uint32_t enqueued = 0U;
    uint32_t sent = 0U;
    uint32_t queue_drops = 0U;
    uint32_t unavailable_drops = 0U;
    uint32_t send_drops = 0U;
    bool endpoint_ready = false;
};

void start() noexcept;
/** Copies validated batches without waiting, in scheduler context. The bounded
 * worker emits versioned CRC32C frames to Linux, never raw DeSAB or legacy
 * sensor records. Exhaustion returns false and increments queue_drops. */
[[nodiscard]] bool enqueue(const uint8_t* payload, std::size_t size) noexcept;
[[nodiscard]] sDiagnostics diagnostics() noexcept;
} // namespace nsL260009Rpmsg
