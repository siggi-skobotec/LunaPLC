#pragma once

/**
 * @file cvDeSABRouter.hpp
 * @brief Minimal contract required from the future DeSAB router.
 */

#include "cPackage.hpp"

#include <cstdint>


namespace nsDeSAB
{

/**
 * @brief Result of asking the router to start or join route discovery.
 *
 * No discovery protocol is defined here. In particular, the interface does
 * not prescribe WHO_HAS/I_HAVE encoding, propagation, routing tables or master
 * assistance. It only reports whether the existing router/discovery subsystem
 * accepted responsibility for resolving the address.
 */
enum class ecDeSABRouteRequestResult : uint8_t
{
    accepted = 0,
    already_pending,
    rejected,
};


/**
 * @brief Immediate result of lending one sender-owned packet to the router.
 *
 * Only accepted transfers packet control to the router. Every other result is
 * synchronous and leaves ownership with the sender. Network-visible ACK/NACK
 * values are deliberately not represented by this enum.
 */
enum class ecDeSABRouterSubmitResult : uint8_t
{
    accepted = 0,
    busy,
    route_unavailable,
    rejected,
};


/**
 * @brief Final outcome after all router-owned ACK/retry handling is complete.
 */
enum class ecDeSABTransmitOutcome : uint8_t
{
    delivered = 0,
    final_failure,
};


class cvDeSABRouterEvents
{
public:
    virtual ~cvDeSABRouterEvents() = default;

    /**
     * @brief Report that a previously requested address now has a usable route.
     *
     * The event sink may defensively re-check route availability before making
     * pending tokens READY. This event does not define how the route was found.
     */
    virtual void onDeSABRouteResolved(uint32_t destination_address) noexcept = 0;

    /**
     * @brief Return a previously accepted TX packet after final completion.
     *
     * @param packet The same sender-owned object accepted by submit().
     * @param completion_context Opaque value supplied unchanged to submit().
     * @param outcome Final result after transmission and any bounded ACK/retry
     *        processing. Intermediate attempts must not be reported here.
     *
     * The router must stop accessing packet before this callback returns. The
     * event transfers control of the object back toward its original sender.
     */
    virtual void onDeSABTransmitFinished(
        cPackage& packet,
        const void* completion_context,
        ecDeSABTransmitOutcome outcome) noexcept = 0;
};


/**
 * @class cvDeSABRouter
 * @brief Small manager-facing surface of the future DeSAB router.
 *
 * This interface intentionally contains no route table, transport selection,
 * framing, hashing, CRC, ACK construction, retry count or discovery encoding.
 * Those responsibilities remain behind the future router implementation.
 *
 * Lifetime and execution contract:
 *
 * - the router object must outlive the cDeSABManager that references it;
 * - event sinks passed to requestRouteResolution() or submit() remain valid
 *   until the corresponding operation completes;
 * - calls and callbacks are serialized in the DeSAB execution context;
 * - callbacks are not made from an ISR;
 * - submit() must return before issuing the completion callback for that call.
 */
class cvDeSABRouter
{
public:
    virtual ~cvDeSABRouter() = default;

    /**
     * @brief Return whether a usable local route is currently known.
     */
    [[nodiscard]]
    virtual bool hasRoute(uint32_t destination_address) const noexcept = 0;

    /**
     * @brief Ask the existing discovery subsystem to resolve an address.
     *
     * A successful resolution is reported later through
     * cvDeSABRouterEvents::onDeSABRouteResolved().
     */
    virtual ecDeSABRouteRequestResult requestRouteResolution(
        uint32_t destination_address,
        cvDeSABRouterEvents& events) noexcept = 0;

    /**
     * @brief Try to accept a fully addressed logical packet for transmission.
     *
     * Before returning accepted, the router assumes responsibility for wire
     * integrity/hash generation, routing, transport handoff, ACK/NACK handling
     * and bounded retries. It also assigns the package ID needed for its own
     * ACK/NACK correlation; the Luna sender and manager do not allocate packet
     * sequence numbers. The packet remains owned by the sender but is lent
     * exclusively to the router until onDeSABTransmitFinished().
     *
     * With ACK disabled, completion is reported after the physical send has
     * definitively completed. With ACK enabled, completion is delayed until an
     * ACK/NACK or final retry failure. Immediate failure must not retain either
     * packet or completion_context.
     */
    virtual ecDeSABRouterSubmitResult submit(
        cPackage& packet,
        cvDeSABRouterEvents& events,
        const void* completion_context) noexcept = 0;
};

} // namespace nsDeSAB
