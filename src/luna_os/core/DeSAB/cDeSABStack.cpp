// SPDX-License-Identifier: Apache-2.0

/** @file cDeSABStack.cpp */

#include "cDeSABStack.hpp"

#include "cvDeSABReceiveService.hpp"

#include <cstring>
#include <limits>
#include <new>


namespace nsDeSAB
{

namespace
{

/** Validate one bounded name without reading beyond the permitted 21 bytes. */
ecDeSABStackResult validateName(
    const char* const name,
    const ecDeSABStackResult invalid_result,
    const ecDeSABStackResult too_long_result) noexcept
{
    if ((name == nullptr) || (name[0] == '\0'))
    {
        return invalid_result;
    }

    for (std::size_t index = 0U;
         index <= desab_name_max_length;
         ++index)
    {
        if (name[index] == '\0')
        {
            return ecDeSABStackResult::ok;
        }

        /* Dot is reserved for peer.domain qualification and is never escaped. */
        if (name[index] == '.')
        {
            return invalid_result;
        }
    }

    return too_long_result;
}


template<typename T>
bool validArrayCapacity(const std::size_t count) noexcept
{
    return
        (count != 0U) &&
        (count <= (std::numeric_limits<std::size_t>::max() / sizeof(T)));
}

} // anonymous namespace


cDeSABStack::~cDeSABStack()
{
    releaseStorage();
}


void cDeSABStack::releaseStorage() noexcept
{
    /* Routers borrow names from networks_, so destroy Routers first. */
    for (std::size_t index = 0U; index < network_count_; ++index)
    {
        delete networks_[index].router;
        networks_[index].router = nullptr;
    }

    delete[] tx_inflight_;
    delete[] rx_packages_;
    delete[] tokens_;
    delete[] peers_;
    delete[] networks_;

    tx_inflight_ = nullptr;
    rx_packages_ = nullptr;
    tokens_ = nullptr;
    peers_ = nullptr;
    networks_ = nullptr;
    default_network_ = nullptr;

    tx_inflight_capacity_ = 0U;
    rx_package_capacity_ = 0U;
    rx_packages_available_ = 0U;
    token_capacity_ = 0U;
    token_count_ = 0U;
    peer_capacity_ = 0U;
    peer_count_ = 0U;
    network_capacity_ = 0U;
    network_count_ = 0U;
}


ecDeSABStackResult cDeSABStack::startSetup(
    const sDeSABStackSetup& setup) noexcept
{
    if (setup_state_ != ecDeSABSetupState::uninitialized)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    if (!validArrayCapacity<sNetworkSlot>(setup.network_capacity) ||
        !validArrayCapacity<cDeSABPeerRecord>(setup.peer_capacity) ||
        !validArrayCapacity<cDeSABStackAddressToken>(
            setup.address_token_capacity) ||
        !validArrayCapacity<cPackage>(setup.rx_package_capacity) ||
        !validArrayCapacity<cDeSABTxInFlight>(setup.tx_inflight_capacity))
    {
        setup_state_ = ecDeSABSetupState::error;
        return ecDeSABStackResult::invalid_capacity;
    }

    network_capacity_ = setup.network_capacity;
    peer_capacity_ = setup.peer_capacity;
    token_capacity_ = setup.address_token_capacity;
    rx_package_capacity_ = setup.rx_package_capacity;
    tx_inflight_capacity_ = setup.tx_inflight_capacity;

    /* One checked setup transaction creates every long-lived Stack resource. */
    networks_ = new (std::nothrow) sNetworkSlot[network_capacity_]{};
    peers_ = new (std::nothrow) cDeSABPeerRecord[peer_capacity_];
    tokens_ = new (std::nothrow) cDeSABStackAddressToken[token_capacity_];
    rx_packages_ = new (std::nothrow) cPackage[rx_package_capacity_];
    tx_inflight_ =
        new (std::nothrow) cDeSABTxInFlight[tx_inflight_capacity_]{};

    if ((networks_ == nullptr) ||
        (peers_ == nullptr) ||
        (tokens_ == nullptr) ||
        (rx_packages_ == nullptr) ||
        (tx_inflight_ == nullptr))
    {
        releaseStorage();
        setup_state_ = ecDeSABSetupState::error;
        return ecDeSABStackResult::allocation_failed;
    }

    rx_packages_available_ = rx_package_capacity_;
    setup_state_ = ecDeSABSetupState::configuring;
    return ecDeSABStackResult::ok;
}


cDeSABStack::sNetworkSlot* cDeSABStack::findNetwork(
    const char* const name) noexcept
{
    if (name == nullptr)
    {
        return nullptr;
    }

    for (std::size_t index = 0U; index < network_count_; ++index)
    {
        if (std::strcmp(networks_[index].name, name) == 0)
        {
            return &networks_[index];
        }
    }

    return nullptr;
}


const cDeSABStack::sNetworkSlot* cDeSABStack::findNetwork(
    const char* const name) const noexcept
{
    return const_cast<cDeSABStack*>(this)->findNetwork(name);
}


ecDeSABStackResult cDeSABStack::addNetwork(
    const char* const name,
    const sDeSABRouterSetup& setup) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    const ecDeSABStackResult name_result =
        validateName(
            name,
            ecDeSABStackResult::invalid_network_name,
            ecDeSABStackResult::network_name_too_long);

