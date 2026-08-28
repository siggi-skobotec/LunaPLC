// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file cDeSABStackAddressToken.hpp
 * @brief Stack-owned peer/port handle for the documented multi-domain API.
 */

#include "cDeSABPeerRecord.hpp"

#include <cstdint>


namespace nsDeSAB
{

class cDeSABStack;


/** Reachability state of one persistent Stack Address Token. */
enum class ecDeSABStackAddressTokenState : uint8_t
{
    pending = 0,
    ready,
    degraded,
};


/**
 * @class cDeSABStackAddressToken
 * @brief Opaque stable handle to one PeerRecord and destination port.
 *
 * The distinct name is necessary because the pre-existing
 * cDeSABAddressToken is Manager-owned and permanently embeds an sEndpoint.
 * That representation cannot satisfy the documented Stack ownership and
 * shared-PeerRecord semantics without changing an existing production file.
 *
 * This Token never caches a route or Device. Multiple ports of the same peer
 * point to the same PeerRecord, so the readable name is stored once and a
 * later numerical address update can remain transparent to all Tokens.
 * Callers receive const pointers, may not delete Tokens, and must not retain
 * them beyond their owning Stack.
 */
class cDeSABStackAddressToken final
{
public:
    cDeSABStackAddressToken(const cDeSABStackAddressToken&) = delete;
    cDeSABStackAddressToken& operator=(const cDeSABStackAddressToken&) = delete;
    cDeSABStackAddressToken(cDeSABStackAddressToken&&) = delete;
    cDeSABStackAddressToken& operator=(cDeSABStackAddressToken&&) = delete;

    [[nodiscard]]
    ecDeSABStackAddressTokenState state() const noexcept
    {
        return state_;
    }

    [[nodiscard]]
    bool isReady() const noexcept
    {
        return state_ == ecDeSABStackAddressTokenState::ready;
    }

    /** Readable peer name delegated to the single shared PeerRecord copy. */
    [[nodiscard]]
    const char* name() const noexcept
    {
        return (peer_ != nullptr) ? peer_->name() : "";
    }

    /** Canonical domain selected when the Token was resolved. */
    [[nodiscard]]
    const char* domainName() const noexcept
    {
        return (peer_ != nullptr) ? peer_->domainName() : "";
    }

    [[nodiscard]]
    uint16_t port() const noexcept
    {
        return port_;
    }

private:
    friend class cDeSABStack;

    /** Inactive preallocated slot; it becomes valid only through initialize(). */
    cDeSABStackAddressToken() noexcept = default;

    /**
     * Bind once to canonical peer/domain identity. The peer is Stack-owned and
     * outlives every active token, so the stored reference is non-owning but
     * lifetime-safe. Only reachability state may subsequently change.
     */
    void initialize(
        cDeSABPeerRecord& peer,
        uint16_t port,
        ecDeSABStackAddressTokenState state) noexcept
    {
        peer_ = &peer;
        port_ = port;
        state_ = state;
    }

    /** Shared logical identity; deliberately not a copied name or route. */
    cDeSABPeerRecord* peer_ = nullptr;

    /** Destination Service port paired with peer_ by this token. */
    uint16_t port_ = 0U;

    /** Stack-controlled reachability state; DEGRADED is terminal for now. */
    ecDeSABStackAddressTokenState state_ =
        ecDeSABStackAddressTokenState::pending;
};

} // namespace nsDeSAB
