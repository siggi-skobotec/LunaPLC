#pragma once

/**
 * @file cDeSABManager.hpp
 * @brief Luna-facing service, token and send API for DeSAB.
 */

#include "cDeSABAddressToken.hpp"
#include "cvDeSABReceiveService.hpp"
#include "cvDeSABRouter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>


namespace nsDeSAB
{

/**
 * @brief Results produced at the Luna/manager protocol boundary.
 *
 * These values are local API results and have no assigned DeSAB wire numbers.
 * The future router may translate receive results such as firewall_rejected or
 * buffer_overflow into the appropriate ACK/NACK protocol representation when
 * the incoming packet requested acknowledgement.
 *
 * buffer_overflow specifically means that the addressed Luna service has no
 * free receive buffer. It must not be confused with a full transport queue or
 * exhausted router packet pool.
 */
enum class ecDeSABManagerResult : uint8_t
{
    ok = 0,
    invalid_argument,
    invalid_destination,
    local_address_unassigned,
    port_already_registered,
    service_already_registered,
    firewall_rejected,
    buffer_overflow,
    token_capacity_exhausted,
    token_pending,
    token_degraded,
    route_request_rejected,
    route_unavailable,
    router_busy,
    packet_busy,
    packet_rejected,
};


/**
 * @brief Options applied by the manager while completing a TX header.
 */
struct sDeSABSendOptions
{
    bool request_ack = false;
};


/**
 * @class cDeSABManager
 * @brief Boundary between Luna services and the future DeSAB router.
 *
 * Responsibilities implemented here:
 *
 * - register application-owned receive services by local DeSAB port;
 * - copy validated, router-owned local RX packets into service-owned storage;
 * - own stable opaque address tokens in bounded storage;
 * - request route discovery when tokens are first resolved;
 * - complete source/destination fields for sender-owned TX packets;
 * - lend accepted TX packets to the router and mark a token DEGRADED after a
 *   final delivery failure.
 *
 * Responsibilities deliberately excluded:
 *
 * - packet hash/CRC generation or validation;
 * - wire serialization, framing and transport selection;
 * - route tables and discovery protocol implementation;
 * - ACK/NACK construction, retry scheduling and timeout policy;
 * - payload parsing, encryption and application safety policy.
 *
 * No manager runtime path allocates heap memory. Services form an intrusive
 * registration list using storage embedded in cvDeSABReceiveService. Tokens
 * live in a fixed manager-owned array and are never removed or recycled.
 *
 * All methods and router callbacks must be serialized in one Luna/DeSAB
 * execution context. The class is not thread-safe and none of its methods is
 * intended for direct ISR use.
 */
class cDeSABManager final : private cvDeSABRouterEvents
{
public:
    /**
     * Fixed number of distinct destination tokens owned by one manager.
     *
     * This is a provisional local implementation bound, not a wire-format
     * constant. A future central target configuration may replace it without
     * changing token semantics.
     */
    static constexpr std::size_t address_token_capacity = 16U;

    /**
     * @brief Construct a manager over an existing router instance.
     *
     * The manager does not own the router. The router must outlive it. An
     * unassigned local address is allowed during commissioning, but send()
     * fails with local_address_unassigned until setLocalAddress() is called.
     */
    explicit cDeSABManager(
        cvDeSABRouter& router,
        uint32_t local_address = defADDRESS_UNASSIGNED) noexcept;

    cDeSABManager(const cDeSABManager&) = delete;
    cDeSABManager& operator=(const cDeSABManager&) = delete;
    cDeSABManager(cDeSABManager&&) = delete;
    cDeSABManager& operator=(cDeSABManager&&) = delete;

    /**
     * @brief Update the local DeSAB address used for subsequent sends.
     *
     * This is a commissioning/system operation. It does not rewrite packets
     * already lent to the router.
     */
    void setLocalAddress(uint32_t local_address) noexcept
    {
        local_address_ = local_address;
    }

    /**
     * @brief Register a service on one local destination port.
     *
     * Registration transfers no ownership. A service and a port may each be
     * registered only once. On success the service is enabled for reception by
     * default and must remain alive for the manager lifetime. Registration is a
     * setup operation; the current API intentionally provides no unregister.
     */
    ecDeSABManagerResult registerReceiveService(
        uint16_t port,
        cvDeSABReceiveService& service) noexcept;

    /**
     * @brief Deliver one validated, locally addressed router RX packet.
     *
     * Preconditions guaranteed by the router are: transmission integrity,
     * DeSAB header validity and packet-hash validity. The manager neither
     * repeats those checks nor validates application payload semantics.
     *
     * The router retains ownership of @p incoming and lends it only for this
     * call. If a matching enabled service has a buffer, packet content is copied
     * with cPackage::copy_from(), the service buffer becomes
     * waiting_for_processing, and the service recall is invoked. Only then is
     * ok returned. The router may immediately recycle incoming after return.
     *
     * No service, or a disabled service, yields firewall_rejected. An enabled
     * service without a free application buffer yields buffer_overflow.
     */
    ecDeSABManagerResult receiveLocalPackage(
        const cPackage& incoming) noexcept;

