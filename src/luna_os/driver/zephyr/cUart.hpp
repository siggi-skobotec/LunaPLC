// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "luna_os/core/cBuffer.tpp"
#include "luna_os/core/cLunaNamespace/cLunaNamespaceTypes.hpp"
#include "luna_os/driver/device/vUARTByteChannel.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>

struct device;

namespace nsLunaPLC::nsCommunicationBuffer
{
enum class ecUARTResult : uint8_t
{
    ok = 0,
    invalid_argument,
    not_ready,
    already_booked,
    allocation_failed,
    configuration_failed,
    producer_busy,
    buffer_full,
};

struct sUARTBooking
{
	using tPostConfigure = bool (*)(
		const struct device* device, uint16_t hardware_instance) noexcept;

    uint32_t baud_rate = 115200U;
    std::size_t rx_ring_size = 128U;
    std::size_t tx_ring_size = 128U;
    /**
     * Accept a device whose driver cannot change its Devicetree-provided
     * configuration at runtime.  The caller remains responsible for ensuring
     * that the fixed DT settings match baud_rate and the required 8N1 format.
     */
    bool accept_fixed_configuration = false;
	/**
	 * Optional target hook executed after uart_configure() and before IRQs are
	 * installed. It may tune bounded hardware details which Zephyr's generic
	 * UART API does not expose, such as a FIFO refill watermark. The hook must
	 * not change pinmux, ownership, framing or baud rate and must not retain the
	 * booking object.
	 */
	tPostConfigure post_configure = nullptr;
};

class vUARTFatalLatch
{
public:
    virtual ~vUARTFatalLatch() = default;
    /** IRQ-safe: implementation may only store preallocated atomic state. */
    virtual void latchUartRxOverrunFromIrq(uint16_t hardware_instance) noexcept = 0;
};

/** Registry-owned generic Zephyr UART representation and exclusive booking. */
class cUART final : public vUARTByteChannel
{
public:
    /** E31B only: terminal setup handoff; all normal producers must be quiescent. */
    static void takeOverRuntime() noexcept;
    /** Fixed pool; all RX before TX, four bytes/direction/UART at most. */
    static void pollRuntime() noexcept;
    static void pollPanic() noexcept;
    static bool panicUsesTimer() noexcept;
    static void selectPanicTimer(bool enabled) noexcept;
    static uint32_t panicProgress() noexcept;
    static void drainPanicFallback(uint32_t deadline) noexcept;
    /** Terminal read-only UART inventory, no device dereference beyond booked pool. */
    static bool fatalUartDiagnostics(unsigned index, sUARTDiagnostics& result) noexcept;
    /** Terminal exclusive producer; discards old data once and bypasses normal gates. */
    static bool beginBinaryPanic(bool timer) noexcept;
    static void sendBinaryPanic(const uint8_t* data, std::size_t size,
                                uint32_t deadline) noexcept;
    cUART(const struct device* zephyr_device, uint16_t hardware_instance) noexcept;
    ~cUART() noexcept override;
    cUART(const cUART&) = delete;
    cUART& operator=(const cUART&) = delete;

    [[nodiscard]] ecUARTResult book(
        const sUARTBooking& booking,
        vUARTFatalLatch* fatal_latch = nullptr) noexcept;
    [[nodiscard]] bool isBooked() const noexcept override
    { return booked_.load(std::memory_order_acquire); }
    [[nodiscard]] uint16_t hardwareInstance() const noexcept { return hardware_instance_; }
    [[nodiscard]] std::size_t rxAvailable() const noexcept override
    { return rx_.get_used_size(); }
    [[nodiscard]] bool readByte(uint8_t& byte) noexcept override { return rx_.pop(byte); }
    [[nodiscard]] std::size_t txAvailable() const noexcept override
    { return tx_.get_free_size(); }
    [[nodiscard]] bool writeByte(uint8_t byte) noexcept override;
    [[nodiscard]] ecUARTAtomicWriteResult tryWrite(
        const uint8_t* data, std::size_t size) noexcept override;
    /**
     * Atomically enqueue one complete chunk from a thread-side producer.
     *
     * Multiple thread contexts may call write(), but producer serialization is
     * try-only: producer_busy is returned instead of waiting. The UART IRQ is
     * the sole ring consumer and continues independently.
     */
    [[nodiscard]] ecUARTResult write(const uint8_t* data, std::size_t size) noexcept;
    [[nodiscard]] ecUARTResult printf(
        char* conversion_buffer,
        std::size_t conversion_capacity,
        const char* format,
        ...) noexcept;
    [[nodiscard]] ecUARTResult writeHex(const void* object, std::size_t size) noexcept;
    template<typename T>
    [[nodiscard]] ecUARTResult sendHex(const T& value) noexcept
    { return writeHex(&value, sizeof(value)); }
    [[nodiscard]] bool pop_char(char* value) noexcept
    {
        if (value == nullptr) { return false; }
        uint8_t byte = 0U;
        if (!readByte(byte)) { return false; }
        *value = static_cast<char>(byte);
        return true;
    }
    void kickTx() noexcept override;
    [[nodiscard]] bool physicalTxComplete() noexcept override;
    [[nodiscard]] sUARTDiagnostics diagnosticsSnapshot() const noexcept override;

