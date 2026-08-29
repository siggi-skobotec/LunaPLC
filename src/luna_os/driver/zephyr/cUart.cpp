// SPDX-License-Identifier: Apache-2.0

#include "cUart.hpp"

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>

#include <new>
#include <cstdarg>
#include <cstdio>

namespace nsLunaPLC::nsCommunicationBuffer
{
cUART::cUART(const struct device* zephyr_device, uint16_t hardware_instance) noexcept
    : device_(zephyr_device), hardware_instance_(hardware_instance)
{
}

cUART::~cUART() noexcept
{
    if (device_ != nullptr && booked_.load(std::memory_order_relaxed))
    {
        uart_irq_rx_disable(device_);
        uart_irq_tx_disable(device_);
    }
    delete[] tx_storage_;
    delete[] rx_storage_;
}

ecUARTResult cUART::book(
    const sUARTBooking& booking,
    vUARTFatalLatch* fatal_latch) noexcept
{
    if (booked_.load(std::memory_order_acquire)) { return ecUARTResult::already_booked; }
    if (device_ == nullptr || booking.baud_rate == 0U ||
        booking.rx_ring_size < 2U || booking.tx_ring_size < 2U)
    { return ecUARTResult::invalid_argument; }
    if (!device_is_ready(device_)) { return ecUARTResult::not_ready; }

    uint8_t* const rx_storage = new (std::nothrow) uint8_t[booking.rx_ring_size];
    uint8_t* const tx_storage = new (std::nothrow) uint8_t[booking.tx_ring_size];
    if (rx_storage == nullptr || tx_storage == nullptr)
    {
        delete[] tx_storage;
        delete[] rx_storage;
        return ecUARTResult::allocation_failed;
    }
    const struct uart_config configuration = {
        .baudrate = booking.baud_rate,
        .parity = UART_CFG_PARITY_NONE,
        .stop_bits = UART_CFG_STOP_BITS_1,
        .data_bits = UART_CFG_DATA_BITS_8,
        .flow_ctrl = UART_CFG_FLOW_CTRL_NONE,
    };
    if (uart_configure(device_, &configuration) != 0 ||
        uart_irq_callback_user_data_set(device_, &cUART::irqCallback, this) != 0)
    {
        delete[] tx_storage;
        delete[] rx_storage;
        return ecUARTResult::configuration_failed;
    }
    rx_storage_ = rx_storage;
    tx_storage_ = tx_storage;
    if (!rx_.setup(booking.rx_ring_size, rx_storage_) ||
        !tx_.setup(booking.tx_ring_size, tx_storage_))
    {
        delete[] tx_storage_;
        delete[] rx_storage_;
        tx_storage_ = nullptr;
        rx_storage_ = nullptr;
        return ecUARTResult::invalid_argument;
    }
    fatal_latch_ = fatal_latch;
    tx_active_.store(false, std::memory_order_relaxed);
    booked_.store(true, std::memory_order_release);
    uart_irq_tx_disable(device_);
    uart_irq_rx_enable(device_);
    return ecUARTResult::ok;
}

bool cUART::writeByte(uint8_t byte) noexcept
{
    if (!isBooked() || !tx_.push(byte)) { return false; }
    return true;
}

ecUARTResult cUART::write(const uint8_t* data, std::size_t size) noexcept
{
    if ((data == nullptr && size != 0U) || !isBooked())
    { return ecUARTResult::invalid_argument; }
    if (txAvailable() < size) { return ecUARTResult::buffer_full; }
    for (std::size_t index = 0U; index < size; ++index)
    { if (!tx_.push(data[index])) { return ecUARTResult::buffer_full; } }
    kickTx();
    return ecUARTResult::ok;
}

ecUARTResult cUART::printf(
    char* conversion_buffer,
    std::size_t conversion_capacity,
    const char* format,
    ...) noexcept
{
    if (conversion_buffer == nullptr || conversion_capacity == 0U || format == nullptr)
    { return ecUARTResult::invalid_argument; }
    va_list arguments;
    va_start(arguments, format);
    const int length = std::vsnprintf(
        conversion_buffer, conversion_capacity, format, arguments);
    va_end(arguments);
    if (length < 0 || static_cast<std::size_t>(length) >= conversion_capacity)
    { return ecUARTResult::buffer_full; }
    return write(reinterpret_cast<const uint8_t*>(conversion_buffer),
                 static_cast<std::size_t>(length));
}

ecUARTResult cUART::writeHex(const void* object, std::size_t size) noexcept
{
    if (object == nullptr && size != 0U) { return ecUARTResult::invalid_argument; }
    if (size > txAvailable() / 2U) { return ecUARTResult::buffer_full; }
    static constexpr char hex[] = "0123456789ABCDEF";
    const uint8_t* const raw = static_cast<const uint8_t*>(object);
    for (std::size_t index = 0U; index < size; ++index)
    {
        if (!writeByte(static_cast<uint8_t>(hex[(raw[index] >> 4U) & 0x0FU])) ||
            !writeByte(static_cast<uint8_t>(hex[raw[index] & 0x0FU])))
        { return ecUARTResult::buffer_full; }
    }
    kickTx();
    return ecUARTResult::ok;
}

void cUART::kickTx() noexcept
{
    if (!isBooked() || tx_.isEmpty()) { return; }
    tx_active_.store(true, std::memory_order_release);
    uart_irq_tx_enable(device_);
}

bool cUART::physicalTxComplete() noexcept
{
    if (!tx_active_.load(std::memory_order_acquire)) { return true; }
    if (!tx_.isEmpty() || tx_pending_valid_.load(std::memory_order_acquire)) { return false; }
    if (uart_irq_tx_complete(device_) == 0) { return false; }
    tx_active_.store(false, std::memory_order_release);
    uart_irq_tx_disable(device_);
    return true;
}

sUARTDiagnostics cUART::diagnosticsSnapshot() const noexcept
{
    return {
        tx_bytes_.load(std::memory_order_relaxed),
        rx_bytes_.load(std::memory_order_relaxed),
        hardware_errors_.load(std::memory_order_relaxed),
        line_errors_.load(std::memory_order_relaxed),
        rx_overruns_.load(std::memory_order_relaxed),
    };
}

void cUART::irqCallback(const struct device*, void* context) noexcept
{
    cUART* const uart = static_cast<cUART*>(context);
    if (uart != nullptr) { uart->onIrq(); }
}

void cUART::onIrq() noexcept
{
    const int errors = uart_err_check(device_);
    if (errors > 0)
    {
        hardware_errors_.fetch_add(1U, std::memory_order_relaxed);
        if ((errors & UART_ERROR_OVERRUN) != 0) { latchOverrun(); }
        if ((errors & ~UART_ERROR_OVERRUN) != 0)
        { line_errors_.fetch_add(1U, std::memory_order_relaxed); }
    }
    (void)uart_irq_update(device_);
    while (uart_irq_is_pending(device_) != 0)
    {
        bool progressed = false;
        if (uart_irq_rx_ready(device_) != 0) { handleRxIrq(); progressed = true; }
        if (uart_irq_tx_ready(device_) != 0) { handleTxIrq(); progressed = true; }
        if (!progressed) { break; }
    }
}

void cUART::handleRxIrq() noexcept
{
    uint8_t byte = 0U;
    while (uart_irq_rx_ready(device_) != 0)
    {
        const int received = uart_fifo_read(device_, &byte, 1);
        if (received <= 0) { break; }
        rx_bytes_.fetch_add(static_cast<uint32_t>(received), std::memory_order_relaxed);
        if (!rx_.push(byte)) { latchOverrun(); }
    }
}

void cUART::handleTxIrq() noexcept
{
    while (uart_irq_tx_ready(device_) != 0)
    {
        if (!tx_pending_valid_.load(std::memory_order_relaxed))
        {
            if (!tx_.pop(tx_pending_byte_)) { break; }
            tx_pending_valid_.store(true, std::memory_order_release);
        }
        const int sent = uart_fifo_fill(device_, &tx_pending_byte_, 1);
        if (sent <= 0) { break; }
        tx_pending_valid_.store(false, std::memory_order_release);
        tx_bytes_.fetch_add(static_cast<uint32_t>(sent), std::memory_order_relaxed);
    }
    if (tx_.isEmpty() && !tx_pending_valid_.load(std::memory_order_acquire) &&
        uart_irq_tx_complete(device_) != 0)
    {
        tx_active_.store(false, std::memory_order_release);
        uart_irq_tx_disable(device_);
    }
}

void cUART::latchOverrun() noexcept
{
    rx_overruns_.fetch_add(1U, std::memory_order_relaxed);
    if (fatal_latch_ != nullptr)
    { fatal_latch_->latchUartRxOverrunFromIrq(hardware_instance_); }
}
} // namespace nsLunaPLC::nsCommunicationBuffer

namespace nsLunaPLC
{
namespace
{
ecLunaNamespaceResult rejectUartSubpath(
    void*, cLunaStringView, cLunaStringView,
    sLunaNamespaceResolvedObject&) noexcept
{ return ecLunaNamespaceResult::unsupported_subpath; }
}
const sLunaNamespaceObjectTypeInfo&
sLunaNamespaceObjectTraits<nsCommunicationBuffer::cUART>::typeInfo() noexcept
{
    static const sLunaNamespaceObjectTypeInfo info{"cUART", &rejectUartSubpath};
    return info;
}
} // namespace nsLunaPLC