    if (name_result != ecDeSABStackResult::ok)
    {
        return name_result;
    }

    if (findNetwork(name) != nullptr)
    {
        return ecDeSABStackResult::duplicate_network_name;
    }

    if (network_count_ >= network_capacity_)
    {
        return ecDeSABStackResult::invalid_capacity;
    }

    if ((setup.local_address == defADDRESS_UNASSIGNED) ||
        (setup.local_address == defADDRESS_BROADCAST))
    {
        return ecDeSABStackResult::invalid_address;
    }

    if ((setup.device_capacity == 0U) || (setup.route_capacity == 0U))
    {
        return ecDeSABStackResult::invalid_capacity;
    }

    sNetworkSlot& slot = networks_[network_count_];
    std::strcpy(slot.name, name);

    slot.router = new (std::nothrow) cDeSABRouter(slot.name, setup);

    if (slot.router == nullptr)
    {
        slot.name[0] = '\0';
        return ecDeSABStackResult::allocation_failed;
    }

    const ecDeSABStackResult router_result =
        slot.router->initializationResult();

    if (router_result != ecDeSABStackResult::ok)
    {
        delete slot.router;
        slot.router = nullptr;
        slot.name[0] = '\0';
        return router_result;
    }

    ++network_count_;

    if (default_network_ == nullptr)
    {
        default_network_ = &slot;
    }

    return ecDeSABStackResult::ok;
}


ecDeSABStackResult cDeSABStack::setDefaultNetwork(
    const char* const name) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    sNetworkSlot* const network = findNetwork(name);

    if (network == nullptr)
    {
        return ecDeSABStackResult::invalid_default_network;
    }

    default_network_ = network;
    return ecDeSABStackResult::ok;
}


const char* cDeSABStack::defaultNetworkName() const noexcept
{
    return (default_network_ != nullptr) ? default_network_->name : nullptr;
}


ecDeSABStackResult cDeSABStack::attachDevice(
    const char* const network_name,
    vDeSABDevice& device) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    sNetworkSlot* const network = findNetwork(network_name);

    if (network == nullptr)
    {
        return ecDeSABStackResult::unknown_network;
    }

    /* Pointer identity prevents one logical Device crossing domain ownership. */
    for (std::size_t index = 0U; index < network_count_; ++index)
    {
        if (networks_[index].router->containsDevice(device))
        {
            return ecDeSABStackResult::device_already_attached;
        }
    }

    return network->router->attachDevice(device);
}


cDeSABPeerRecord* cDeSABStack::findPeer(
    const cDeSABRouter& router,
    const char* const peer_name) noexcept
{
    if (peer_name == nullptr)
    {
        return nullptr;
    }

    for (std::size_t index = 0U; index < peer_count_; ++index)
    {
        if ((peers_[index].router_ == &router) &&
            (std::strcmp(peers_[index].name_, peer_name) == 0))
        {
            return &peers_[index];
        }
    }

    return nullptr;
}


