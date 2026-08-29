// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>

namespace nsLunaPLC::nsCommunicationBuffer
{
struct sUARTDiagnostics
{
    uint32_t tx_bytes = 0U;
    uint32_t rx_bytes = 0U;
    uint32_t hardware_errors = 0U;
    uint32_t line_errors = 0U;
    uint32_t rx_overruns = 0U;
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
    virtual void kickTx() noexcept = 0;
    [[nodiscard]] virtual bool physicalTxComplete() noexcept = 0;
    [[nodiscard]] virtual sUARTDiagnostics diagnosticsSnapshot() const noexcept = 0;
};
} // namespace nsLunaPLC::nsCommunicationBuffer
