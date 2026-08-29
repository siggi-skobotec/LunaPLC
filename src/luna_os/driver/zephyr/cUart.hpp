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
    buffer_full,
};

struct sUARTBooking
{
    uint32_t baud_rate = 115200U;
    std::size_t rx_ring_size = 128U;
    std::size_t tx_ring_size = 128U;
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

private:
    static void irqCallback(const struct device* device, void* context) noexcept;
    void onIrq() noexcept;
    void handleRxIrq() noexcept;
    void handleTxIrq() noexcept;
    void latchOverrun() noexcept;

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
    uint8_t tx_pending_byte_ = 0U;
    std::atomic<uint32_t> tx_bytes_{0U};
    std::atomic<uint32_t> rx_bytes_{0U};
    std::atomic<uint32_t> hardware_errors_{0U};
    std::atomic<uint32_t> line_errors_{0U};
    std::atomic<uint32_t> rx_overruns_{0U};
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
