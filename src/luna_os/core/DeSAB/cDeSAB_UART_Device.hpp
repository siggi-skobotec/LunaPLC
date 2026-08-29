// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cLunaNet.hpp"
#include "luna_os/driver/device/vUARTByteChannel.hpp"

#include <cstddef>
#include <cstdint>

namespace nsDeSAB
{
/** UART framing/escaping transport. It owns no complete TX packet queue. */
class cDeSAB_UART_Device final : public vDeSABTransport
{
public:
    static constexpr uint8_t marker_prefix = 0xA5U;
    static constexpr uint8_t marker_abort = 0xA0U;
    static constexpr uint8_t marker_start = 0xA1U;
    static constexpr uint8_t escape_aa = 0xA2U;
    static constexpr uint8_t escape_55 = 0xA3U;
    static constexpr uint8_t escape_0f = 0xA4U;
    static constexpr uint8_t escape_a5 = 0xA5U;
    static constexpr uint8_t marker_end = 0xAAU;

    cDeSAB_UART_Device(
        nsLunaPLC::nsCommunicationBuffer::vUARTByteChannel& uart,
        uint16_t physical_instance,
        std::size_t decoded_frame_capacity,
        vDeSABErrorSink* error_sink = nullptr) noexcept;
    ~cDeSAB_UART_Device() override;

    ecDeSABTransportSubmitResult submit(const cPackage& packet) noexcept override;
    void process(vDeSABTransportEvents& events) noexcept override;
    [[nodiscard]] bool isOperational() const noexcept override;
    [[nodiscard]] uint16_t hardwareInstance() const noexcept override { return physical_instance_; }
    [[nodiscard]] const sDeSABTransportDiagnostics& diagnostics() const noexcept override
    { return diagnostics_; }
    [[nodiscard]] sDeSABTransportDiagnostics& diagnosticsForOwner() noexcept override
    { return diagnostics_; }

private:
    enum class ecRxState : uint8_t { waiting_start = 0, in_frame, control, discard };
    enum class ecTxState : uint8_t
    { idle = 0, start_prefix, start_code, data, escape_code, end_prefix, end_code, physical };
    void processRx(vDeSABTransportEvents& events) noexcept;
    void consumeRxByte(uint8_t byte, vDeSABTransportEvents& events) noexcept;
    void appendDecoded(uint8_t byte) noexcept;
    void processTx(vDeSABTransportEvents& events) noexcept;
    [[nodiscard]] bool nextTxByte(uint8_t& byte) noexcept;
    void refreshUartDiagnostics() noexcept;
    void invalidateFrameForLineError() noexcept;
    void report(ecDeSABSeverity severity, ecDeSABError error, uint32_t detail = 0U) noexcept;

    nsLunaPLC::nsCommunicationBuffer::vUARTByteChannel& uart_;
    const uint16_t physical_instance_;
    const std::size_t frame_capacity_;
    vDeSABErrorSink* error_sink_ = nullptr;
    uint8_t* frame_ = nullptr;
    std::size_t frame_size_ = 0U;
    ecRxState rx_state_ = ecRxState::waiting_start;
    ecRxState control_origin_ = ecRxState::waiting_start;
    const cPackage* tx_packet_ = nullptr;
    cPackage::cSerializeCursor tx_cursor_{};
    ecTxState tx_state_ = ecTxState::idle;
    uint8_t tx_escape_code_ = 0U;
    nsLunaPLC::nsCommunicationBuffer::sUARTDiagnostics uart_snapshot_{};
    sDeSABTransportDiagnostics diagnostics_{};
};
} // namespace nsDeSAB