    /**
     * @brief Obtain a stable opaque token for a system-resolved endpoint.
     *
     * This method is intended for the Luna naming/commissioning layer, not for
     * ordinary application logic. No naming mechanism exists yet, so the
     * already resolved sEndpoint is accepted at this system boundary. The
     * returned token hides that endpoint from all subsequent application use.
     *
     * Existing tokens for the same endpoint are reused. New tokens consume one
     * slot permanently. If the router already knows a route to the destination
     * address, the token is READY and ok is returned. Otherwise it is PENDING,
     * route discovery is requested immediately, and token_pending is returned.
     * Even when the router rejects the discovery request, the PENDING token is
     * returned together with route_request_rejected.
     *
     * @param destination Logical final address and destination service port.
     * @param token Receives a manager-owned stable const pointer on every result
     *        except invalid_destination or token_capacity_exhausted.
     */
    ecDeSABManagerResult getAddressToken(
        const sEndpoint& destination,
        const cDeSABAddressToken*& token) noexcept;

    /**
     * @brief Complete and submit a sender-owned payload packet.
     *
     * The sender supplies payload and protocol information. The manager sets
     * the local source address, caller-selected source port, token destination,
     * hop count and ACK-request flag. The sender does not need a registered RX
     * port and does not need access to the token's internal DeSAB endpoint. The
     * router assigns package_id because it owns ACK correlation and retries.
     *
     * Immediate failure leaves ownership with the sender and restores all
     * header fields modified by this call. An accepted send lends the packet
     * exclusively to the router. The sender must not read, modify, reset or
     * destroy it until its cPackage state returns to free through the final
     * router event.
     *
     * With ACK disabled, the loan ends after completed physical transmission.
     * With ACK enabled, it lasts through ACK/NACK handling and bounded retries.
     * Retry policy remains entirely inside the router. The current cPackage has
     * no persistent final TX status, so callers can observe loan completion but
     * not distinguish success from final failure through the packet alone.
     */
    ecDeSABManagerResult send(
        uint16_t source_port,
        const cDeSABAddressToken* destination_token,
        cPackage& packet,
        const sDeSABSendOptions& options = {}) noexcept;

    [[nodiscard]]
    std::size_t addressTokenCount() const noexcept
    {
        return token_count_;
    }

private:
    /**
     * @brief Find the service registered for an exact local destination port.
     *
     * The intrusive list is expected to remain short and bounded by the number
     * of statically or setup-created Luna services. The lookup does not modify
     * registration order or service state.
     *
     * @return Non-owning service pointer, or nullptr if the port is closed.
     */
    cvDeSABReceiveService* findService(uint16_t port) noexcept;

    /**
     * @brief Validate that an opaque token pointer belongs to this manager.
     *
     * Equality is checked only against the active prefix of tokens_. This also
     * rejects default-constructed unused slots and tokens owned by another
     * manager without dereferencing an untrusted pointer.
     *
     * @return Mutable internal token pointer, or nullptr for an invalid token.
     */
    cDeSABAddressToken* findToken(const cDeSABAddressToken* token) noexcept;

    /**
     * @brief Find an existing token bound to the exact endpoint.
     *
     * Address and port participate in the comparison. Tokens for two services
     * on the same node therefore remain distinct even though route discovery is
     * performed only for their shared node address.
     */
    cDeSABAddressToken* findToken(const sEndpoint& destination) noexcept;

    /**
     * @brief Consume a successful route-resolution event from the router.
     *
     * The route is checked again defensively. Only PENDING tokens matching the
     * resolved node address become READY; DEGRADED tokens are never reactivated
     * by this callback because recovery policy is outside the current manager.
     */
    void onDeSABRouteResolved(uint32_t destination_address) noexcept override;

    /**
     * @brief Consume the final result of a previously accepted TX loan.
     *
     * completion_context must be the unchanged token pointer supplied to
     * cvDeSABRouter::submit(). A final failure makes that token DEGRADED. The
     * packet is always returned to its sender by changing its local state to
     * free; payload and header contents are deliberately preserved.
     */
    void onDeSABTransmitFinished(
        cPackage& packet,
        const void* completion_context,
        ecDeSABTransmitOutcome outcome) noexcept override;

    /**
     * Non-owning reference to the router implementation. It is immutable after
     * construction and its target must outlive this manager and all outstanding
     * discovery/TX callbacks.
     */
    cvDeSABRouter& router_;

    /**
     * Source address inserted into newly submitted packets. It may change only
     * through commissioning/system configuration and is read at send time.
     */
    uint32_t local_address_ = defADDRESS_UNASSIGNED;

    /**
     * Head of the non-owning intrusive service registry. Nodes are embedded in
     * cvDeSABReceiveService, so registration requires no allocation. Registered
     * services must not move or be destroyed while this pointer chain is used.
     */
    cvDeSABReceiveService* first_service_ = nullptr;

    /**
     * Manager-owned stable token storage. Only elements in the half-open range
     * [0, token_count_) are initialized, valid tokens. Slots are never erased or
     * reused, which keeps every published token address stable.
     */
    std::array<cDeSABAddressToken, address_token_capacity> tokens_{};

    /**
     * Number of initialized entries and index of the next unused token slot.
     * It grows monotonically up to address_token_capacity.
     */
    std::size_t token_count_ = 0U;
};

} // namespace nsDeSAB