cDeSABPeerRecord* cDeSABStack::findPeer(
    const cDeSABRouter& router,
    const uint32_t address) noexcept
{
    for (std::size_t index = 0U; index < peer_count_; ++index)
    {
        if ((peers_[index].router_ == &router) &&
            (peers_[index].current_address_ == address))
        {
            return &peers_[index];
        }
    }

    return nullptr;
}


ecDeSABStackResult cDeSABStack::registerPeer(
    const char* const network_name,
    const char* const peer_name,
    const uint32_t address) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    const ecDeSABStackResult name_result =
        validateName(
            peer_name,
            ecDeSABStackResult::invalid_peer_name,
            ecDeSABStackResult::peer_name_too_long);

    if (name_result != ecDeSABStackResult::ok)
    {
        return name_result;
    }

    sNetworkSlot* const network = findNetwork(network_name);

    if (network == nullptr)
    {
        return ecDeSABStackResult::unknown_network;
    }

    if ((address == defADDRESS_UNASSIGNED) ||
        (address == defADDRESS_BROADCAST) ||
        (address == network->router->localAddress()))
    {
        return ecDeSABStackResult::invalid_address;
    }

    if (findPeer(*network->router, peer_name) != nullptr)
    {
        return ecDeSABStackResult::duplicate_peer_name;
    }

    if (findPeer(*network->router, address) != nullptr)
    {
        return ecDeSABStackResult::duplicate_peer_address;
    }

    if (peer_count_ >= peer_capacity_)
    {
        return ecDeSABStackResult::peer_capacity_exceeded;
    }

    peers_[peer_count_].initialize(peer_name, *network->router, address);
    refreshTokensForPeer(peers_[peer_count_]);
    ++peer_count_;
    return ecDeSABStackResult::ok;
}


ecDeSABStackResult cDeSABStack::addRoute(
    const char* const network_name,
    const uint32_t destination_address,
    vDeSABDevice& device) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    sNetworkSlot* const network = findNetwork(network_name);

    if (network == nullptr)
    {
        return ecDeSABStackResult::unknown_network;
    }

    const ecDeSABStackResult result =
        network->router->addRoute(destination_address, device);

    if (result == ecDeSABStackResult::ok)
    {
        cDeSABPeerRecord* const peer =
            findPeer(*network->router, destination_address);

        if (peer != nullptr)
        {
            refreshTokensForPeer(*peer);
        }
    }

    return result;
}


ecDeSABStackResult cDeSABStack::registerReceiveService(
    const char* const network_name,
    const uint16_t port,
    cvDeSABReceiveService& service) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return (setup_state_ == ecDeSABSetupState::ready)
            ? ecDeSABStackResult::setup_locked
            : ecDeSABStackResult::invalid_state;
    }

    sNetworkSlot* const network = findNetwork(network_name);

    if (network == nullptr)
    {
        return ecDeSABStackResult::unknown_network;
    }

    return network->router->registerReceiveService(port, service);
}


cDeSABStackAddressToken* cDeSABStack::findToken(
    const cDeSABStackAddressToken* const token) noexcept
{
    if (token == nullptr)
    {
        return nullptr;
    }

    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        if (&tokens_[index] == token)
        {
            return &tokens_[index];
        }
    }

    return nullptr;
}


cDeSABStackAddressToken* cDeSABStack::findToken(
    const cDeSABPeerRecord& peer,
    const uint16_t port) noexcept
{
    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        if ((tokens_[index].peer_ == &peer) &&
            (tokens_[index].port_ == port))
        {
            return &tokens_[index];
        }
    }

    return nullptr;
}


