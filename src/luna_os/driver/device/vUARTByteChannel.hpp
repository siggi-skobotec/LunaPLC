// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>

namespace nsLunaPLC::nsCommunicationBuffer
{
enum class ecUARTAtomicWriteResult : uint8_t
{
    accepted = 0U,
    invalid,
    not_ready,
    producer_busy,
    no_space,
};

struct sUARTDiagnostics
{
    uint32_t tx_bytes = 0U;
    uint32_t rx_bytes = 0U;
    uint32_t hardware_errors = 0U;
    uint32_t line_errors = 0U;
    uint32_t rx_overruns = 0U;
    /** Number of entries into the complete Luna UART interrupt callback. */
    uint32_t irq_count = 0U;
    /** Longest single callback execution, expressed in k_cycle_get_32 cycles. */
    uint32_t maximum_irq_cycles = 0U;
    /** Greatest observed number of bytes waiting in the software RX ring. */
    uint32_t rx_ring_high_watermark = 0U;
    /** IRQ returned with more ready work after its fixed service budget. */
    uint32_t irq_budget_exhaustions = 0U;
    /** Greatest observed number of bytes queued for asynchronous transmission. */
    uint32_t tx_ring_high_watermark = 0U;
    /** Non-blocking atomic producers which lost the producer gate race. */
    uint32_t tx_producer_busy = 0U;
    /** Complete atomic chunks rejected because the TX ring lacked capacity. */
    uint32_t tx_no_space = 0U;
};

/**
 * Generic nonblocking byte contract consumed by protocol bookings. The
 * concrete UART owner authoritatively latches RX-overrun FATAL events;
 * transports mirror its counters and must not emit the same fatal twice.
 */
class vUARTByteChannel
{
public:
    virtual ~vUARTByteChannel() = default;
    [[nodiscard]] virtual bool isBooked() const noexcept = 0;
    [[nodiscard]] virtual std::size_t rxAvailable() const noexcept = 0;
    [[nodiscard]] virtual bool readByte(uint8_t& byte) noexcept = 0;
    [[nodiscard]] virtual std::size_t txAvailable() const noexcept = 0;
    [[nodiscard]] virtual bool writeByte(uint8_t byte) noexcept = 0;
    /** Try to publish one complete chunk without waiting or partial visibility. */
    [[nodiscard]] virtual ecUARTAtomicWriteResult tryWrite(
        const uint8_t* data, std::size_t size) noexcept = 0;
    virtual void kickTx() noexcept = 0;
    [[nodiscard]] virtual bool physicalTxComplete() noexcept = 0;
    [[nodiscard]] virtual sUARTDiagnostics diagnosticsSnapshot() const noexcept = 0;
};
} // namespace nsLunaPLC::nsCommunicationBuffer
