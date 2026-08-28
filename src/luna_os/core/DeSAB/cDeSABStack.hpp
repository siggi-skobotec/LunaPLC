// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file cDeSABStack.hpp
 * @brief Multi-domain Luna-facing DeSAB setup and send facade.
 */

#include "cDeSABPeerRecord.hpp"
#include "cDeSABRouter.hpp"
#include "cDeSABStackAddressToken.hpp"
#include "cDeSABStackStorage.hpp"
#include "cDeSABStackTypes.hpp"

#include <cstddef>
#include <cstdint>


namespace nsDeSAB
{

class cvDeSABReceiveService;


/**
 * @class cDeSABStack
 * @brief Owner and public facade of all local DeSAB network domains.
 *
 * cLuna is intended to own one Stack. The Stack owns Routers so normal
 * application code cannot accidentally retain one Router and bypass canonical
 * domain selection. It also owns peer identities, Address Tokens, the shared
 * RX package pool and bounded TX in-flight bookkeeping.
 *
 * Setup lifecycle:
 *
 *     uninitialized -> startSetup() -> configuring
 *     configuring   -> finishSetup() -> ready
 *
 * Every structural API fails with setup_locked after successful finalization.
 * Setup-time name lookup is intentionally linear and String-based; runtime TX
 * uses only a stable Token -> PeerRecord -> Router chain.
 *
 * Threading/timing: setup and runtime methods must be serialized in the DeSAB
 * execution context. No method is an ISR API. Runtime send, status and Device
 * completion paths allocate no memory and perform only bounded linear lookup.
 * The Stack, its Routers, registered Devices and every in-flight Package must
 * remain alive until all accepted Device completions have returned; destruction
 * is a shutdown/test operation and does not cancel active transport work.
 */
class cDeSABStack final
{
public:
    cDeSABStack() noexcept = default;
    ~cDeSABStack();

    cDeSABStack(const cDeSABStack&) = delete;
    cDeSABStack& operator=(const cDeSABStack&) = delete;
    cDeSABStack(cDeSABStack&&) = delete;
    cDeSABStack& operator=(cDeSABStack&&) = delete;

    /**
     * @brief Allocate all Stack-wide bounded storage and enter configuration.
     *
     * Every configured capacity must be nonzero and fit safe allocation-size
     * arithmetic. Allocation uses nothrow new during setup only and is checked
     * as one transaction. Failure leaves the Stack in error and releases any
     * partial allocation; no normal runtime may begin.
     */
    ecDeSABStackResult startSetup(
        const sDeSABStackSetup& setup) noexcept;

    /**
     * @brief Add one named domain and create its owned Router/Manager pair.
     *
     * name is copied into 21-byte Stack-owned storage. Names are byte-bounded
     * to 20 excluding NUL because resource use and diagnostics must remain
     * deterministic. '.' is rejected because it is reserved for canonical
     * peer.domain qualification; no escaping syntax is invented here.
     * Duplicate names never replace an existing Router. The first successful
     * network becomes the default automatically.
     */
    ecDeSABStackResult addNetwork(
        const char* name,
        const sDeSABRouterSetup& setup) noexcept;

    /**
     * @brief Select an already registered default domain during setup.
     *
     * default is only a lookup alias. Tokens already resolved through the old
     * default retain their canonical PeerRecord/Router and are never retargeted.
     */
    ecDeSABStackResult setDefaultNetwork(const char* name) noexcept;

    /**
     * @brief Attach one externally living Device to a named domain.
     *
     * Ownership is not transferred. The Device and its App-owned physical
     * hardware dependency must outlive this Stack. The same Device object may
     * belong to only one Router. Attachment is immutable after finishSetup().
     */
    ecDeSABStackResult attachDevice(
        const char* network_name,
        vDeSABDevice& device) noexcept;

    /**
     * @brief Register one persistent logical peer in one canonical domain.
     *
     * The name is copied once into a Stack-owned PeerRecord. Separate Tokens
     * for different ports point to that same record. Names longer than 20
     * bytes, empty names and names containing '.' are rejected without
     * truncation. The initial numerical address must be unique in the domain.
     */
    ecDeSABStackResult registerPeer(
        const char* network_name,
        const char* peer_name,
        uint32_t address) noexcept;

