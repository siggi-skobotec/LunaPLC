// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cPackage.hpp"

#include <cstddef>
#include <cstdint>

namespace nsDeSAB
{
class vDeSABTransport;

enum class ecDeSABTransportSubmitResult : uint8_t
{
    accepted = 0,
    busy,
    failed,
};

struct sDeSABTransportDiagnostics
{
    uint32_t packets_transmitted = 0U;
    uint32_t packets_received = 0U;
    uint32_t ack = 0U;
    uint32_t nack = 0U;
    uint32_t timeout = 0U;
    uint32_t retry = 0U;
    uint32_t tx_bytes = 0U;
    uint32_t rx_bytes = 0U;
    uint32_t tx_frames = 0U;
    uint32_t rx_frames = 0U;
    uint32_t frame_error = 0U;
    uint32_t crc_error = 0U;
    uint32_t oversize_frame = 0U;
    uint32_t aborted_frame = 0U;
    uint32_t resync_event = 0U;
    uint32_t uart_hw_error = 0U;
    uint32_t uart_rx_overrun = 0U;
    uint32_t transport_rx_overflow = 0U;
    uint32_t physical_tx_failure = 0U;
};

class vDeSABTransportEvents
{
public:
    virtual ~vDeSABTransportEvents() = default;
    virtual void onDeSABFrame(
        vDeSABTransport& transport,
        const uint8_t* bytes,
        std::size_t size) noexcept = 0;
    virtual void onDeSABTransmitComplete(
        vDeSABTransport& transport,
        const cPackage& packet,
        bool success) noexcept = 0;
};

/**
 * One network-owned physical attachment. submit() only borrows a packet until
 * exactly one completion event. process() is called solely by the owning
 * cLunaNet from its 1-kHz context.
 */
class vDeSABTransport
{
public:
    virtual ~vDeSABTransport() = default;
    virtual ecDeSABTransportSubmitResult submit(const cPackage& packet) noexcept = 0;
    virtual void process(vDeSABTransportEvents& events) noexcept = 0;
    [[nodiscard]] virtual bool isOperational() const noexcept = 0;
    [[nodiscard]] virtual uint16_t hardwareInstance() const noexcept = 0;
    [[nodiscard]] virtual const sDeSABTransportDiagnostics& diagnostics() const noexcept = 0;
    [[nodiscard]] virtual sDeSABTransportDiagnostics& diagnosticsForOwner() noexcept = 0;
};
} // namespace nsDeSAB
