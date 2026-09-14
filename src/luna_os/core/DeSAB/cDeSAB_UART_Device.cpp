// SPDX-License-Identifier: Apache-2.0

#include "cDeSAB_UART_Device.hpp"

#include <new>

namespace nsDeSAB
{
cDeSAB_UART_Device::cDeSAB_UART_Device(
    nsLunaPLC::nsCommunicationBuffer::vUARTByteChannel& uart,
    uint16_t physical_instance,
    std::size_t decoded_frame_capacity,
    vDeSABErrorSink* error_sink) noexcept
    : uart_(uart),
      physical_instance_(physical_instance),
      frame_capacity_(decoded_frame_capacity),
      error_sink_(error_sink),
      frame_(decoded_frame_capacity >= cPackage::max_serialized_size
                 ? new (std::nothrow) uint8_t[decoded_frame_capacity]
                 : nullptr)
{
    uart_snapshot_ = uart_.diagnosticsSnapshot();
}

cDeSAB_UART_Device::~cDeSAB_UART_Device() { delete[] frame_; }

bool cDeSAB_UART_Device::isOperational() const noexcept
{ return frame_ != nullptr && uart_.isBooked(); }

ecDeSABTransportSubmitResult cDeSAB_UART_Device::submit(const cPackage& packet) noexcept
{
    if (!isOperational() || !packet.isStructurallySerializable())
    { return ecDeSABTransportSubmitResult::failed; }
    if (tx_packet_ != nullptr) { return ecDeSABTransportSubmitResult::busy; }
    tx_packet_ = &packet;
    tx_cursor_.reset(packet);
    tx_state_ = ecTxState::start_prefix;
    tx_escape_code_ = 0U;
    return ecDeSABTransportSubmitResult::accepted;
}

void cDeSAB_UART_Device::process(vDeSABTransportEvents& events) noexcept
{
    refreshUartDiagnostics();
    processRx(events);
    processTx(events);
    refreshUartDiagnostics();
}

void cDeSAB_UART_Device::processRx(vDeSABTransportEvents& events) noexcept
{
    uint8_t byte = 0U;
    std::size_t processed = 0U;
    while (processed < config::uart_rx_process_bytes_per_tick &&
           uart_.readByte(byte))
    {
        consumeRxByte(byte, events);
        ++processed;
    }
}

void cDeSAB_UART_Device::appendDecoded(uint8_t byte) noexcept
{
    if (frame_size_ < frame_capacity_)
    {
        frame_[frame_size_++] = byte;
        return;
    }
    ++diagnostics_.oversize_frame;
    ++diagnostics_.frame_error;
    report(ecDeSABSeverity::warning, ecDeSABError::oversize_frame);
    frame_size_ = 0U;
    rx_state_ = ecRxState::discard;
}

void cDeSAB_UART_Device::consumeRxByte(
    uint8_t byte,
    vDeSABTransportEvents& events) noexcept
{
    if (rx_state_ == ecRxState::waiting_start || rx_state_ == ecRxState::discard)
    {
        if (byte == marker_prefix)
        {
            control_origin_ = rx_state_;
            rx_state_ = ecRxState::control;
        }
        return;
    }
    if (rx_state_ == ecRxState::in_frame)
    {
        if (byte == marker_prefix)
        {
            control_origin_ = ecRxState::in_frame;
            rx_state_ = ecRxState::control;
        }
        else { appendDecoded(static_cast<uint8_t>(byte ^ 0xAAU)); }
        return;
    }

    if (byte == marker_start)
    {
        if (control_origin_ == ecRxState::in_frame)
        {
            ++diagnostics_.resync_event;
            ++diagnostics_.frame_error;
        }
        frame_size_ = 0U;
        rx_state_ = ecRxState::in_frame;
        return;
    }
    if (byte == marker_end)
    {
        if (control_origin_ == ecRxState::in_frame)
        {
            ++diagnostics_.rx_frames;
            events.onDeSABFrame(*this, frame_, frame_size_);
        }
        frame_size_ = 0U;
        rx_state_ = ecRxState::waiting_start;
        return;
    }
    if (byte == marker_abort)
    {
        if (control_origin_ == ecRxState::in_frame) { ++diagnostics_.aborted_frame; }
        frame_size_ = 0U;
        rx_state_ = ecRxState::waiting_start;
        return;
    }
    if (control_origin_ == ecRxState::in_frame &&
        (byte == escape_aa || byte == escape_55 ||
         byte == escape_0f || byte == escape_a5))
    {
        const uint8_t decoded = byte == escape_aa ? 0xAAU :
                                byte == escape_55 ? 0x55U :
                                byte == escape_0f ? 0x0FU : 0xA5U;
        rx_state_ = ecRxState::in_frame;
        appendDecoded(decoded);
        return;
    }

    if (control_origin_ == ecRxState::in_frame)
    {
        ++diagnostics_.frame_error;
        report(ecDeSABSeverity::warning, ecDeSABError::transport_frame_error, byte);
    }
    frame_size_ = 0U;
    rx_state_ = control_origin_ == ecRxState::discard
        ? ecRxState::discard : ecRxState::waiting_start;
}

bool cDeSAB_UART_Device::nextTxByte(uint8_t& byte) noexcept
{
    switch (tx_state_)
    {
        case ecTxState::start_prefix:
            byte = marker_prefix; tx_state_ = ecTxState::start_code; return true;
        case ecTxState::start_code:
            byte = marker_start; tx_state_ = ecTxState::data; return true;
        case ecTxState::escape_code:
            byte = tx_escape_code_; tx_state_ = ecTxState::data; return true;
        case ecTxState::end_prefix:
            byte = marker_prefix; tx_state_ = ecTxState::end_code; return true;
        case ecTxState::end_code:
            byte = marker_end; tx_state_ = ecTxState::physical; return true;
        case ecTxState::data:
        {
            uint8_t raw = 0U;
            if (!tx_cursor_.next(raw))
            { tx_state_ = ecTxState::end_prefix; return nextTxByte(byte); }
            if (raw == 0xAAU || raw == 0x55U || raw == 0x0FU || raw == 0xA5U)
            {
                tx_escape_code_ = raw == 0xAAU ? escape_aa :
                                  raw == 0x55U ? escape_55 :
                                  raw == 0x0FU ? escape_0f : escape_a5;
                byte = marker_prefix;
                tx_state_ = ecTxState::escape_code;
            }
            else { byte = static_cast<uint8_t>(raw ^ 0xAAU); }
            return true;
        }
        case ecTxState::idle:
        case ecTxState::physical:
        default:
            return false;
    }
}

void cDeSAB_UART_Device::processTx(vDeSABTransportEvents& events) noexcept
{
    bool wrote = false;
    std::size_t processed = 0U;
    while (tx_packet_ != nullptr && tx_state_ != ecTxState::physical &&
           uart_.txAvailable() != 0U &&
           processed < config::uart_tx_process_bytes_per_tick)
    {
        uint8_t byte = 0U;
        if (!nextTxByte(byte)) { break; }
        if (!uart_.writeByte(byte)) { break; }
        wrote = true;
        ++processed;
    }
    if (wrote) { uart_.kickTx(); }
    if (tx_packet_ != nullptr && tx_state_ == ecTxState::physical &&
        uart_.physicalTxComplete())
    {
        const cPackage* const completed = tx_packet_;
        tx_packet_ = nullptr;
        tx_state_ = ecTxState::idle;
        ++diagnostics_.tx_frames;
        events.onDeSABTransmitComplete(*this, *completed, true);
    }
}

void cDeSAB_UART_Device::refreshUartDiagnostics() noexcept
{
    const auto current = uart_.diagnosticsSnapshot();
    if (current.line_errors != uart_snapshot_.line_errors ||
        current.hardware_errors != uart_snapshot_.hardware_errors)
    {
        invalidateFrameForLineError();
        report(ecDeSABSeverity::warning, ecDeSABError::uart_line_error);
    }
    diagnostics_.tx_bytes = current.tx_bytes;
    diagnostics_.rx_bytes = current.rx_bytes;
    diagnostics_.uart_hw_error = current.hardware_errors;
    diagnostics_.uart_rx_overrun = current.rx_overruns;
    uart_snapshot_ = current;
}

void cDeSAB_UART_Device::invalidateFrameForLineError() noexcept
{
    if (frame_size_ != 0U) { ++diagnostics_.frame_error; }
    frame_size_ = 0U;
    rx_state_ = ecRxState::waiting_start;
}

void cDeSAB_UART_Device::report(
    ecDeSABSeverity severity, ecDeSABError error, uint32_t detail) noexcept
{ if (error_sink_ != nullptr) { error_sink_->reportDeSABError(severity, error, detail); } }
} // namespace nsDeSAB
