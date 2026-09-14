// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cDeSABConfig.hpp"
#include "vDeSABReceiveService.hpp"
#include "vDeSABTransport.hpp"

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace nsDeSAB
{
enum class ecLunaNetState : uint8_t { configuring = 0, armed, online, error };
enum class ecLunaNetResult : uint8_t
{
    ok = 0,
    invalid_argument,
    invalid_state,
    allocation_failed,
    capacity_exceeded,
    duplicate,
    not_found,
    incomplete_configuration,
    application_tx_exhausted,
    control_tx_exhausted,
    route_not_found,
    transport_busy,
};
enum class ecDeSABSeverity : uint8_t { warning = 0, error, fatal };
/**
 * Select how expected peer-unavailability events reach the Luna error sink.
 *
 * Counters are always retained.  The aggregate mode only suppresses the
 * repetitive events that a target-local link-health policy can summarize;
 * malformed traffic, incompatible NACKs and transport integrity failures
 * continue to be reported normally.
 */
enum class ecDeSABOperationalErrorPolicy : uint8_t
{
    report_individual = 0,
    aggregate_peer_unavailability,
};
enum class ecDeSABError : uint8_t
{
    received_nack = 0,
    delivery_failed,
    control_tx_exhausted,
    tx_pool_exhausted,
    service_overflow,
    profile_unsupported,
    hop_limit,
    malformed_control,
    unexpected_response,
    route_submission,
    ingress_route_mismatch,
    oversize_frame,
    uart_line_error,
    uart_rx_overrun,
    transport_rx_overflow,
    transport_frame_error,
};

class vDeSABErrorSink
{
public:
    virtual ~vDeSABErrorSink() = default;
    virtual void reportDeSABError(
        ecDeSABSeverity severity,
        ecDeSABError error,
        uint32_t detail) noexcept = 0;
};

struct sLunaNetSetup
{
    tLunaNetID local_net_id = desab_unassigned_id;
    std::size_t peer_capacity = 0U;
    std::size_t route_capacity = 0U;
    std::size_t service_capacity = 0U;
    std::size_t address_token_capacity = 0U;
    std::size_t transport_capacity = 0U;
    std::size_t tx_pool_capacity = 0U;
    std::size_t control_tx_reserve = 0U;
    ecDeSABOperationalErrorPolicy operational_error_policy =
        ecDeSABOperationalErrorPolicy::report_individual;
};

struct sDeSABNetworkDiagnostics
{
    uint32_t packets_transmitted = 0U;
    uint32_t packets_received = 0U;
    uint32_t ack_received = 0U;
    uint32_t nack_received = 0U;
    uint32_t ack_generated = 0U;
    uint32_t nack_generated = 0U;
    uint32_t timeout = 0U;
    uint32_t retry = 0U;
    uint32_t tx_pool_exhausted = 0U;
    uint32_t tx_pool_current_use = 0U;
    uint32_t tx_pool_high_water = 0U;
    uint32_t control_tx_exhausted = 0U;
    uint32_t packet_rejected = 0U;
    uint32_t unknown_source = 0U;
    uint32_t service_overflow = 0U;
    uint32_t route_submission_failure = 0U;
    uint32_t profile_rejected = 0U;
    uint32_t hop_limit_rejected = 0U;
    uint32_t unexpected_response = 0U;
    uint32_t malformed_control = 0U;
    uint32_t ingress_route_mismatch = 0U;
    /** ACK-confirmed application deliveries, excluding control packets. */
    uint32_t application_acknowledged = 0U;
    /** Final application delivery failures after the configured retries. */
    uint32_t application_delivery_failed = 0U;
    /** Exact current ACK success run; reset by a final delivery failure. */
    uint32_t consecutive_application_acknowledged = 0U;
    /** Exact current final-failure run; reset by an acknowledged delivery. */
    uint32_t consecutive_application_delivery_failed = 0U;
};

class cLunaNet;

/** Stable setup-time handle to one network-owned peer record and port. */
class cDeSABAddressToken final
{
public:
    constexpr cDeSABAddressToken() noexcept = default;
    [[nodiscard]] constexpr bool valid() const noexcept { return network_ != nullptr; }
    [[nodiscard]] constexpr uint16_t port() const noexcept { return port_; }
    [[nodiscard]] tLunaNetID peerNetId() const noexcept;
    [[nodiscard]] const char* peerName() const noexcept;
private:
    friend class cLunaNet;
    cLunaNet* network_ = nullptr;
    std::size_t peer_index_ = 0U;
    uint16_t port_ = 0U;
};

/**
 * One bounded DeSAB domain. Storage and owned transports are allocated only
 * during CONFIGURING, topology is frozen by up(), and all runtime work occurs
 * synchronously in the owning container's 1-kHz callback. The network owns its
 * sole RX working packet and complete TX packet pool; services and booked UART
 * objects are borrowed and must outlive it.
 */
class cLunaNet final : private vDeSABTransportEvents
{
public:
    static constexpr std::size_t name_capacity = 20U;
    class cTxReservation final
    {
    public:
        cTxReservation() noexcept = default;
        ~cTxReservation();
        cTxReservation(const cTxReservation&) = delete;
        cTxReservation& operator=(const cTxReservation&) = delete;
        cTxReservation(cTxReservation&& other) noexcept;
        cTxReservation& operator=(cTxReservation&& other) noexcept;
        [[nodiscard]] explicit operator bool() const noexcept { return network_ != nullptr; }
        /** Borrow the reserved slot until commit(), cancel() or destruction. */
        [[nodiscard]] cPackage* packet() noexcept;
        [[nodiscard]] ecLunaNetResult commit(
            const cDeSABAddressToken& destination,
            uint16_t source_port,
            bool request_ack) noexcept;
        /** Commit a later application response with a new package_id. */
        [[nodiscard]] ecLunaNetResult commitReply(
            const cDeSABReplyToken& reply,
            bool request_ack) noexcept;
        void cancel() noexcept;
    private:
        friend class cLunaNet;
        cTxReservation(cLunaNet& network, std::size_t slot) noexcept
            : network_(&network), slot_(slot) {}
        cLunaNet* network_ = nullptr;
        std::size_t slot_ = 0U;
    };

    cLunaNet() noexcept = default;
    ~cLunaNet();
    cLunaNet(const cLunaNet&) = delete;
    cLunaNet& operator=(const cLunaNet&) = delete;

    [[nodiscard]] ecLunaNetResult configure(
        const sLunaNetSetup& setup,
        vDeSABErrorSink* error_sink = nullptr) noexcept;

    template<typename T, typename... Args>
    [[nodiscard]] ecLunaNetResult createTransport(T*& output, Args&&... args) noexcept
    {
        static_assert(std::is_base_of_v<vDeSABTransport, T>);
        static_assert(std::is_nothrow_constructible_v<T, Args...>);
        output = nullptr;
        if (state_ != ecLunaNetState::configuring) { return ecLunaNetResult::invalid_state; }
        if (transport_count_ >= setup_.transport_capacity)
        { return ecLunaNetResult::capacity_exceeded; }
        T* created = new (std::nothrow) T(std::forward<Args>(args)...);
        if (created == nullptr) { return ecLunaNetResult::allocation_failed; }
        transports_[transport_count_] = {created, &destroyTransport<T>};
        ++transport_count_;
        output = created;
        return ecLunaNetResult::ok;
    }

    [[nodiscard]] ecLunaNetResult addPeer(
        const char* name, tLunaNetID net_id) noexcept;
    [[nodiscard]] ecLunaNetResult addRoute(
        tLunaNetID destination, vDeSABTransport& transport) noexcept;
    [[nodiscard]] ecLunaNetResult bindService(
        uint16_t port, vDeSABReceiveService& service) noexcept;
    [[nodiscard]] ecLunaNetResult createAddressToken(
        const char* peer_name,
        uint16_t port,
        const cDeSABAddressToken*& token) noexcept;
    /** No queue is created on exhaustion; the caller receives an explicit result. */
    [[nodiscard]] ecLunaNetResult reserveApplicationTx(cTxReservation& reservation) noexcept;
    [[nodiscard]] ecLunaNetResult up() noexcept;
    [[nodiscard]] ecLunaNetResult enterOnline() noexcept;
    void process1kHz(uint32_t now_ms) noexcept;

    [[nodiscard]] ecLunaNetState state() const noexcept { return state_; }
    [[nodiscard]] tLunaNetID localNetId() const noexcept { return setup_.local_net_id; }
    [[nodiscard]] const sDeSABNetworkDiagnostics& diagnostics() const noexcept
    { return diagnostics_; }

private:
    friend class cDeSABAddressToken;
    enum class ecTxState : uint8_t { free = 0, reserved, queued, transmitting, waiting_ack };
    struct sPeer { char name[name_capacity + 1U]{}; tLunaNetID net_id = 0U; };
    struct sTransport { vDeSABTransport* object = nullptr; void (*destroy)(vDeSABTransport*) noexcept = nullptr; };
    struct sRoute { tLunaNetID destination = 0U; vDeSABTransport* transport = nullptr; };
    struct sBinding { uint16_t port = 0U; vDeSABReceiveService* service = nullptr; };
    struct sTxSlot
    {
        cPackage packet{};
        ecTxState state = ecTxState::free;
        vDeSABTransport* transport = nullptr;
        uint32_t deadline = 0U;
        uint8_t retries = 0U;
        bool control = false;
    };

    template<typename T> static void destroyTransport(vDeSABTransport* object) noexcept
    { delete static_cast<T*>(object); }
    static bool validName(const char* name) noexcept;
    [[nodiscard]] std::size_t findPeer(tLunaNetID id) const noexcept;
    [[nodiscard]] std::size_t findPeer(const char* name) const noexcept;
    [[nodiscard]] vDeSABTransport* findRoute(tLunaNetID destination) const noexcept;
    [[nodiscard]] vDeSABReceiveService* findService(uint16_t port) const noexcept;
    [[nodiscard]] bool ownsTransport(const vDeSABTransport& transport) const noexcept;
    [[nodiscard]] ecLunaNetResult reserveControl(std::size_t& slot) noexcept;
    [[nodiscard]] ecLunaNetResult commitReservation(
        std::size_t slot,
        const cDeSABAddressToken& destination,
        uint16_t source_port,
        bool request_ack) noexcept;
    [[nodiscard]] ecLunaNetResult commitReplyReservation(
        std::size_t slot,
        const cDeSABReplyToken& reply,
        bool request_ack) noexcept;
    void releaseSlot(std::size_t slot) noexcept;
    void queueControl(const cPackage& received, ecNackReason* reason) noexcept;
    void handleControl(const cPackage& packet, vDeSABTransport& ingress) noexcept;
    void handleNormal(const cPackage& packet) noexcept;
    void retryOrFinish(
        std::size_t slot,
        bool retryable,
        bool expected_peer_unavailability) noexcept;
    void recordApplicationDelivery(bool acknowledged) noexcept;
    void report(ecDeSABSeverity severity, ecDeSABError error, uint32_t detail = 0U) noexcept;
    [[nodiscard]] static bool deadlineReached(uint32_t now, uint32_t deadline) noexcept
    { return static_cast<int32_t>(now - deadline) >= 0; }

    void onDeSABFrame(vDeSABTransport&, const uint8_t*, std::size_t) noexcept override;
    void onDeSABTransmitComplete(vDeSABTransport&, const cPackage&, bool) noexcept override;

    sLunaNetSetup setup_{};
    ecLunaNetState state_ = ecLunaNetState::configuring;
    vDeSABErrorSink* error_sink_ = nullptr;
    sPeer* peers_ = nullptr;
    sTransport* transports_ = nullptr;
    sRoute* routes_ = nullptr;
    sBinding* bindings_ = nullptr;
    cDeSABAddressToken* tokens_ = nullptr;
    sTxSlot* tx_slots_ = nullptr;
    std::size_t peer_count_ = 0U;
    std::size_t transport_count_ = 0U;
    std::size_t route_count_ = 0U;
    std::size_t binding_count_ = 0U;
    std::size_t token_count_ = 0U;
    uint16_t next_package_id_ = 0U;
    uint32_t now_ms_ = 0U;
    cPackage rx_working_{};
    sDeSABNetworkDiagnostics diagnostics_{};
};
} // namespace nsDeSAB