void cDeSABStack::refreshTokensForPeer(
    cDeSABPeerRecord& peer) noexcept
{
    if ((peer.router_ == nullptr) ||
        !peer.router_->hasRoute(peer.current_address_))
    {
        return;
    }

    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        if ((tokens_[index].peer_ == &peer) &&
            (tokens_[index].state_ ==
             ecDeSABStackAddressTokenState::pending))
        {
            tokens_[index].state_ = ecDeSABStackAddressTokenState::ready;
        }
    }
}


ecDeSABStackResult cDeSABStack::getAddressToken(
    const char* const network_name,
    const char* const peer_name,
    const uint16_t port,
    const cDeSABStackAddressToken*& token) noexcept
{
    token = nullptr;

    if ((setup_state_ != ecDeSABSetupState::configuring) &&
        (setup_state_ != ecDeSABSetupState::ready))
    {
        return ecDeSABStackResult::invalid_state;
    }

    const ecDeSABStackResult network_name_result =
        validateName(
            network_name,
            ecDeSABStackResult::invalid_network_name,
            ecDeSABStackResult::network_name_too_long);

    if (network_name_result != ecDeSABStackResult::ok)
    {
        return network_name_result;
    }

    const ecDeSABStackResult peer_name_result =
        validateName(
            peer_name,
            ecDeSABStackResult::invalid_peer_name,
            ecDeSABStackResult::peer_name_too_long);

    if (peer_name_result != ecDeSABStackResult::ok)
    {
        return peer_name_result;
    }

    sNetworkSlot* const network = findNetwork(network_name);

    if (network == nullptr)
    {
        return ecDeSABStackResult::unknown_network;
    }

    cDeSABPeerRecord* const peer = findPeer(*network->router, peer_name);

    if (peer == nullptr)
    {
        return ecDeSABStackResult::invalid_peer_name;
    }

    cDeSABStackAddressToken* existing = findToken(*peer, port);

    if (existing != nullptr)
    {
        token = existing;

        switch (existing->state_)
        {
            case ecDeSABStackAddressTokenState::ready:
                return ecDeSABStackResult::ok;

            case ecDeSABStackAddressTokenState::degraded:
                return ecDeSABStackResult::token_degraded;

            case ecDeSABStackAddressTokenState::pending:
                return ecDeSABStackResult::token_pending;
        }
    }

    if (setup_state_ == ecDeSABSetupState::ready)
    {
        return ecDeSABStackResult::setup_locked;
    }

    if (token_count_ >= token_capacity_)
    {
        return ecDeSABStackResult::token_capacity_exceeded;
    }

    const bool route_known =
        peer->router_->hasRoute(peer->current_address_);

    cDeSABStackAddressToken& created = tokens_[token_count_++];
    created.initialize(
        *peer,
        port,
        route_known
            ? ecDeSABStackAddressTokenState::ready
            : ecDeSABStackAddressTokenState::pending);

    token = &created;
    return route_known
        ? ecDeSABStackResult::ok
        : ecDeSABStackResult::route_not_found;
}


ecDeSABStackResult cDeSABStack::getAddressToken(
    const char* const peer_name,
    const uint16_t port,
    const cDeSABStackAddressToken*& token) noexcept
{
    token = nullptr;

    if (default_network_ == nullptr)
    {
        return ecDeSABStackResult::invalid_default_network;
    }

    return getAddressToken(default_network_->name, peer_name, port, token);
}


