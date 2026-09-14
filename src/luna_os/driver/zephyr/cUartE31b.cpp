// SPDX-License-Identifier: Apache-2.0
#include "cUart.hpp"
#include "luna_os/cLunaFatalClock.hpp"
#include <zephyr/kernel.h>
#include <zephyr/drivers/uart.h>
#if defined(LUNA_E31B_PIT_UART)
#include <fsl_lpuart.h>
#include <zephyr/sys/printk.h>
#endif

namespace nsLunaPLC::nsCommunicationBuffer
{
namespace
{
cUART* pool[16]{};
cUART* monitor = nullptr;
bool owned = false;
std::atomic<bool> panic_timer{false};
std::atomic<uint32_t> panic_progress{0U};
}

// Called only during setup after each successful booking.
void registerE31bUart(cUART* uart) noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    if (uart->hardwareInstance() < 16U) { pool[uart->hardwareInstance()] = uart; }
#else
    (void)uart;
#endif
}

void cUART::takeOverRuntime() noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    LPUART_Type* const bases[] = LPUART_BASE_PTRS;
    const IRQn_Type irqs[] = LPUART_RX_TX_IRQS;
    const auto key = irq_lock();
    for (auto* uart : pool)
    {
        if (uart == nullptr) { continue; }
        auto* base = bases[uart->hardware_instance_];
        LPUART_DisableInterrupts(base, 0xFFFFFFFFU);
        NVIC_DisableIRQ(irqs[uart->hardware_instance_]);
        NVIC_ClearPendingIRQ(irqs[uart->hardware_instance_]);
        (void)uart_irq_callback_user_data_set(uart->device_, nullptr, nullptr);
        uart->runtime_base_ = base;
        if (uart->hardware_instance_ == 0U) { monitor = uart; }
    }
    owned = true;
    irq_unlock(key);
#endif
}

void cUART::pollRxHardware() noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    auto* base = static_cast<LPUART_Type*>(runtime_base_);
    const uint32_t status = base->STAT;
    constexpr uint32_t errors = LPUART_STAT_OR_MASK | LPUART_STAT_NF_MASK |
        LPUART_STAT_FE_MASK | LPUART_STAT_PF_MASK;
    if ((status & errors) != 0U)
    {
        hardware_errors_.store(hardware_errors_.load(std::memory_order_relaxed) + 1U,
                               std::memory_order_relaxed);
        if ((status & LPUART_STAT_OR_MASK) != 0U) { latchOverrun(); }
        if ((status & (errors & ~LPUART_STAT_OR_MASK)) != 0U)
        { line_errors_.store(line_errors_.load(std::memory_order_relaxed) + 1U,
                             std::memory_order_relaxed); }
        LPUART_ClearStatusFlags(base, status & errors);
    }
    uint32_t count = (base->WATER & LPUART_WATER_RXCOUNT_MASK) >> LPUART_WATER_RXCOUNT_SHIFT;
    if (count > 4U) { count = 4U; }
    if (count == 0U) { return; }
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t byte = LPUART_ReadByte(base);
        if (!rx_.push(byte)) { latchOverrun(); }
    }
    rx_bytes_.store(rx_bytes_.load(std::memory_order_relaxed) + count, std::memory_order_relaxed);
    const auto used = static_cast<uint32_t>(rx_.get_used_size());
    if (used > rx_ring_high_watermark_.load(std::memory_order_relaxed))
    { rx_ring_high_watermark_.store(used, std::memory_order_relaxed); }
#endif
}

