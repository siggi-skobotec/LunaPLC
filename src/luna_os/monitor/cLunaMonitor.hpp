/*
 * LunaPLC 0.1.1 - bounded local monitor protocol and service registry
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef LUNA_OS_MONITOR_CLUNAMONITOR_HPP_
#define LUNA_OS_MONITOR_CLUNAMONITOR_HPP_

#include "luna_os/driver/device/vUARTByteChannel.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace nsLunaPLC::nsMonitor
{
enum class ecLunaMonitorProcessId : uint8_t
{
    core = 0x00U,
    system_health = 0x01U,
    runtime = 0x02U,
    logging = 0x03U,
    l260009 = 0x80U,
    invalid = 0xFFU,
};

enum class ecLunaMonitorCapability : uint8_t
{
    snapshots = 1U << 0U,
    mutation = 1U << 1U,
    spontaneous_state = 1U << 2U,
    logs = 1U << 3U,
    system_metadata = 1U << 4U,
    persistent_settings = 1U << 6U,
};

struct sLunaMonitorServiceCapabilities { uint8_t bits = 0U; };

enum class ecLunaMonitorTxResult : uint8_t
{
    accepted = 0U,
    busy,
    no_space,
    invalid,
    not_ready,
};

enum class ecLunaMonitorRegistrationResult : uint8_t
{
    ok = 0U,
    invalid,
    duplicate,
    capacity_exhausted,
    sealed,
};

struct sLunaMonitorPayloadView
{
    const uint8_t* data = nullptr;
    std::size_t size = 0U;
};

struct sLunaMonitorPacketView
{
    ecLunaMonitorProcessId process_id = ecLunaMonitorProcessId::invalid;
    uint8_t sub_id = 0U;
    uint16_t sender_sequence = 0U;
    uint32_t host_session_id = 0U;
    sLunaMonitorPayloadView payload{};
};

class vLunaMonitorService
{
public:
    virtual ~vLunaMonitorService() = default;
    [[nodiscard]] virtual ecLunaMonitorProcessId processId() const noexcept = 0;
    [[nodiscard]] virtual sLunaMonitorServiceCapabilities capabilities() const noexcept = 0;
    /** FastRun: validate and publish fixed state only; never retain packet. */
    virtual void handlePacket(const sLunaMonitorPacketView& packet) noexcept = 0;
};

class vLunaMonitorPublisher
{
public:
    virtual ~vLunaMonitorPublisher() = default;
    [[nodiscard]] virtual ecLunaMonitorTxResult tryPublish(
        ecLunaMonitorProcessId process_id,
        uint8_t sub_id,
        sLunaMonitorPayloadView payload) noexcept = 0;
    [[nodiscard]] virtual bool isClientInterested(
        ecLunaMonitorProcessId process_id,
        uint8_t view_id = 0U) const noexcept = 0;
};

struct sLunaMonitorConfig
{
    std::size_t service_capacity = 8U;
    std::size_t maximum_payload = 512U;
    std::size_t rx_bytes_per_tick = 32U;
    std::size_t rx_capacity = 1024U;
    std::size_t rx_pause_threshold = 768U;
    std::size_t control_tx_reserve = 24U;
    uint32_t inter_byte_timeout_ms = 100U;
    uint32_t client_timeout_ms = 3000U;
    uint32_t (*timing_counter)() noexcept = nullptr;
};

struct sLunaMonitorDiagnostics
{
    uint32_t rx_bytes = 0U;
    uint32_t accepted_frames = 0U;
    uint32_t crc_errors = 0U;
    uint32_t oversize_frames = 0U;
    uint32_t parser_timeouts = 0U;
    uint32_t unknown_process = 0U;
    uint32_t tx_frames = 0U;
    uint32_t tx_bytes = 0U;
    uint32_t tx_busy = 0U;
    uint32_t tx_no_space = 0U;
    uint32_t tx_invalid = 0U;
};