ecDeSABStackResult cDeSABStack::finishSetup() noexcept
{
    if (setup_state_ == ecDeSABSetupState::ready)
    {
        return ecDeSABStackResult::setup_locked;
    }

    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return ecDeSABStackResult::invalid_state;
    }

    if ((network_count_ == 0U) ||
        (default_network_ == nullptr) ||
        (peer_count_ == 0U) ||
        (findNetwork(default_network_->name) != default_network_))
    {
        return ecDeSABStackResult::incomplete_configuration;
    }

    /* Prevalidate every Router before locking any one of them. */
    for (std::size_t index = 0U; index < network_count_; ++index)
    {
        const cDeSABRouter& router = *networks_[index].router;

        if ((router.setup_state_ != ecDeSABSetupState::configuring) ||
            (router.device_count_ == 0U) ||
            (router.route_count_ == 0U))
        {
            return ecDeSABStackResult::incomplete_configuration;
        }
    }

    /* Every configured peer must have an explicit route in its own domain. */
    for (std::size_t index = 0U; index < peer_count_; ++index)
    {
        cDeSABPeerRecord& peer = peers_[index];

        if ((peer.router_ == nullptr) ||
            !peer.router_->hasRoute(peer.current_address_))
        {
            return ecDeSABStackResult::incomplete_configuration;
        }

        refreshTokensForPeer(peer);
    }

    /* No unresolved token may escape into normal deterministic runtime. */
    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        if (tokens_[index].state_ != ecDeSABStackAddressTokenState::ready)
        {
            return ecDeSABStackResult::incomplete_configuration;
        }
    }

    for (std::size_t index = 0U; index < network_count_; ++index)
    {
        const ecDeSABStackResult result =
            networks_[index].router->finishSetup();

        if (result != ecDeSABStackResult::ok)
        {
            setup_state_ = ecDeSABSetupState::error;
            return result;
        }
    }

    setup_state_ = ecDeSABSetupState::ready;
    return ecDeSABStackResult::ok;
}


cDeSABTxInFlight* cDeSABStack::reserveTxEntry() noexcept
{
    for (std::size_t index = 0U; index < tx_inflight_capacity_; ++index)
    {
        if (tx_inflight_[index].state_ == ecDeSABTxState::unknown)
        {
            return &tx_inflight_[index];
        }
    }

    return nullptr;
}


cDeSABTxInFlight* cDeSABStack::findTxEntry(
    const cPackage& packet) noexcept
{
    for (std::size_t index = 0U; index < tx_inflight_capacity_; ++index)
    {
        if (tx_inflight_[index].package_ == &packet)
        {
            return &tx_inflight_[index];
        }
    }

    return nullptr;
}


const cDeSABTxInFlight* cDeSABStack::findTxEntry(
    const cPackage& packet) const noexcept
{
    return const_cast<cDeSABStack*>(this)->findTxEntry(packet);
}


ecDeSABStackResult cDeSABStack::sendPackage(
    const cDeSABStackAddressToken* const destination,
    cPackage& packet,
    const sDeSABStackSendOptions& options) noexcept
{
    if (setup_state_ != ecDeSABSetupState::ready)
    {
        return ecDeSABStackResult::not_ready;
    }

    cDeSABStackAddressToken* const token = findToken(destination);

    if (token == nullptr)
    {
        return ecDeSABStackResult::invalid_argument;
    }

    if (token->state_ == ecDeSABStackAddressTokenState::pending)
    {
        return ecDeSABStackResult::token_pending;
    }

    if (token->state_ == ecDeSABStackAddressTokenState::degraded)
    {
        return ecDeSABStackResult::token_degraded;
    }

    if (options.request_ack)
    {
        return ecDeSABStackResult::unsupported_option;
    }

    if ((packet.state() != ecPackageState::free) &&
        (packet.state() != ecPackageState::preparing))
    {
        return ecDeSABStackResult::packet_busy;
    }

    if (findTxEntry(packet) != nullptr)
    {
        return ecDeSABStackResult::packet_busy;
    }

    if ((token->peer_ == nullptr) || (token->peer_->router_ == nullptr))
    {
        return ecDeSABStackResult::invalid_argument;
    }

    cDeSABTxInFlight* const transaction = reserveTxEntry();

    if (transaction == nullptr)
    {
        return ecDeSABStackResult::tx_inflight_capacity_exceeded;
    }

    /* Header completion is transactional so immediate failure changes nothing. */
    const sEndpoint previous_source = packet.source();
    const sEndpoint previous_destination = packet.destination();
    const ecPackageFlag previous_flags = packet.flags();
    const uint8_t previous_hop_count = packet.hop_count();
    const ecPackageState previous_state = packet.state();

    packet.set_source({token->peer_->router_->localAddress(), options.source_port});
    packet.set_destination({token->peer_->current_address_, token->port_});
    packet.set_hop_count(0U);
    packet.clear_flag(ecPackageFlag::acknowledge);
    packet.clear_flag(ecPackageFlag::negative_acknowledge);
    packet.clear_flag(ecPackageFlag::broadcast);
    packet.clear_flag(ecPackageFlag::request_ack);
    packet.set_state(ecPackageState::waiting_for_transmit);

    transaction->owner_ = this;
    transaction->package_ = &packet;
    transaction->router_ = token->peer_->router_;
    transaction->token_ = token;
    transaction->device_ = nullptr;
    transaction->state_ = ecDeSABTxState::in_flight;
    transaction->result_ = ecDeSABTxResult::none;

    const ecDeSABStackResult result =
        transaction->router_->sendPackage(packet, *transaction);

    if (result == ecDeSABStackResult::ok)
    {
        return result;
    }

    packet.set_source(previous_source);
    packet.set_destination(previous_destination);
    packet.set_flags(previous_flags);
    packet.set_hop_count(previous_hop_count);
    packet.set_state(previous_state);
    transaction->clear();
    return result;
}