void cUART::pollTxHardware() noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    if (!tx_active_.load(std::memory_order_acquire)) { return; }
    auto* base = static_cast<LPUART_Type*>(runtime_base_);
    const uint32_t occupied = (base->WATER & LPUART_WATER_TXCOUNT_MASK) >> LPUART_WATER_TXCOUNT_SHIFT;
    const uint32_t free = occupied < 4U ? 4U - occupied : 0U;
    uint32_t sent = 0U;
    // Preserve the byte removed by the previous IRQ during setup handoff.
    for (; sent < free; ++sent)
    {
        uint8_t byte;
        if (tx_pending_valid_.load(std::memory_order_relaxed))
        { byte = tx_pending_byte_; tx_pending_valid_.store(false, std::memory_order_relaxed); }
        else if (!tx_.pop(byte)) { break; }
        LPUART_WriteByte(base, byte);
    }
    tx_bytes_.store(tx_bytes_.load(std::memory_order_relaxed) + sent, std::memory_order_relaxed);
    // Single core: the producer cannot run during this ISR. TC is evaluated
    // separately; tx_active only controls FIFO work.
    if (tx_.isEmpty() && !tx_pending_valid_.load(std::memory_order_relaxed))
    { tx_active_.store(false, std::memory_order_release); }
#endif
}

bool cUART::runtimeTxComplete() const noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    return (static_cast<LPUART_Type*>(runtime_base_)->STAT & LPUART_STAT_TC_MASK) != 0U;
#else
    return false;
#endif
}

void cUART::pollRuntime() noexcept
{
    if (!owned) { return; }
    for (auto* uart : pool) { if (uart) { uart->pollRxHardware(); } }
    for (auto* uart : pool) { if (uart) { uart->pollTxHardware(); } }
}
void cUART::pollPanic() noexcept
{
    if (monitor && panic_timer.load(std::memory_order_acquire))
    {
        monitor->pollTxHardware();
        panic_progress.store(panic_progress.load(std::memory_order_relaxed) + 1U, std::memory_order_relaxed);
    }
}
uint32_t cUART::panicProgress() noexcept { return panic_progress.load(std::memory_order_relaxed); }
void cUART::drainPanicFallback(uint32_t deadline) noexcept
{
    (void)irq_lock();
    selectPanicTimer(false);
    while (monitor && !nsFatalClock::expired(deadline)) { monitor->pollTxHardware(); }
}
bool cUART::panicUsesTimer() noexcept { return panic_timer.load(std::memory_order_acquire); }
bool cUART::fatalUartDiagnostics(unsigned index, sUARTDiagnostics& result) noexcept
{
    if (index >= 16U || !pool[index]) { return false; }
    result = pool[index]->diagnosticsSnapshot();
    return true;
}
void cUART::selectPanicTimer(bool enabled) noexcept { panic_timer.store(enabled, std::memory_order_release); }
bool cUART::beginBinaryPanic(bool timer) noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    // Caller masks PIT and has permanently excluded all normal producers.
    if (!monitor)
    {
        // Early setup fault: a booked monitor may exist before runtime handoff.
        monitor = pool[0];
        if (!monitor) { return false; }
        LPUART_Type* const bases[] = LPUART_BASE_PTRS;
        monitor->runtime_base_ = bases[0];
    }
    auto* base = static_cast<LPUART_Type*>(monitor->runtime_base_);
    LPUART_DisableInterrupts(base, 0xFFFFFFFFU);
    NVIC_DisableIRQ(LPUART_0_IRQn);
    monitor->panic_mode_.store(true, std::memory_order_release);
    monitor->tx_.clear();
    monitor->tx_pending_valid_.store(false, std::memory_order_relaxed);
    monitor->tx_active_.store(false, std::memory_order_relaxed);
    base->FIFO |= LPUART_FIFO_TXFLUSH_MASK;
    selectPanicTimer(timer && owned);
    return true;
#else
    (void)timer; return false;
#endif
}
void cUART::sendBinaryPanic(const uint8_t* data, std::size_t size, uint32_t deadline) noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    if (!monitor) { return; }
    if (panicUsesTimer())
    {
        if (monitor->tx_.push(data, size))
        { monitor->tx_active_.store(true, std::memory_order_release); }
        return;
    }
    auto* base = static_cast<LPUART_Type*>(monitor->runtime_base_);
    for (std::size_t i = 0; i < size && !nsFatalClock::expired(deadline);)
    {
        const auto count = (base->WATER & LPUART_WATER_TXCOUNT_MASK) >> LPUART_WATER_TXCOUNT_SHIFT;
        if (count < 4U) { LPUART_WriteByte(base, data[i++]); }
    }
#else
    (void)data; (void)size; (void)deadline;
#endif
}
} // namespace