struct sLunaMonitorServiceDiagnostics
{
    ecLunaMonitorProcessId process_id = ecLunaMonitorProcessId::invalid;
    uint32_t received_frames = 0U;
    uint32_t maximum_dispatch_cycles = 0U;
    uint8_t maximum_dispatch_sub_id = 0U;
};

struct sLunaMonitorServiceDescriptor
{
    ecLunaMonitorProcessId process_id = ecLunaMonitorProcessId::invalid;
    sLunaMonitorServiceCapabilities capabilities{};
};

enum class ecLunaMonitorFlowEvent : uint8_t { none = 0U, pause, resume };

class cLunaMonitorCoreService;

/**
 * Fixed-storage parser, Process-ID registry and non-blocking publisher.
 *
 * The manager owns no service and understands no Sub-ID or payload semantics.
 * configure/register/seal are setup-only. process1kHz() is the bounded RX path.
 */
class cLunaMonitorManager final : public vLunaMonitorPublisher
{
public:
    static constexpr std::size_t service_capacity_limit = 16U;
    static constexpr std::size_t payload_capacity = 512U;
    static constexpr std::size_t frame_capacity = payload_capacity + 10U;

    [[nodiscard]] bool configure(
        nsCommunicationBuffer::vUARTByteChannel& channel,
        const sLunaMonitorConfig& config = {}) noexcept;
    [[nodiscard]] ecLunaMonitorRegistrationResult registerService(
        vLunaMonitorService& service) noexcept;
    [[nodiscard]] bool seal() noexcept;
    /** Setup-only peer. Both parsers run on the same bounded scheduler thread;
     * only the first live heartbeat owns mutation-capable services. */
    [[nodiscard]] bool linkPeer(cLunaMonitorManager& peer) noexcept;
    [[nodiscard]] bool isBusy() const noexcept;
    [[nodiscard]] bool configured() const noexcept { return channel_ != nullptr; }
    [[nodiscard]] bool sealed() const noexcept { return sealed_; }
    void process1kHz(uint64_t now_ms) noexcept;

    [[nodiscard]] ecLunaMonitorTxResult tryPublish(
        ecLunaMonitorProcessId process_id,
        uint8_t sub_id,
        sLunaMonitorPayloadView payload) noexcept override;
    [[nodiscard]] bool isClientInterested(
        ecLunaMonitorProcessId process_id,
        uint8_t view_id = 0U) const noexcept override;

    [[nodiscard]] sLunaMonitorDiagnostics diagnostics() const noexcept;
    [[nodiscard]] std::size_t serviceCount() const noexcept { return service_count_; }
    [[nodiscard]] bool serviceDescriptor(
        std::size_t index, sLunaMonitorServiceDescriptor& descriptor) const noexcept;
    [[nodiscard]] bool serviceDiagnostics(
        std::size_t index, sLunaMonitorServiceDiagnostics& diagnostics) const noexcept;
    [[nodiscard]] uint32_t hostSessionId() const noexcept
    { const auto* owner = leaseOwner(); return owner == nullptr ? 0U :
        owner->host_session_id_.load(std::memory_order_acquire); }
    [[nodiscard]] uint32_t runtimeMilliseconds() const noexcept
    { return runtime_ms_.load(std::memory_order_acquire); }
    [[nodiscard]] std::size_t rxQueued() const noexcept;
    [[nodiscard]] std::size_t rxCapacity() const noexcept { return config_.rx_capacity; }
    [[nodiscard]] nsCommunicationBuffer::sUARTDiagnostics transportDiagnostics() const noexcept
    { return channel_ == nullptr ? nsCommunicationBuffer::sUARTDiagnostics{} :
        channel_->diagnosticsSnapshot(); }
    static uint16_t crc16(const uint8_t* data, std::size_t size) noexcept;

private:
    friend class cLunaMonitorCoreService;
    cLunaMonitorManager* leaseOwner() const noexcept;
    cLunaMonitorManager* primary_ = nullptr;
    cLunaMonitorManager* peer_ = nullptr;
    std::atomic<cLunaMonitorManager*> owner_{nullptr};