void cDeSABStack::onRouterTransmitFinished(
    cDeSABTxInFlight& transaction,
    const ecDeSABDeviceTransmitOutcome outcome) noexcept
{
    if ((transaction.owner_ != this) ||
        (transaction.package_ == nullptr) ||
        (transaction.state_ != ecDeSABTxState::in_flight))
    {
        return;
    }

    if (outcome == ecDeSABDeviceTransmitOutcome::transmitted)
    {
        transaction.result_ = ecDeSABTxResult::transmitted;
    }
    else
    {
        transaction.result_ = ecDeSABTxResult::transport_failure;

        if (transaction.token_ != nullptr)
        {
            transaction.token_->state_ =
                ecDeSABStackAddressTokenState::degraded;
        }
    }

    transaction.state_ = ecDeSABTxState::completed;

    /* End exclusive DeSAB access while preserving payload/header diagnostics. */
    transaction.package_->set_state(ecPackageState::free);
}


ecDeSABStackResult cDeSABStack::transmissionStatus(
    const cPackage& packet,
    ecDeSABTxState& state,
    ecDeSABTxResult& result) const noexcept
{
    const cDeSABTxInFlight* const transaction = findTxEntry(packet);

    if (transaction == nullptr)
    {
        state = ecDeSABTxState::unknown;
        result = ecDeSABTxResult::none;
        return ecDeSABStackResult::invalid_argument;
    }

    state = transaction->state_;
    result = transaction->result_;
    return ecDeSABStackResult::ok;
}


ecDeSABStackResult cDeSABStack::releaseCompletedTransmission(
    cPackage& packet) noexcept
{
    cDeSABTxInFlight* const transaction = findTxEntry(packet);

    if (transaction == nullptr)
    {
        return ecDeSABStackResult::invalid_argument;
    }

    if (transaction->state_ != ecDeSABTxState::completed)
    {
        return ecDeSABStackResult::packet_busy;
    }

    transaction->clear();
    return ecDeSABStackResult::ok;
}


cPackage* cDeSABStack::acquireRxPackage() noexcept
{
    if ((setup_state_ != ecDeSABSetupState::ready) ||
        (rx_packages_available_ == 0U))
    {
        return nullptr;
    }

    for (std::size_t index = 0U; index < rx_package_capacity_; ++index)
    {
        if (rx_packages_[index].state() == ecPackageState::free)
        {
            rx_packages_[index].set_state(ecPackageState::preparing);
            --rx_packages_available_;
            return &rx_packages_[index];
        }
    }

    return nullptr;
}


void cDeSABStack::releaseRxPackage(cPackage& packet) noexcept
{
    for (std::size_t index = 0U; index < rx_package_capacity_; ++index)
    {
        if (&rx_packages_[index] == &packet)
        {
            if (rx_packages_[index].state() != ecPackageState::free)
            {
                rx_packages_[index].reset();
                ++rx_packages_available_;
            }
            return;
        }
    }
}

} // namespace nsDeSAB
