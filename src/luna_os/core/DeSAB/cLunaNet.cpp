// SPDX-License-Identifier: Apache-2.0

#include "cLunaNet.hpp"

#include <cstring>

namespace nsDeSAB
{
namespace
{
constexpr std::size_t no_index = static_cast<std::size_t>(-1);
}

tLunaNetID cDeSABAddressToken::peerNetId() const noexcept
{
    return valid() ? network_->peers_[peer_index_].net_id : desab_unassigned_id;
}
const char* cDeSABAddressToken::peerName() const noexcept
{
    return valid() ? network_->peers_[peer_index_].name : nullptr;
}

cLunaNet::cTxReservation::~cTxReservation() { cancel(); }
cLunaNet::cTxReservation::cTxReservation(cTxReservation&& other) noexcept
    : network_(other.network_), slot_(other.slot_)
{ other.network_ = nullptr; }
cLunaNet::cTxReservation& cLunaNet::cTxReservation::operator=(cTxReservation&& other) noexcept
{
    if (this != &other)
    {
        cancel();
        network_ = other.network_;
        slot_ = other.slot_;
        other.network_ = nullptr;
    }
    return *this;
}
cPackage* cLunaNet::cTxReservation::packet() noexcept
{ return network_ == nullptr ? nullptr : &network_->tx_slots_[slot_].packet; }
ecLunaNetResult cLunaNet::cTxReservation::commit(
    const cDeSABAddressToken& destination,
    uint16_t source_port,
    bool request_ack) noexcept
{
    if (network_ == nullptr) { return ecLunaNetResult::invalid_state; }
    cLunaNet* const owner = network_;
    network_ = nullptr;
    return owner->commitReservation(slot_, destination, source_port, request_ack);
}
ecLunaNetResult cLunaNet::cTxReservation::commitReply(
    const cDeSABReplyToken& reply,
    bool request_ack) noexcept
{
    if (network_ == nullptr) { return ecLunaNetResult::invalid_state; }
    cLunaNet* const owner = network_;
    network_ = nullptr;
    return owner->commitReplyReservation(slot_, reply, request_ack);
}
void cLunaNet::cTxReservation::cancel() noexcept
{
    if (network_ != nullptr)
    {
        network_->releaseSlot(slot_);
        network_ = nullptr;
    }
}

cLunaNet::~cLunaNet()
{
    for (std::size_t index = transport_count_; index > 0U; --index)
    {
        sTransport& item = transports_[index - 1U];
        if (item.destroy != nullptr) { item.destroy(item.object); }
    }
    delete[] tx_slots_;
    delete[] tokens_;
    delete[] bindings_;
    delete[] routes_;
    delete[] transports_;
    delete[] peers_;
}

ecLunaNetResult cLunaNet::configure(
    const sLunaNetSetup& setup,
    vDeSABErrorSink* error_sink) noexcept
{
    if (setup_.local_net_id != desab_unassigned_id || state_ != ecLunaNetState::configuring)
    { return ecLunaNetResult::invalid_state; }
    if (setup.local_net_id == desab_unassigned_id ||
        setup.local_net_id == desab_broadcast_id ||
        setup.peer_capacity == 0U || setup.route_capacity == 0U ||
        setup.service_capacity == 0U || setup.address_token_capacity == 0U ||
        setup.transport_capacity == 0U || setup.tx_pool_capacity == 0U ||
        setup.control_tx_reserve == 0U ||
        setup.control_tx_reserve >= setup.tx_pool_capacity)
    { return ecLunaNetResult::invalid_argument; }

    peers_ = new (std::nothrow) sPeer[setup.peer_capacity];
    transports_ = new (std::nothrow) sTransport[setup.transport_capacity];
    routes_ = new (std::nothrow) sRoute[setup.route_capacity];
    bindings_ = new (std::nothrow) sBinding[setup.service_capacity];
    tokens_ = new (std::nothrow) cDeSABAddressToken[setup.address_token_capacity];
    tx_slots_ = new (std::nothrow) sTxSlot[setup.tx_pool_capacity];
    if (peers_ == nullptr || transports_ == nullptr || routes_ == nullptr ||
        bindings_ == nullptr || tokens_ == nullptr || tx_slots_ == nullptr)
    {
        state_ = ecLunaNetState::error;
        return ecLunaNetResult::allocation_failed;
    }
    setup_ = setup;
    error_sink_ = error_sink;
    return ecLunaNetResult::ok;
}

bool cLunaNet::validName(const char* name) noexcept
{
    if (name == nullptr || name[0] == '\0') { return false; }
    std::size_t size = 0U;
    for (; name[size] != '\0'; ++size)
    {
        const char value = name[size];
        const bool allowed = (value >= 'a' && value <= 'z') ||
                             (value >= 'A' && value <= 'Z') ||
                             (value >= '0' && value <= '9') || value == '_' || value == '-';
        if (!allowed || size >= name_capacity) { return false; }
    }
    return size != 0U;
}

std::size_t cLunaNet::findPeer(tLunaNetID id) const noexcept
{
    for (std::size_t index = 0U; index < peer_count_; ++index)
    { if (peers_[index].net_id == id) { return index; } }
    return no_index;
}
std::size_t cLunaNet::findPeer(const char* name) const noexcept
{
    if (name == nullptr) { return no_index; }
    for (std::size_t index = 0U; index < peer_count_; ++index)
    { if (std::strcmp(peers_[index].name, name) == 0) { return index; } }
    return no_index;
}
vDeSABTransport* cLunaNet::findRoute(tLunaNetID destination) const noexcept
{
    for (std::size_t index = 0U; index < route_count_; ++index)
    { if (routes_[index].destination == destination) { return routes_[index].transport; } }
    return nullptr;
}
vDeSABReceiveService* cLunaNet::findService(uint16_t port) const noexcept
{
    for (std::size_t index = 0U; index < binding_count_; ++index)
    { if (bindings_[index].port == port) { return bindings_[index].service; } }
    return nullptr;
}
bool cLunaNet::ownsTransport(const vDeSABTransport& transport) const noexcept
{
    for (std::size_t index = 0U; index < transport_count_; ++index)
    { if (transports_[index].object == &transport) { return true; } }
    return false;
}

ecLunaNetResult cLunaNet::addPeer(const char* name, tLunaNetID net_id) noexcept
{
    if (state_ != ecLunaNetState::configuring || peers_ == nullptr)
    { return ecLunaNetResult::invalid_state; }
    if (!validName(name) || net_id == desab_unassigned_id || net_id == desab_broadcast_id ||
        net_id == setup_.local_net_id)
    { return ecLunaNetResult::invalid_argument; }
    if (findPeer(name) != no_index || findPeer(net_id) != no_index)
    { return ecLunaNetResult::duplicate; }
    if (peer_count_ >= setup_.peer_capacity) { return ecLunaNetResult::capacity_exceeded; }
    std::strncpy(peers_[peer_count_].name, name, name_capacity);
    peers_[peer_count_].name[name_capacity] = '\0';
    peers_[peer_count_].net_id = net_id;
    ++peer_count_;
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNet::addRoute(
    tLunaNetID destination, vDeSABTransport& transport) noexcept
{
    if (state_ != ecLunaNetState::configuring) { return ecLunaNetResult::invalid_state; }
    if (findPeer(destination) == no_index || !ownsTransport(transport))
    { return ecLunaNetResult::invalid_argument; }
    if (findRoute(destination) != nullptr) { return ecLunaNetResult::duplicate; }
    if (route_count_ >= setup_.route_capacity) { return ecLunaNetResult::capacity_exceeded; }
    routes_[route_count_++] = {destination, &transport};
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNet::bindService(
    uint16_t port, vDeSABReceiveService& service) noexcept
{
    if (state_ != ecLunaNetState::configuring) { return ecLunaNetResult::invalid_state; }
    if (findService(port) != nullptr) { return ecLunaNetResult::duplicate; }
    if (binding_count_ >= setup_.service_capacity) { return ecLunaNetResult::capacity_exceeded; }
    bindings_[binding_count_++] = {port, &service};
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNet::createAddressToken(
    const char* peer_name,
    uint16_t port,
    const cDeSABAddressToken*& token) noexcept
{
    token = nullptr;
    if (state_ != ecLunaNetState::configuring) { return ecLunaNetResult::invalid_state; }
    const std::size_t peer = findPeer(peer_name);
    if (peer == no_index || findRoute(peers_[peer].net_id) == nullptr)
    { return ecLunaNetResult::route_not_found; }
    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        if (tokens_[index].peer_index_ == peer && tokens_[index].port_ == port)
        { token = &tokens_[index]; return ecLunaNetResult::ok; }
    }
    if (token_count_ >= setup_.address_token_capacity)
    { return ecLunaNetResult::capacity_exceeded; }
    cDeSABAddressToken& created = tokens_[token_count_++];
    created.network_ = this;
    created.peer_index_ = peer;
    created.port_ = port;
    token = &created;
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNet::reserveApplicationTx(cTxReservation& reservation) noexcept
{
    reservation.cancel();
    if (state_ != ecLunaNetState::armed && state_ != ecLunaNetState::online)
    { return ecLunaNetResult::invalid_state; }
    const std::size_t application_slots = setup_.tx_pool_capacity - setup_.control_tx_reserve;
    for (std::size_t index = 0U; index < application_slots; ++index)
    {
        if (tx_slots_[index].state == ecTxState::free)
        {
            tx_slots_[index].state = ecTxState::reserved;
            tx_slots_[index].control = false;
            tx_slots_[index].packet.reset();
            ++diagnostics_.tx_pool_current_use;
            if (diagnostics_.tx_pool_current_use > diagnostics_.tx_pool_high_water)
            { diagnostics_.tx_pool_high_water = diagnostics_.tx_pool_current_use; }
            reservation = cTxReservation(*this, index);
            return ecLunaNetResult::ok;
        }
    }
    ++diagnostics_.tx_pool_exhausted;
    report(ecDeSABSeverity::warning, ecDeSABError::tx_pool_exhausted);
    return ecLunaNetResult::application_tx_exhausted;
}

ecLunaNetResult cLunaNet::reserveControl(std::size_t& slot) noexcept
{
    const std::size_t first_reserved = setup_.tx_pool_capacity - setup_.control_tx_reserve;
    for (std::size_t pass = 0U; pass < 2U; ++pass)
    {
        const std::size_t begin = pass == 0U ? first_reserved : 0U;
        const std::size_t end = pass == 0U ? setup_.tx_pool_capacity : first_reserved;
        for (std::size_t index = begin; index < end; ++index)
        {
            if (tx_slots_[index].state == ecTxState::free)
            {
                slot = index;
                tx_slots_[index].state = ecTxState::reserved;
                tx_slots_[index].control = true;
                tx_slots_[index].packet.reset();
                ++diagnostics_.tx_pool_current_use;
                if (diagnostics_.tx_pool_current_use > diagnostics_.tx_pool_high_water)
                { diagnostics_.tx_pool_high_water = diagnostics_.tx_pool_current_use; }
                return ecLunaNetResult::ok;
            }
        }
    }
    ++diagnostics_.control_tx_exhausted;
    report(ecDeSABSeverity::warning, ecDeSABError::control_tx_exhausted);
    return ecLunaNetResult::control_tx_exhausted;
}

ecLunaNetResult cLunaNet::commitReservation(
    std::size_t slot,
    const cDeSABAddressToken& destination,
    uint16_t source_port,
    bool request_ack) noexcept
{
    if (slot >= setup_.tx_pool_capacity || tx_slots_[slot].state != ecTxState::reserved ||
        destination.network_ != this || destination.peer_index_ >= peer_count_ ||
        !tx_slots_[slot].packet.isStructurallySerializable())
    {
        if (slot < setup_.tx_pool_capacity) { releaseSlot(slot); }
        return ecLunaNetResult::invalid_argument;
    }
    sTxSlot& tx = tx_slots_[slot];
    vDeSABTransport* const route = findRoute(peers_[destination.peer_index_].net_id);
    if (route == nullptr)
    {
        releaseSlot(slot);
        return ecLunaNetResult::route_not_found;
    }
    sPackageHeader& header = tx.packet.headerForConstruction();
    header.protocol = desab_v1_protocol;
    header.flags = request_ack ? ecPackageFlag::request_ack : ecPackageFlag::none;
    header.source = {setup_.local_net_id, source_port};
    header.destination = {peers_[destination.peer_index_].net_id, destination.port_};
    header.package_id = next_package_id_++;
    header.hop_count = 0U;
    tx.transport = route;
    tx.retries = 0U;
    tx.state = ecTxState::queued;
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNet::commitReplyReservation(
    std::size_t slot,
    const cDeSABReplyToken& reply,
    bool request_ack) noexcept
{
    if (slot >= setup_.tx_pool_capacity || tx_slots_[slot].state != ecTxState::reserved ||
        reply.network_ != this || reply.peer_net_id_ == desab_unassigned_id ||
        !tx_slots_[slot].packet.isStructurallySerializable())
    {
        if (slot < setup_.tx_pool_capacity) { releaseSlot(slot); }
        return ecLunaNetResult::invalid_argument;
    }
    vDeSABTransport* const route = findRoute(reply.peer_net_id_);
    if (route == nullptr) { releaseSlot(slot); return ecLunaNetResult::route_not_found; }
    sTxSlot& tx = tx_slots_[slot];
    sPackageHeader& header = tx.packet.headerForConstruction();
    header.protocol = desab_v1_protocol;
    header.flags = request_ack ? ecPackageFlag::request_ack : ecPackageFlag::none;
    header.source = {setup_.local_net_id, reply.local_port_};
    header.destination = {reply.peer_net_id_, reply.remote_port_};
    header.package_id = next_package_id_++;
    header.hop_count = 0U;
    tx.transport = route;
    tx.retries = 0U;
    tx.state = ecTxState::queued;
    return ecLunaNetResult::ok;
}

void cLunaNet::releaseSlot(std::size_t slot) noexcept
{
    if (slot >= setup_.tx_pool_capacity || tx_slots_[slot].state == ecTxState::free) { return; }
    tx_slots_[slot].packet.reset();
    tx_slots_[slot].state = ecTxState::free;
    tx_slots_[slot].transport = nullptr;
    tx_slots_[slot].deadline = 0U;
    tx_slots_[slot].retries = 0U;
    tx_slots_[slot].control = false;
    if (diagnostics_.tx_pool_current_use != 0U) { --diagnostics_.tx_pool_current_use; }
}

ecLunaNetResult cLunaNet::up() noexcept
{
    if (state_ != ecLunaNetState::configuring || peers_ == nullptr)
    { return ecLunaNetResult::invalid_state; }
    if (transport_count_ == 0U)
    { return ecLunaNetResult::incomplete_configuration; }
    for (std::size_t peer = 0U; peer < peer_count_; ++peer)
    { if (findRoute(peers_[peer].net_id) == nullptr) { return ecLunaNetResult::incomplete_configuration; } }
    for (std::size_t index = 0U; index < transport_count_; ++index)
    { if (!transports_[index].object->isOperational()) { return ecLunaNetResult::incomplete_configuration; } }
    state_ = ecLunaNetState::armed;
    return ecLunaNetResult::ok;
}
ecLunaNetResult cLunaNet::enterOnline() noexcept
{
    if (state_ != ecLunaNetState::armed) { return ecLunaNetResult::invalid_state; }
    state_ = ecLunaNetState::online;
    return ecLunaNetResult::ok;
}

void cLunaNet::process1kHz(uint32_t now_ms) noexcept
{
    if (state_ != ecLunaNetState::online) { return; }
    now_ms_ = now_ms;
    for (std::size_t index = 0U; index < transport_count_; ++index)
    { transports_[index].object->process(*this); }

    for (std::size_t index = 0U; index < setup_.tx_pool_capacity; ++index)
    {
        sTxSlot& tx = tx_slots_[index];
        if (tx.state == ecTxState::waiting_ack && deadlineReached(now_ms_, tx.deadline))
        {
            ++diagnostics_.timeout;
            ++tx.transport->diagnosticsForOwner().timeout;
            retryOrFinish(index, true, true);
        }
    }
    for (std::size_t pass = 0U; pass < 2U; ++pass)
    {
        const bool want_control = pass == 0U;
        for (std::size_t index = 0U; index < setup_.tx_pool_capacity; ++index)
        {
            sTxSlot& tx = tx_slots_[index];
            if (tx.state != ecTxState::queued || tx.control != want_control) { continue; }
            const ecDeSABTransportSubmitResult result = tx.transport->submit(tx.packet);
            if (result == ecDeSABTransportSubmitResult::accepted)
            { tx.state = ecTxState::transmitting; }
            else if (result == ecDeSABTransportSubmitResult::failed)
            {
                ++diagnostics_.route_submission_failure;
                report(ecDeSABSeverity::error, ecDeSABError::route_submission);
                if (!tx.control) { recordApplicationDelivery(false); }
                releaseSlot(index);
            }
        }
    }
}

void cLunaNet::queueControl(const cPackage& received, ecNackReason* reason) noexcept
{
    std::size_t slot = 0U;
    if (reserveControl(slot) != ecLunaNetResult::ok) { return; }
    sTxSlot& tx = tx_slots_[slot];
    const bool ack = reason == nullptr;
    if (ack) { tx.packet.makeAcknowledgeFor(received); ++diagnostics_.ack_generated; }
    else if (!tx.packet.makeNegativeAcknowledgeFor(received, *reason))
    { releaseSlot(slot); return; }
    else { ++diagnostics_.nack_generated; }
    tx.transport = findRoute(received.header().source.net_id);
    if (tx.transport == nullptr)
    {
        ++diagnostics_.route_submission_failure;
        releaseSlot(slot);
        return;
    }
    tx.state = ecTxState::queued;
}

void cLunaNet::handleControl(const cPackage& packet, vDeSABTransport& ingress) noexcept
{
    const ecPackageProfile profile = packet.profile();
    if (profile != ecPackageProfile::acknowledge && profile != ecPackageProfile::negative_acknowledge)
    {
        ++diagnostics_.malformed_control;
        ++diagnostics_.profile_rejected;
        ++diagnostics_.packet_rejected;
        report(ecDeSABSeverity::error, ecDeSABError::malformed_control);
        return;
    }
    for (std::size_t index = 0U; index < setup_.tx_pool_capacity; ++index)
    {
        sTxSlot& tx = tx_slots_[index];
        const sPackageHeader& sent = tx.packet.header();
        const sPackageHeader& received = packet.header();
        if (tx.state != ecTxState::waiting_ack ||
            sent.package_id != received.package_id ||
            sent.destination.net_id != received.source.net_id ||
            sent.source.net_id != received.destination.net_id ||
            sent.destination.port != received.source.port ||
            sent.source.port != received.destination.port)
        { continue; }
        if (profile == ecPackageProfile::acknowledge)
        {
            ++diagnostics_.ack_received;
            ++ingress.diagnosticsForOwner().ack;
            if (!tx.control) { recordApplicationDelivery(true); }
            releaseSlot(index);
            return;
        }
        ++diagnostics_.nack_received;
        ++ingress.diagnosticsForOwner().nack;
        const uint8_t raw_reason = packet.payloadData()[0];
        report(ecDeSABSeverity::warning, ecDeSABError::received_nack, raw_reason);
        const bool peer_backpressure =
            raw_reason == static_cast<uint8_t>(ecNackReason::buffer_overflow);
        retryOrFinish(index, peer_backpressure, peer_backpressure);
        return;
    }
    ++diagnostics_.unexpected_response;
    report(ecDeSABSeverity::warning, ecDeSABError::unexpected_response);
}

void cLunaNet::handleNormal(const cPackage& packet) noexcept
{
    vDeSABReceiveService* const service = findService(packet.header().destination.port);
    ecDeSABReceiveResult receive_result = ecDeSABReceiveResult::firewall_rejected;
    if (service != nullptr)
    {
        cDeSABReplyToken token;
        token.network_ = this;
        token.peer_net_id_ = packet.header().source.net_id;
        token.remote_port_ = packet.header().source.port;
        token.local_port_ = packet.header().destination.port;
        token.package_id_ = packet.header().package_id;
        receive_result = service->receive(packet, token);
    }
    if (receive_result == ecDeSABReceiveResult::buffer_overflow)
    {
        ++diagnostics_.service_overflow;
        report(ecDeSABSeverity::warning, ecDeSABError::service_overflow);
    }
    if (!packet.hasFlag(ecPackageFlag::request_ack)) { return; }
    if (receive_result == ecDeSABReceiveResult::accepted)
    { queueControl(packet, nullptr); return; }
    ecNackReason reason = ecNackReason::firewall_rejected;
    if (receive_result == ecDeSABReceiveResult::buffer_overflow)
    {
        reason = ecNackReason::buffer_overflow;
    }
    else if (receive_result == ecDeSABReceiveResult::payload_or_config_incompatible)
    { reason = ecNackReason::payload_or_config_incompatible; }
    queueControl(packet, &reason);
}

void cLunaNet::retryOrFinish(
    std::size_t slot,
    bool retryable,
    bool expected_peer_unavailability) noexcept
{
    sTxSlot& tx = tx_slots_[slot];
    if (retryable && tx.retries < config::max_retries)
    {
        ++tx.retries;
        ++diagnostics_.retry;
        ++tx.transport->diagnosticsForOwner().retry;
        tx.state = ecTxState::queued;
        return;
    }
    if (!tx.control) { recordApplicationDelivery(false); }
    if (!expected_peer_unavailability ||
        setup_.operational_error_policy ==
            ecDeSABOperationalErrorPolicy::report_individual)
    {
        report(ecDeSABSeverity::error, ecDeSABError::delivery_failed,
               tx.packet.header().package_id);
    }
    releaseSlot(slot);
}

void cLunaNet::recordApplicationDelivery(bool acknowledged) noexcept
{
    if (acknowledged)
    {
        ++diagnostics_.application_acknowledged;
        if (diagnostics_.consecutive_application_acknowledged != UINT32_MAX)
        { ++diagnostics_.consecutive_application_acknowledged; }
        diagnostics_.consecutive_application_delivery_failed = 0U;
        return;
    }

    ++diagnostics_.application_delivery_failed;
    if (diagnostics_.consecutive_application_delivery_failed != UINT32_MAX)
    { ++diagnostics_.consecutive_application_delivery_failed; }
    diagnostics_.consecutive_application_acknowledged = 0U;
}

void cLunaNet::report(ecDeSABSeverity severity, ecDeSABError error, uint32_t detail) noexcept
{
    if (setup_.operational_error_policy ==
        ecDeSABOperationalErrorPolicy::aggregate_peer_unavailability)
    {
        const bool expected_unavailability =
            (error == ecDeSABError::tx_pool_exhausted) ||
            ((error == ecDeSABError::received_nack) &&
             (detail == static_cast<uint32_t>(ecNackReason::buffer_overflow)));
        if (expected_unavailability) { return; }
    }
    if (error_sink_ != nullptr)
    {
        error_sink_->reportDeSABError(severity, error, detail);
    }
}

void cLunaNet::onDeSABFrame(
    vDeSABTransport& transport,
    const uint8_t* bytes,
    std::size_t size) noexcept
{
    const ecPackageResult result = rx_working_.deserialize(bytes, size);
    if (result != ecPackageResult::ok)
    {
        ++diagnostics_.packet_rejected;
        if (result == ecPackageResult::crc_error)
        { ++transport.diagnosticsForOwner().crc_error; }
        return;
    }
    ++diagnostics_.packets_received;
    ++transport.diagnosticsForOwner().packets_received;
    const sPackageHeader& header = rx_working_.header();
    if (header.destination.net_id != setup_.local_net_id)
    { ++diagnostics_.packet_rejected; return; }
    const std::size_t peer = findPeer(header.source.net_id);
    if (peer == no_index)
    { ++diagnostics_.unknown_source; ++diagnostics_.packet_rejected; return; }
    if (findRoute(header.source.net_id) != &transport)
    {
        ++diagnostics_.ingress_route_mismatch;
        report(ecDeSABSeverity::warning, ecDeSABError::ingress_route_mismatch,
               header.source.net_id);
    }
    const uint8_t flags = static_cast<uint8_t>(header.flags);
    const uint8_t control_mask = static_cast<uint8_t>(ecPackageFlag::acknowledge) |
                                 static_cast<uint8_t>(ecPackageFlag::negative_acknowledge);
    if ((flags & control_mask) != 0U)
    { handleControl(rx_working_, transport); return; }
    if (rx_working_.profile() != ecPackageProfile::normal)
    {
        ++diagnostics_.packet_rejected;
        ++diagnostics_.profile_rejected;
        report(ecDeSABSeverity::error, ecDeSABError::profile_unsupported);
        return;
    }
    if (!rx_working_.hopCountAccepted())
    {
        ++diagnostics_.packet_rejected;
        ++diagnostics_.hop_limit_rejected;
        report(ecDeSABSeverity::error, ecDeSABError::hop_limit);
        return;
    }
    handleNormal(rx_working_);
}

void cLunaNet::onDeSABTransmitComplete(
    vDeSABTransport& transport,
    const cPackage& packet,
    bool success) noexcept
{
    for (std::size_t index = 0U; index < setup_.tx_pool_capacity; ++index)
    {
        sTxSlot& tx = tx_slots_[index];
        if (tx.state != ecTxState::transmitting || &tx.packet != &packet || tx.transport != &transport)
        { continue; }
        if (!success)
        {
            ++transport.diagnosticsForOwner().physical_tx_failure;
            if (!tx.control) { recordApplicationDelivery(false); }
            report(ecDeSABSeverity::error, ecDeSABError::delivery_failed,
                   tx.packet.header().package_id);
            releaseSlot(index);
            return;
        }
        ++diagnostics_.packets_transmitted;
        ++transport.diagnosticsForOwner().packets_transmitted;
        const bool needs_ack = tx.packet.hasFlag(ecPackageFlag::request_ack);
        if (needs_ack)
        {
            tx.deadline = now_ms_ + config::ack_timeout_ms;
            tx.state = ecTxState::waiting_ack;
        }
        else { releaseSlot(index); }
        return;
    }
}
} // namespace nsDeSAB
