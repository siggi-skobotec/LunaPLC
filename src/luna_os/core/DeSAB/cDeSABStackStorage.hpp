// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file cDeSABStackStorage.hpp
 * @brief Internal bounded storage records shared by Stack and Router.
 *
 * These types are implementation contracts, not application APIs. They live
 * in a header only because asynchronous Device completion crosses the
 * Stack/Router translation-unit boundary.
 */

#include "cDeSABStackTypes.hpp"


namespace nsDeSAB
{

class cDeSABRouter;
class cDeSABStack;
class cDeSABStackAddressToken;
class cPackage;
class vDeSABDevice;


/**
 * @brief One slot in the Stack-owned TX in-flight table.
 *
 * The slot never owns package, Router, Token or Device. It remains allocated
 * for the Stack lifetime and is reused only after the sender has consumed a
 * completed result. Keeping the record Stack-wide permits bounded concurrency
 * to be shared across domains without copying Service-owned TX payloads.
 */
class cDeSABTxInFlight final
{
private:
    friend class cDeSABRouter;
    friend class cDeSABStack;

    /** Return the slot to the free suffix without touching referenced objects. */
    void clear() noexcept
    {
        owner_ = nullptr;
        package_ = nullptr;
        router_ = nullptr;
        token_ = nullptr;
        device_ = nullptr;
        state_ = ecDeSABTxState::unknown;
        result_ = ecDeSABTxResult::none;
    }

    /** Owning Stack and callback target; valid for every active slot. */
    cDeSABStack* owner_ = nullptr;

    /** Borrowed Service package; exclusive while state_ is in_flight. */
    cPackage* package_ = nullptr;

    /** Canonical domain Router selected through the Token's PeerRecord. */
    cDeSABRouter* router_ = nullptr;

    /** Stable Stack-owned Token used to update DEGRADED on final failure. */
    cDeSABStackAddressToken* token_ = nullptr;

    /** Selected physical attachment, filled by the Router after route lookup. */
    vDeSABDevice* device_ = nullptr;

    /** Entry availability/transaction phase; unknown denotes a free slot. */
    ecDeSABTxState state_ = ecDeSABTxState::unknown;

    /** Final result retained until explicit sender acknowledgement/release. */
    ecDeSABTxResult result_ = ecDeSABTxResult::none;
};

} // namespace nsDeSAB