    /**
     * Transfer TX ownership from the interrupt consumer to the FATAL path.
     *
     * Zephyr enters its fatal policy with interrupts locked.  Consequently the
     * normal TX ISR can no longer empty the ring.  This method disables the TX
     * interrupt, drains already queued bytes by bounded polling and records an
     * absolute cycle deadline used by subsequent panicWrite() calls.  It must
     * only be used during terminal FATAL handling; normal operation remains
     * strictly interrupt driven and non-blocking.
     */
    void enterPanicMode(uint32_t deadline_cycles) noexcept;
    [[nodiscard]] std::size_t panicWrite(
        const uint8_t* data, std::size_t size) noexcept;
    [[nodiscard]] bool panicMode() const noexcept
    { return panic_mode_.load(std::memory_order_acquire); }

private:
    void pollRxHardware() noexcept;
    void pollTxHardware() noexcept;
    bool runtimeTxComplete() const noexcept;
    void* runtime_base_ = nullptr;
	/*
	 * MCXE31B has four-entry LPUART FIFOs. These deliberately larger limits
	 * drain a complete FIFO plus arrivals racing the handler, while proving that
	 * a continuously active peer cannot retain interrupt context indefinitely.
	 * The level-sensitive UART interrupt remains enabled and retriggers for any
	 * work left after the budget.
	 */
	static constexpr std::size_t maximum_irq_passes = 2U;
	static constexpr std::size_t maximum_rx_bytes_per_pass = 8U;
	static constexpr std::size_t maximum_tx_bytes_per_pass = 8U;
    static void irqCallback(const struct device* device, void* context) noexcept;
    void onIrq() noexcept;
    void handleRxIrq() noexcept;
    void handleTxIrq() noexcept;
    void latchOverrun() noexcept;
    static void updateMaximum(
        std::atomic<uint32_t>& destination, uint32_t candidate) noexcept;
    [[nodiscard]] bool panicSendByte(uint8_t byte) noexcept;
    [[nodiscard]] bool panicDeadlineExpired() const noexcept;
    [[nodiscard]] bool tryAcquireTxProducer() noexcept;
    void releaseTxProducer() noexcept;

    const struct device* device_ = nullptr;
    const uint16_t hardware_instance_;
    cBuffer<uint8_t> rx_{};
    cBuffer<uint8_t> tx_{};
    uint8_t* rx_storage_ = nullptr;
    uint8_t* tx_storage_ = nullptr;
    vUARTFatalLatch* fatal_latch_ = nullptr;
    std::atomic<bool> booked_{false};
    std::atomic<bool> tx_active_{false};
    std::atomic<bool> tx_pending_valid_{false};
    std::atomic<bool> panic_mode_{false};
    /*
     * cBuffer remains an efficient SPSC ring between the TX producer and ISR.
     * This non-blocking gate turns the application thread and Zephyr's deferred
     * logger thread into one serialized logical producer. A contender drops or
     * retries at its own policy boundary; it never waits in an SPS callback.
     */
    std::atomic_flag tx_producer_gate_ = ATOMIC_FLAG_INIT;
    uint32_t panic_deadline_cycles_ = 0U;
    uint8_t tx_pending_byte_ = 0U;
    std::atomic<uint32_t> tx_bytes_{0U};
    std::atomic<uint32_t> rx_bytes_{0U};
    std::atomic<uint32_t> hardware_errors_{0U};
    std::atomic<uint32_t> line_errors_{0U};
    std::atomic<uint32_t> rx_overruns_{0U};
	std::atomic<uint32_t> irq_count_{0U};
	std::atomic<uint32_t> maximum_irq_cycles_{0U};
	std::atomic<uint32_t> rx_ring_high_watermark_{0U};
	std::atomic<uint32_t> irq_budget_exhaustions_{0U};
	std::atomic<uint32_t> tx_ring_high_watermark_{0U};
	std::atomic<uint32_t> tx_producer_busy_{0U};
	std::atomic<uint32_t> tx_no_space_{0U};
};
} // namespace nsLunaPLC::nsCommunicationBuffer

namespace nsLunaPLC
{
template<> struct sLunaNamespaceObjectTraits<nsCommunicationBuffer::cUART>
{
    static constexpr bool supported = true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept;
};
} // namespace nsLunaPLC