    /**
     * @brief Register an explicit static destination -> Device route.
     *
     * The Device must already be attached to the named Router. No route is
     * inferred merely because the Router has one Device. Duplicate destination
     * routes fail instead of replacing configured physical topology.
     */
    ecDeSABStackResult addRoute(
        const char* network_name,
        uint32_t destination_address,
        vDeSABDevice& device) noexcept;

    /**
     * @brief Bind a receive Service to one port in one domain Manager.
     *
     * Service ownership remains external. Registration is routed through the
     * named Router solely during setup; runtime local ingress enters through
     * cDeSABRouter::receiveLocalPackage().
     */
    ecDeSABStackResult registerReceiveService(
        const char* network_name,
        uint16_t port,
        cvDeSABReceiveService& service) noexcept;

    /**
     * @brief Resolve/intern a peer-port Token in an explicit domain.
     *
     * Repeated resolution returns the same pointer. New Tokens may be created
     * only while configuring. A Token may be created PENDING before its static
     * route is registered; route_not_found is then returned with token still
     * set. finishSetup() refuses unresolved Tokens and makes all usable Tokens
     * READY. No discovery is started by this static first implementation.
     */
    ecDeSABStackResult getAddressToken(
        const char* network_name,
        const char* peer_name,
        uint16_t port,
        const cDeSABStackAddressToken*& token) noexcept;

    /**
     * @brief Resolve/intern a Token using the current setup default domain.
     *
     * The default is resolved immediately to a canonical PeerRecord. A later
     * setup-time default change therefore cannot retarget the returned Token.
     */
    ecDeSABStackResult getAddressToken(
        const char* peer_name,
        uint16_t port,
        const cDeSABStackAddressToken*& token) noexcept;

    /**
     * @brief Validate all configured domains/resources and freeze structure.
     *
     * Validation includes a valid default, non-empty domain topology, every
     * PeerRecord having a matching explicit static route, every Token resolving
     * through its peer's Router, and every Router having attached Devices and
     * routes. Success is the only transition to ready.
     */
    ecDeSABStackResult finishSetup() noexcept;

    /**
     * @brief Accept a Service-owned Package for asynchronous transmission.
     *
     * Submission uses the Token's canonical Router and current PeerRecord
     * address, never String lookup. The Stack sets source/destination endpoint,
     * hop count and ACK flag. Only ok establishes an exclusive loan; immediate
     * failure restores all modified packet metadata and ownership.
     *
     * The initial Router supports physical no-ACK transmission only. Setting
     * request_ack returns unsupported_option before changing the Package;
     * bounded ACK/retry state remains deliberately deferred.
     */
    ecDeSABStackResult sendPackage(
        const cDeSABStackAddressToken* destination,
        cPackage& packet,
        const sDeSABStackSendOptions& options = {}) noexcept;

    /**
     * @brief Poll the Stack-owned bookkeeping for one Service Package.
     *
     * The Package pointer is used only as stable identity. A completed record
     * retains its result until releaseCompletedTransmission() succeeds.
     */
    ecDeSABStackResult transmissionStatus(
        const cPackage& packet,
        ecDeSABTxState& state,
        ecDeSABTxResult& result) const noexcept;

    /**
     * @brief Release a completed bookkeeping slot for reuse.
     *
     * This does not delete or reset the Service-owned Package. In-flight slots
     * cannot be released. The sender must consume the result and release the
     * record before submitting the same Package again.
     */
    ecDeSABStackResult releaseCompletedTransmission(
        cPackage& packet) noexcept;

    [[nodiscard]]
    ecDeSABSetupState setupState() const noexcept
    {
        return setup_state_;
    }

    [[nodiscard]]
    std::size_t networkCount() const noexcept
    {
        return network_count_;
    }

    [[nodiscard]]
    std::size_t peerCount() const noexcept
    {
        return peer_count_;
    }

    [[nodiscard]]
    std::size_t addressTokenCount() const noexcept
    {
        return token_count_;
    }

    [[nodiscard]]
    std::size_t rxPackageCapacity() const noexcept
    {
        return rx_package_capacity_;
    }

    [[nodiscard]]
    std::size_t rxPackagesAvailable() const noexcept
    {
        return rx_packages_available_;
    }