    enum class ecParserState : uint8_t { magic0 = 0U, magic1, header, payload, crc0, crc1 };
    struct sServiceSlot
    {
        vLunaMonitorService* service = nullptr;
        uint32_t received_frames = 0U;
        uint32_t maximum_dispatch_cycles = 0U;
        uint8_t maximum_dispatch_sub_id = 0U;
    };

    [[nodiscard]] bool consumeByte(uint8_t byte) noexcept;
    void resetParser() noexcept;
    void finishCandidate() noexcept;
    [[nodiscard]] sServiceSlot* findService(ecLunaMonitorProcessId process_id) noexcept;
    [[nodiscard]] const sServiceSlot* findService(ecLunaMonitorProcessId process_id) const noexcept;
    [[nodiscard]] ecLunaMonitorTxResult publish(
        ecLunaMonitorProcessId process_id, uint8_t sub_id,
        sLunaMonitorPayloadView payload, bool use_control_reserve) noexcept;
    [[nodiscard]] ecLunaMonitorTxResult tryPublishControl(
        uint8_t sub_id, sLunaMonitorPayloadView payload) noexcept;
    void updateClientInterest(
        uint32_t host_session_id, uint8_t flags,
        ecLunaMonitorProcessId process_id, uint8_t view_id) noexcept;
    [[nodiscard]] ecLunaMonitorFlowEvent pendingFlowEvent() const noexcept;
    void confirmFlowEvent(ecLunaMonitorFlowEvent event) noexcept;

    nsCommunicationBuffer::vUARTByteChannel* channel_ = nullptr;
    sLunaMonitorConfig config_{};
    std::array<sServiceSlot, service_capacity_limit> services_{};
    std::size_t service_count_ = 0U;
    bool sealed_ = false;
    ecParserState parser_state_ = ecParserState::magic0;
    std::array<uint8_t, 6U> header_{};
    std::size_t header_size_ = 0U;
    std::array<uint8_t, payload_capacity> payload_{};
    std::size_t payload_size_ = 0U;
    std::size_t payload_received_ = 0U;
    uint16_t received_crc_ = 0U;
    /** Incremental RX CRC keeps maximum-size packets inside the byte budget. */
    uint16_t calculated_crc_ = 0xFFFFU;
    uint32_t candidate_last_byte_ms_ = 0U;
    std::atomic<uint32_t> runtime_ms_{0U};
    std::array<uint8_t, frame_capacity> tx_frame_{};
    std::atomic_flag tx_gate_ = ATOMIC_FLAG_INIT;
    uint16_t tx_sequence_ = 0U;
    std::atomic<uint32_t> host_session_id_{0U};
    std::atomic<uint32_t> host_flags_{0U};
    std::atomic<uint8_t> active_process_{static_cast<uint8_t>(ecLunaMonitorProcessId::invalid)};
    std::atomic<uint8_t> active_view_{0U};
    std::atomic<uint32_t> last_host_heartbeat_ms_{0U};
    std::atomic<bool> host_active_{false};
    bool rx_pause_sent_ = false;
    std::atomic<uint32_t> rx_bytes_{0U};
    std::atomic<uint32_t> accepted_frames_{0U};
    std::atomic<uint32_t> crc_errors_{0U};
    std::atomic<uint32_t> oversize_frames_{0U};
    std::atomic<uint32_t> parser_timeouts_{0U};
    std::atomic<uint32_t> unknown_process_{0U};
    std::atomic<uint32_t> tx_frames_{0U};
    std::atomic<uint32_t> tx_bytes_{0U};
    std::atomic<uint32_t> tx_busy_{0U};
    std::atomic<uint32_t> tx_no_space_{0U};
    std::atomic<uint32_t> tx_invalid_{0U};
};
} // namespace nsLunaPLC::nsMonitor

#endif
