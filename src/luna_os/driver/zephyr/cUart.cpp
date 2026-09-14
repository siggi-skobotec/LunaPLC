// SPDX-License-Identifier: Apache-2.0

#include "cUart.hpp"
#include "luna_os/cLunaFatalClock.hpp"

#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>

#include <new>
#include <cerrno>
#include <cstdarg>
#include <cstdio>

namespace nsLunaPLC::nsCommunicationBuffer
{
void registerE31bUart(cUART*) noexcept;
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
    const int configure_result = uart_configure(device_, &configuration);
    const bool fixed_configuration_accepted =
        booking.accept_fixed_configuration &&
        (configure_result == -ENOSYS || configure_result == -ENOTSUP);
    if (configure_result != 0 && !fixed_configuration_accepted)
    {
        delete[] tx_storage;
        delete[] rx_storage;
        return ecUARTResult::configuration_failed;
    }
    if ((booking.post_configure != nullptr &&
         !booking.post_configure(device_, hardware_instance_)) ||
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
    registerE31bUart(this);
    return ecUARTResult::ok;
}

bool cUART::writeByte(uint8_t byte) noexcept
{
    if (!isBooked() || panicMode()) { return false; }
    if (!tryAcquireTxProducer())
    { tx_producer_busy_.fetch_add(1U, std::memory_order_relaxed); return false; }
    const bool accepted = !panicMode() && tx_.push(byte);
    if (accepted)
    { updateMaximum(tx_ring_high_watermark_, static_cast<uint32_t>(tx_.get_used_size())); }
    else { tx_no_space_.fetch_add(1U, std::memory_order_relaxed); }
    releaseTxProducer();
    return accepted;
}

ecUARTAtomicWriteResult cUART::tryWrite(
    const uint8_t* data, std::size_t size) noexcept
{
    switch (this->write(data, size))
    {
        case ecUARTResult::ok: return ecUARTAtomicWriteResult::accepted;
        case ecUARTResult::producer_busy: return ecUARTAtomicWriteResult::producer_busy;
        case ecUARTResult::buffer_full: return ecUARTAtomicWriteResult::no_space;
        case ecUARTResult::not_ready:
        case ecUARTResult::already_booked:
        case ecUARTResult::allocation_failed:
        case ecUARTResult::configuration_failed:
            return ecUARTAtomicWriteResult::not_ready;
        case ecUARTResult::invalid_argument:
        default:
            return ecUARTAtomicWriteResult::invalid;
    }
}

ecUARTResult cUART::write(const uint8_t* data, std::size_t size) noexcept
{
    if ((data == nullptr && size != 0U) || !isBooked() || panicMode())
    { return ecUARTResult::invalid_argument; }
    if (!tryAcquireTxProducer())
    {
        tx_producer_busy_.fetch_add(1U, std::memory_order_relaxed);
        return ecUARTResult::producer_busy;
    }
    if (panicMode())
    {
        releaseTxProducer();
        return ecUARTResult::invalid_argument;
    }
    /* cBuffer publishes the producer index once after the complete bounded
     * copy. The IRQ therefore cannot observe a partial diagnostic frame, and
     * long ASCII chunks do not pay one atomic operation per byte. */
    if (!tx_.push(data, size))
    {
        tx_no_space_.fetch_add(1U, std::memory_order_relaxed);
        releaseTxProducer();
        return ecUARTResult::buffer_full;
    }
    updateMaximum(tx_ring_high_watermark_, static_cast<uint32_t>(tx_.get_used_size()));
    releaseTxProducer();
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
    if ((object == nullptr && size != 0U) || !isBooked() || panicMode())
    { return ecUARTResult::invalid_argument; }
    if (!tryAcquireTxProducer()) { return ecUARTResult::producer_busy; }
    if (panicMode())
    {
        releaseTxProducer();
        return ecUARTResult::invalid_argument;
    }
    if (size > txAvailable() / 2U)
    {
        releaseTxProducer();
        return ecUARTResult::buffer_full;
    }
    static constexpr char hex[] = "0123456789ABCDEF";
    const uint8_t* const raw = static_cast<const uint8_t*>(object);
    for (std::size_t index = 0U; index < size; ++index)
    {
        if (!tx_.push(static_cast<uint8_t>(hex[(raw[index] >> 4U) & 0x0FU])) ||
            !tx_.push(static_cast<uint8_t>(hex[raw[index] & 0x0FU])))
        {
            releaseTxProducer();
            return ecUARTResult::buffer_full;
        }
    }
    releaseTxProducer();
    kickTx();
    return ecUARTResult::ok;
}

bool cUART::tryAcquireTxProducer() noexcept
{
    return !tx_producer_gate_.test_and_set(std::memory_order_acquire);
}

void cUART::releaseTxProducer() noexcept
{
    tx_producer_gate_.clear(std::memory_order_release);
}

void cUART::kickTx() noexcept
{
    if (!isBooked() || panicMode() || tx_.isEmpty()) { return; }
    tx_active_.store(true, std::memory_order_release);
    if (runtime_base_ != nullptr) { return; }
    uart_irq_tx_enable(device_);
}

bool cUART::panicDeadlineExpired() const noexcept
{
    return nsLunaPLC::nsFatalClock::expired(panic_deadline_cycles_);
}

bool cUART::panicSendByte(uint8_t byte) noexcept
{
    /*
     * uart_poll_out() is intentionally not used: several low-level drivers
     * implement it with an unbounded hardware-ready loop.  uart_fifo_fill()
     * performs a single readiness attempt, allowing this loop to honour the
     * global FATAL cooldown deadline even when the UART hardware is damaged.
     */
    while (!panicDeadlineExpired())
    {
        if (uart_fifo_fill(device_, &byte, 1) == 1)
        {
            tx_bytes_.fetch_add(1U, std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

void cUART::enterPanicMode(uint32_t deadline_cycles) noexcept
{
    if (!isBooked()) { return; }
    panic_deadline_cycles_ = deadline_cycles;
    panic_mode_.store(true, std::memory_order_release);
    uart_irq_tx_disable(device_);

    /* The ISR may have removed one byte from the ring but not yet written it. */
    if (tx_pending_valid_.exchange(false, std::memory_order_acq_rel) &&
        !panicSendByte(tx_pending_byte_))
    { return; }

    uint8_t byte = 0U;
    while (tx_.pop(byte))
    {
        if (!panicSendByte(byte)) { return; }
    }

    /* Include the final shift-register byte in the bounded drain. */
    while (!panicDeadlineExpired() && uart_irq_tx_complete(device_) == 0) {}
}

std::size_t cUART::panicWrite(const uint8_t* data, std::size_t size) noexcept
{
    if (!panicMode() || data == nullptr) { return 0U; }
    std::size_t written = 0U;
    while (written < size && panicSendByte(data[written])) { ++written; }
    return written;
}

bool cUART::physicalTxComplete() noexcept
{
    if (runtime_base_ != nullptr)
    {
        if (!tx_.isEmpty() || tx_pending_valid_.load(std::memory_order_acquire)) { return false; }
        return runtimeTxComplete();
    }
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
		irq_count_.load(std::memory_order_relaxed),
		maximum_irq_cycles_.load(std::memory_order_relaxed),
		rx_ring_high_watermark_.load(std::memory_order_relaxed),
		irq_budget_exhaustions_.load(std::memory_order_relaxed),
		tx_ring_high_watermark_.load(std::memory_order_relaxed),
		tx_producer_busy_.load(std::memory_order_relaxed),
		tx_no_space_.load(std::memory_order_relaxed),
    };
}

void cUART::irqCallback(const struct device*, void* context) noexcept
{
    cUART* const uart = static_cast<cUART*>(context);
    if (uart != nullptr) { uart->onIrq(); }
}

void cUART::onIrq() noexcept
{
    const uint32_t irq_start_cycles = k_cycle_get_32();
    irq_count_.fetch_add(1U, std::memory_order_relaxed);
    const int errors = uart_err_check(device_);
    if (errors > 0)
    {
        hardware_errors_.fetch_add(1U, std::memory_order_relaxed);
        if ((errors & UART_ERROR_OVERRUN) != 0) { latchOverrun(); }
        if ((errors & ~UART_ERROR_OVERRUN) != 0)
        { line_errors_.fetch_add(1U, std::memory_order_relaxed); }
    }
    (void)uart_irq_update(device_);
	std::size_t pass = 0U;
    for (; pass < maximum_irq_passes && uart_irq_is_pending(device_) != 0; ++pass)
    {
        bool progressed = false;
        if (uart_irq_rx_ready(device_) != 0) { handleRxIrq(); progressed = true; }
        if (uart_irq_tx_ready(device_) != 0) { handleTxIrq(); progressed = true; }
        if (!progressed) { break; }
    }
	if (pass == maximum_irq_passes && uart_irq_is_pending(device_) != 0)
	{
		irq_budget_exhaustions_.fetch_add(1U, std::memory_order_relaxed);
	}
    updateMaximum(maximum_irq_cycles_, k_cycle_get_32() - irq_start_cycles);
}

void cUART::handleRxIrq() noexcept
{
    uint8_t byte = 0U;
	std::size_t serviced = 0U;
    while (serviced < maximum_rx_bytes_per_pass &&
	       uart_irq_rx_ready(device_) != 0)
    {
        const int received = uart_fifo_read(device_, &byte, 1);
        if (received <= 0) { break; }
        rx_bytes_.fetch_add(static_cast<uint32_t>(received), std::memory_order_relaxed);
        if (!rx_.push(byte)) { latchOverrun(); }
		else
		{
			updateMaximum(rx_ring_high_watermark_,
				static_cast<uint32_t>(rx_.get_used_size()));
		}
		serviced += static_cast<std::size_t>(received);
    }
}

void cUART::updateMaximum(
    std::atomic<uint32_t>& destination, uint32_t candidate) noexcept
{
    uint32_t current = destination.load(std::memory_order_relaxed);
    while (candidate > current &&
           !destination.compare_exchange_weak(
               current, candidate,
               std::memory_order_relaxed, std::memory_order_relaxed))
    {
        /* compare_exchange refreshes current; no wait occurs when another
         * context already published an equal or greater observation. */
    }
}

void cUART::handleTxIrq() noexcept
{
	std::size_t serviced = 0U;
    while (serviced < maximum_tx_bytes_per_pass &&
	       uart_irq_tx_ready(device_) != 0)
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
		serviced += static_cast<std::size_t>(sent);
    }
    if (tx_.isEmpty() && !tx_pending_valid_.load(std::memory_order_acquire))
    {
        /* Every queued byte has been handed to the hardware FIFO.  Keeping the
         * TX-ready interrupt enabled until the final stop bit leaves the shift
         * register makes a level-triggered UART immediately tail-chain through
         * empty callbacks for the complete on-wire frame time.  Disable the IRQ
         * now; physicalTxComplete() retains tx_active_ and polls the bounded
         * completion state when a caller actually needs that distinction. */
        uart_irq_tx_disable(device_);
    }
}

void cUART::latchOverrun() noexcept
{
    if (runtime_base_ != nullptr)
    {
        // PIT is the sole runtime writer. No exclusive-access retry loop.
        rx_overruns_.store(rx_overruns_.load(std::memory_order_relaxed) + 1U,
                           std::memory_order_relaxed);
        // Legacy error sink only publishes two fixed atomic scalars.
        if (fatal_latch_) { fatal_latch_->latchUartRxOverrunFromIrq(hardware_instance_); }
        return;
    }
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