    /** Stack-owned readable default name, or nullptr before registration. */
    [[nodiscard]]
    const char* defaultNetworkName() const noexcept;

private:
    friend class cDeSABRouter;

    /**
     * One stable domain-name slot and its Stack-owned Router. Names are stored
     * here rather than in caller memory or duplicated into Router lookup keys.
     */
    struct sNetworkSlot
    {
        char name[desab_name_storage_size]{};
        cDeSABRouter* router = nullptr;
    };

    /** Release all owned setup storage; used by destructor and failed setup. */
    void releaseStorage() noexcept;

    /** Linear setup lookup; never used by runtime sendPackage(). */
    [[nodiscard]]
    sNetworkSlot* findNetwork(const char* name) noexcept;

    [[nodiscard]]
    const sNetworkSlot* findNetwork(const char* name) const noexcept;

    /** Locate canonical peer identity by already-resolved Router plus name. */
    [[nodiscard]]
    cDeSABPeerRecord* findPeer(
        const cDeSABRouter& router,
        const char* peer_name) noexcept;

    /** Detect numerical identity conflicts inside exactly one domain. */
    [[nodiscard]]
    cDeSABPeerRecord* findPeer(
        const cDeSABRouter& router,
        uint32_t address) noexcept;

    /** Validate an opaque Token by identity without dereferencing caller data. */
    [[nodiscard]]
    cDeSABStackAddressToken* findToken(
        const cDeSABStackAddressToken* token) noexcept;

    /** Interning lookup for one shared PeerRecord and destination port. */
    [[nodiscard]]
    cDeSABStackAddressToken* findToken(
        const cDeSABPeerRecord& peer,
        uint16_t port) noexcept;

    /** Mark pending Tokens READY once their explicit static route exists. */
    void refreshTokensForPeer(cDeSABPeerRecord& peer) noexcept;

    /** Reserve a free Stack-wide TX state slot without allocating. */
    [[nodiscard]]
    cDeSABTxInFlight* reserveTxEntry() noexcept;

    [[nodiscard]]
    cDeSABTxInFlight* findTxEntry(const cPackage& packet) noexcept;

    [[nodiscard]]
    const cDeSABTxInFlight* findTxEntry(
        const cPackage& packet) const noexcept;

    /**
     * Final Router-to-Stack transaction callback. It returns the Package loan
     * to its Service and retains only the completed status record.
     */
    void onRouterTransmitFinished(
        cDeSABTxInFlight& transaction,
        ecDeSABDeviceTransmitOutcome outcome) noexcept;

    /**
     * Future Router-only RX allocator. Pool memory is Stack-owned; a Router
     * controls a borrowed slot until releaseRxPackage(). No runtime heap path
     * exists even though ingress parsing is not implemented in this task.
     */
    [[nodiscard]]
    cPackage* acquireRxPackage() noexcept;

    void releaseRxPackage(cPackage& packet) noexcept;

    /** Stack-owned persistent domain registry and active prefix. */
    sNetworkSlot* networks_ = nullptr;
    std::size_t network_capacity_ = 0U;
    std::size_t network_count_ = 0U;

    /** Alias to one active network slot; never owns or copies its name. */
    sNetworkSlot* default_network_ = nullptr;

    /** Stack-owned stable logical peer registry. */
    cDeSABPeerRecord* peers_ = nullptr;
    std::size_t peer_capacity_ = 0U;
    std::size_t peer_count_ = 0U;

    /** Stack-owned stable Token registry; active slots are never moved. */
    cDeSABStackAddressToken* tokens_ = nullptr;
    std::size_t token_capacity_ = 0U;
    std::size_t token_count_ = 0U;

    /** Shared RX package array allocated once in setup and never resized. */
    cPackage* rx_packages_ = nullptr;
    std::size_t rx_package_capacity_ = 0U;
    std::size_t rx_packages_available_ = 0U;

    /** Bounded references/state for Service-owned TX Packages. */
    cDeSABTxInFlight* tx_inflight_ = nullptr;
    std::size_t tx_inflight_capacity_ = 0U;

    /** Global structural setup lock and failure state. */
    ecDeSABSetupState setup_state_ = ecDeSABSetupState::uninitialized;
};

} // namespace nsDeSAB
