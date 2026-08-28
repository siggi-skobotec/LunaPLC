#pragma once

/**
 * @file cDeSABAddressToken.hpp
 * @brief Opaque, manager-owned destination handle for Luna DeSAB clients.
 */

#include "cPackage.hpp"

#include <cstdint>


namespace nsDeSAB
{

/**
 * @brief Reachability state of one stable DeSAB address token.
 *
 * A token is created once and remains at a stable address for the complete
 * lifetime of its owning cDeSABManager. Luna clients receive only a const
 * pointer and can therefore observe reachability without reading or modifying
 * the internal DeSAB endpoint.
 *
 * State transitions implemented by the manager are:
 *
 *     PENDING  --route resolved-->  READY
 *     READY    --final TX failure--> DEGRADED
 *
 * DEGRADED is deliberately terminal in the current API. Recovery, probing and
 * reactivation need a separate policy and are not inferred by the manager.
 */
enum class ecDeSABAddressTokenState : uint8_t
{
    pending = 0,
    ready,
    degraded,
};


class cDeSABManager;


/**
 * @class cDeSABAddressToken
 * @brief Opaque destination token used by Luna senders.
 *
 * The token deliberately exposes neither a DeSAB address nor a port. It is
 * owned and stored by cDeSABManager; callers must not delete it, cast away
 * constness or retain it beyond the manager lifetime. Tokens are never moved
 * or recycled for a different destination, so a returned pointer remains
 * stable even while its state changes.
 *
 * Token creation from an sEndpoint is a system-side operation intended for a
 * future naming/commissioning layer. Normal Luna application code should only
 * receive and use the resulting const token pointer.
 */
class cDeSABAddressToken final
{
public:
    cDeSABAddressToken(const cDeSABAddressToken&) = delete;
    cDeSABAddressToken& operator=(const cDeSABAddressToken&) = delete;
    cDeSABAddressToken(cDeSABAddressToken&&) = delete;
    cDeSABAddressToken& operator=(cDeSABAddressToken&&) = delete;

    /**
     * @brief Return the current reachability state.
     *
     * The state may be changed by router events in the serialized DeSAB
     * execution context. No synchronization is performed by this type.
     */
    [[nodiscard]]
    ecDeSABAddressTokenState state() const noexcept
    {
        return state_;
    }

    /**
     * @brief Return true only while the token may be used for sending.
     */
    [[nodiscard]]
    bool is_ready() const noexcept
    {
        return state_ == ecDeSABAddressTokenState::ready;
    }

private:
    /**
     * cDeSABManager is the sole authority allowed to bind an endpoint or
     * change reachability state. Keeping this access private prevents Luna
     * clients from turning an opaque token back into a mutable address object.
     */
    friend class cDeSABManager;

    /**
     * @brief Create an unused token slot for the manager-owned fixed array.
     *
     * A default-constructed slot is not a valid application token. It becomes
     * valid only after initialize() and inclusion in the manager's active token
     * prefix. Consequently, no pointer to such a slot may escape beforehand.
     */
    cDeSABAddressToken() noexcept = default;

    /**
     * @brief Bind a previously unused slot to one final logical endpoint.
     *
     * This function is called exactly once per active slot. The endpoint is not
     * changed afterwards because doing so would silently retarget every client
     * holding the stable token pointer. Later router events may change state_
     * but not destination_.
     */
    void initialize(
        const sEndpoint& destination,
        const ecDeSABAddressTokenState state) noexcept
    {
        destination_ = destination;
        state_ = state;
    }

    /**
     * Final logical destination represented by this token, including its Luna
     * service port. It is intentionally inaccessible to normal token users.
     */
    sEndpoint destination_{};

    /**
     * Current manager-controlled reachability state. Access is serialized by
     * the common DeSAB execution context; the field is therefore not atomic.
     */
    ecDeSABAddressTokenState state_ = ecDeSABAddressTokenState::pending;
};

} // namespace nsDeSAB
