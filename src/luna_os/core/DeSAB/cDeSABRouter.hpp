// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file cDeSABRouter.hpp
 * @brief One-domain static DeSAB Router foundation.
 */

#include "cDeSABManager.hpp"
#include "cDeSABStackStorage.hpp"
#include "cDeSABStackTypes.hpp"
#include "vDeSABDevice.hpp"

#include <cstddef>
#include <cstdint>


namespace nsDeSAB
{

class cDeSABStack;
class cvDeSABReceiveService;


/**
 * @class cDeSABRouter
 * @brief Domain-local route selection and Manager ownership boundary.
 *
 * One instance represents exactly one DeSAB network domain. It has no pointer
 * to sibling Routers and knows neither the Stack default alias nor peer names.
 * Consequently, it cannot accidentally route between domains. The Stack owns
 * this Router because only the Stack may create/select domain instances.
 *
 * The Router owns one cDeSABManager for local destination-port dispatch. That
 * Manager is not used by sendPackage(): ordinary TX enters directly from the
 * Stack, performs a numeric route lookup, and submits to a Device.
 *
 * Devices are referenced non-owningly. A referenced Device must remain alive
 * and stationary until the owning Stack is destroyed. Physical attachment is
 * immutable after finishSetup(); later numerical address changes are a
 * separate commissioning concern and must not imply routine Device churn.
 */
class cDeSABRouter final : public cvDeSABRouter,
                           private vDeSABDeviceEvents
{
public:
    ~cDeSABRouter() override;

    cDeSABRouter(const cDeSABRouter&) = delete;
    cDeSABRouter& operator=(const cDeSABRouter&) = delete;
    cDeSABRouter(cDeSABRouter&&) = delete;
    cDeSABRouter& operator=(cDeSABRouter&&) = delete;

    /**
     * Stack-owned persistent domain name. The returned pointer remains valid
     * for this Router's complete lifetime and is intended for diagnostics.
     */
    [[nodiscard]]
    const char* domainName() const noexcept
    {
        return domain_name_;
    }

    [[nodiscard]]
    uint32_t localAddress() const noexcept
    {
        return local_address_;
    }

    [[nodiscard]]
    ecDeSABSetupState setupState() const noexcept
    {
        return setup_state_;
    }

    [[nodiscard]]
    std::size_t attachedDeviceCount() const noexcept
    {
        return device_count_;
    }

    [[nodiscard]]
    std::size_t routeCount() const noexcept
    {
        return route_count_;
    }

    /**
     * @brief Check this domain's immutable static route table.
     *
     * The lookup is numeric, bounded and allocation-free. No other domain is
     * consulted and a sole attached Device is never inferred as an implicit
     * default route.
     */
    [[nodiscard]]
    bool hasRoute(uint32_t destination_address) const noexcept override;

    /**
     * @brief Dispatch an already validated local RX packet to this Manager.
     *
     * The caller retains the packet exactly as required by the existing
     * Manager contract. Ingress metadata cannot yet be recorded because the
     * current cPackage has no local ingress-Device field.
     */
    ecDeSABManagerResult receiveLocalPackage(
        const cPackage& packet) noexcept;

private:
    friend class cDeSABStack;

    /** One explicit destination-address to attached-Device mapping. */
    struct sRouteEntry
    {
        uint32_t destination_address = defADDRESS_UNASSIGNED;
        vDeSABDevice* device = nullptr;
    };

    /**
     * Constructed only by cDeSABStack after the Stack copied domain_name into
     * stable storage. The name is borrowed; all other structural arrays are
     * allocated here with checked initializationResult().
     */
    cDeSABRouter(
        const char* domain_name,
        const sDeSABRouterSetup& setup) noexcept;

    /** Result consumed by Stack before publishing the new Router slot. */
    [[nodiscard]]
    ecDeSABStackResult initializationResult() const noexcept
    {
        return initialization_result_;
    }

    /** Setup-only non-owning attachment; duplicate pointers are rejected. */
    ecDeSABStackResult attachDevice(vDeSABDevice& device) noexcept;

    /**
     * Setup-only explicit static route registration. destination_address is
     * never inferred from Device count and duplicate destinations fail.
     */
    ecDeSABStackResult addRoute(
        uint32_t destination_address,
        vDeSABDevice& device) noexcept;

    /** Setup-only Manager registration reached through the Stack facade. */
    ecDeSABStackResult registerReceiveService(
        uint16_t port,
        cvDeSABReceiveService& service) noexcept;

    /** Validate route/device references and freeze this domain structure. */
    ecDeSABStackResult finishSetup() noexcept;

    /** Return whether this exact Device pointer belongs to this domain. */
    [[nodiscard]]
    bool containsDevice(const vDeSABDevice& device) const noexcept;

    /** Find a route only in this domain; returned Device remains non-owning. */
    [[nodiscard]]
    vDeSABDevice* findRoute(uint32_t destination_address) const noexcept;

    /**
     * Submit one Stack-prepared package using a pre-reserved Stack in-flight
     * slot. Only accepted establishes the asynchronous Device loan.
     */
    ecDeSABStackResult sendPackage(
        cPackage& packet,
        cDeSABTxInFlight& transaction) noexcept;

    /**
     * Legacy Manager discovery hook. Dynamic discovery is explicitly outside
     * this implementation, so no callback or state is retained.
     */
    ecDeSABRouteRequestResult requestRouteResolution(
        uint32_t destination_address,
        cvDeSABRouterEvents& events) noexcept override;

    /**
     * Legacy Manager TX hook. It deliberately rejects submission because the
     * documented ordinary send path is Stack -> Router, not Manager -> Router.
     */
    ecDeSABRouterSubmitResult submit(
        cPackage& packet,
        cvDeSABRouterEvents& events,
        const void* completion_context) noexcept override;

    /**
     * Translate the Device's physical completion back into the Stack-owned
     * transaction record. This is not an ISR callback and performs no heap
     * work. Invalid/stale context is ignored defensively.
     */
    void onDeSABDeviceTransmitFinished(
        vDeSABDevice& device,
        cPackage& packet,
        const void* completion_context,
        ecDeSABDeviceTransmitOutcome outcome) noexcept override;

    /** Stack-owned persistent name; Router never allocates or frees it. */
    const char* domain_name_ = nullptr;

    /** Fixed local address for this domain's initial static firmware setup. */
    uint32_t local_address_ = defADDRESS_UNASSIGNED;

    /**
     * Domain Manager is owned by value so it cannot outlive or migrate away
     * from this Router. It is used only for local RX/service dispatch here.
     */
    cDeSABManager manager_;

    /** Setup-allocated fixed array of non-owning physical Device pointers. */
    vDeSABDevice** devices_ = nullptr;

    /** Immutable capacity and active prefix length for devices_. */
    std::size_t device_capacity_ = 0U;
    std::size_t device_count_ = 0U;

    /** Setup-allocated static domain route table and its active prefix. */
    sRouteEntry* routes_ = nullptr;
    std::size_t route_capacity_ = 0U;
    std::size_t route_count_ = 0U;

    /** Structural lifecycle; only finishSetup() may enter ready. */
    ecDeSABSetupState setup_state_ = ecDeSABSetupState::uninitialized;

    /** Checked constructor-allocation outcome consumed by the owning Stack. */
    ecDeSABStackResult initialization_result_ =
        ecDeSABStackResult::invalid_state;
};

} // namespace nsDeSAB
