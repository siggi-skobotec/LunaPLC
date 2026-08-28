/**
 * @file cDeSABManager.cpp
 * @brief Implementation of the Luna-facing DeSAB manager API.
 */

#include "cDeSABManager.hpp"


namespace nsDeSAB
{

/* Bind the manager to its non-owned router and initial commissioning state. */
cDeSABManager::cDeSABManager(
    cvDeSABRouter& router,
    const uint32_t local_address) noexcept
    : router_(router),
      local_address_(local_address)
{
}


/* -------------------------------------------------------------------------- */
/*                         Receive-service registry                           */
/* -------------------------------------------------------------------------- */

ecDeSABManagerResult cDeSABManager::registerReceiveService(
    const uint16_t port,
    cvDeSABReceiveService& service) noexcept
{
    if (service.manager_ != nullptr)
    {
        return ecDeSABManagerResult::service_already_registered;
    }

    if (findService(port) != nullptr)
    {
        return ecDeSABManagerResult::port_already_registered;
    }

    /* Insert at the head; dispatch semantics do not depend on list order. */
    service.manager_ = this;
    service.registered_port_ = port;
    service.receive_enabled_ = true;
    service.next_service_ = first_service_;
    first_service_ = &service;

    return ecDeSABManagerResult::ok;
}


/* -------------------------------------------------------------------------- */
/*                            Local RX dispatch                               */
/* -------------------------------------------------------------------------- */

ecDeSABManagerResult cDeSABManager::receiveLocalPackage(
    const cPackage& incoming) noexcept
{
    cvDeSABReceiveService* const service =
        findService(incoming.destination().port);

    if ((service == nullptr) || !service->receive_enabled_)
    {
        return ecDeSABManagerResult::firewall_rejected;
    }

    cPackage* const receive_buffer =
        service->tryReserveReceiveBuffer();

    if (receive_buffer == nullptr)
    {
        return ecDeSABManagerResult::buffer_overflow;
    }

    /*
     * Complete the ownership boundary before recalling the service: from this
     * point onward, deferred processing refers only to service-owned storage.
     */
    receive_buffer->copy_from(incoming);
    receive_buffer->set_state(ecPackageState::waiting_for_processing);

    service->onDeSABReceiveRecall(*receive_buffer);

    return ecDeSABManagerResult::ok;
}


/* -------------------------------------------------------------------------- */
/*                     Address-token creation/resolution                      */
/* -------------------------------------------------------------------------- */

ecDeSABManagerResult cDeSABManager::getAddressToken(
    const sEndpoint& destination,
    const cDeSABAddressToken*& token) noexcept
{
    token = nullptr;

    if (destination.is_unassigned())
    {
        return ecDeSABManagerResult::invalid_destination;
    }

    cDeSABAddressToken* existing = findToken(destination);

    if (existing != nullptr)
    {
        /* Preserve pointer identity by reusing the original endpoint token. */
        token = existing;

        switch (existing->state_)
        {
            case ecDeSABAddressTokenState::ready:
                return ecDeSABManagerResult::ok;

            case ecDeSABAddressTokenState::degraded:
                return ecDeSABManagerResult::token_degraded;

            case ecDeSABAddressTokenState::pending:
                break;
        }

        if (router_.hasRoute(existing->destination_.address))
        {
            existing->state_ = ecDeSABAddressTokenState::ready;
            return ecDeSABManagerResult::ok;
        }

        /* Rejoin an existing bounded discovery operation for this address. */
        const ecDeSABRouteRequestResult request_result =
            router_.requestRouteResolution(
                existing->destination_.address,
                *this);

        return (request_result == ecDeSABRouteRequestResult::rejected)
            ? ecDeSABManagerResult::route_request_rejected
            : ecDeSABManagerResult::token_pending;
    }

    if (token_count_ >= tokens_.size())
    {
        return ecDeSABManagerResult::token_capacity_exhausted;
    }

    cDeSABAddressToken& created = tokens_[token_count_];
    ++token_count_;

    /* A known route makes the new token immediately usable. */
    if (router_.hasRoute(destination.address))
    {
        created.initialize(
            destination,
            ecDeSABAddressTokenState::ready);
        token = &created;
        return ecDeSABManagerResult::ok;
    }

    created.initialize(
        destination,
        ecDeSABAddressTokenState::pending);
    token = &created;

    /* Discovery starts at token creation, never as a deferred first-send step. */
    const ecDeSABRouteRequestResult request_result =
        router_.requestRouteResolution(
            destination.address,
            *this);

    return (request_result == ecDeSABRouteRequestResult::rejected)
        ? ecDeSABManagerResult::route_request_rejected
        : ecDeSABManagerResult::token_pending;
}


/* -------------------------------------------------------------------------- */
/*                                TX handoff                                  */
/* -------------------------------------------------------------------------- */

ecDeSABManagerResult cDeSABManager::send(
    const uint16_t source_port,
    const cDeSABAddressToken* const destination_token,
    cPackage& packet,
    const sDeSABSendOptions& options) noexcept
{
    cDeSABAddressToken* const token = findToken(destination_token);

    if (token == nullptr)
    {
        return ecDeSABManagerResult::invalid_argument;
    }

    if (token->state_ == ecDeSABAddressTokenState::pending)
    {
        return ecDeSABManagerResult::token_pending;
    }

    if (token->state_ == ecDeSABAddressTokenState::degraded)
    {
        return ecDeSABManagerResult::token_degraded;
    }

    if (local_address_ == defADDRESS_UNASSIGNED)
    {
        return ecDeSABManagerResult::local_address_unassigned;
    }

    if (!router_.hasRoute(token->destination_.address))
    {
        token->state_ = ecDeSABAddressTokenState::degraded;
        return ecDeSABManagerResult::route_unavailable;
    }

    if ((packet.state() != ecPackageState::free) &&
        (packet.state() != ecPackageState::preparing))
    {
        return ecDeSABManagerResult::packet_busy;
    }

    /*
     * Header completion is transactional. Save every field changed below so an
     * immediate router rejection can return the packet exactly as supplied.
     */
    const sEndpoint previous_source = packet.source();
    const sEndpoint previous_destination = packet.destination();
    const ecPackageFlag previous_flags = packet.flags();
    const uint8_t previous_hop_count = packet.hop_count();
    const ecPackageState previous_state = packet.state();

    packet.set_source({local_address_, source_port});
    packet.set_destination(token->destination_);
    packet.set_hop_count(0U);

    /* Application packets cannot retain stale ACK/NACK response semantics. */
    packet.clear_flag(ecPackageFlag::acknowledge);
    packet.clear_flag(ecPackageFlag::negative_acknowledge);

    if (token->destination_.is_broadcast())
    {
        packet.set_flag(ecPackageFlag::broadcast);
    }
    else
    {
        packet.clear_flag(ecPackageFlag::broadcast);
    }

    if (options.request_ack)
    {
        packet.set_flag(ecPackageFlag::request_ack);
    }
    else
    {
        packet.clear_flag(ecPackageFlag::request_ack);
    }

    packet.set_state(ecPackageState::waiting_for_transmit);

    /* The stable token pointer is an opaque completion cookie for the router. */
    const ecDeSABRouterSubmitResult submit_result =
        router_.submit(packet, *this, token);

    if (submit_result == ecDeSABRouterSubmitResult::accepted)
    {
        return ecDeSABManagerResult::ok;
    }

    /* No loan was accepted: restore caller-visible packet metadata and state. */
    packet.set_source(previous_source);
    packet.set_destination(previous_destination);
    packet.set_flags(previous_flags);
    packet.set_hop_count(previous_hop_count);
    packet.set_state(previous_state);

    switch (submit_result)
    {
        case ecDeSABRouterSubmitResult::busy:
            return ecDeSABManagerResult::router_busy;

        case ecDeSABRouterSubmitResult::route_unavailable:
            token->state_ = ecDeSABAddressTokenState::degraded;
            return ecDeSABManagerResult::route_unavailable;

        case ecDeSABRouterSubmitResult::rejected:
            return ecDeSABManagerResult::packet_rejected;

        case ecDeSABRouterSubmitResult::accepted:
            break;
    }

    return ecDeSABManagerResult::packet_rejected;
}


/* -------------------------------------------------------------------------- */
/*                        Bounded registry lookups                            */
/* -------------------------------------------------------------------------- */

cvDeSABReceiveService* cDeSABManager::findService(
    const uint16_t port) noexcept
{
    cvDeSABReceiveService* service = first_service_;

    while (service != nullptr)
    {
        if (service->registered_port_ == port)
        {
            return service;
        }

        service = service->next_service_;
    }

    return nullptr;
}


/* Validate opaque pointer identity without dereferencing caller memory. */
cDeSABAddressToken* cDeSABManager::findToken(
    const cDeSABAddressToken* const token) noexcept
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


/* Match complete endpoints so ports on the same node retain distinct tokens. */
cDeSABAddressToken* cDeSABManager::findToken(
    const sEndpoint& destination) noexcept
{
    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        if (tokens_[index].destination_ == destination)
        {
            return &tokens_[index];
        }
    }

    return nullptr;
}


/* -------------------------------------------------------------------------- */
/*                        Asynchronous router events                          */
/* -------------------------------------------------------------------------- */

void cDeSABManager::onDeSABRouteResolved(
    const uint32_t destination_address) noexcept
{
    if (!router_.hasRoute(destination_address))
    {
        return;
    }

    /* One resolved node route may release pending tokens for several ports. */
    for (std::size_t index = 0U; index < token_count_; ++index)
    {
        cDeSABAddressToken& token = tokens_[index];

        if ((token.state_ == ecDeSABAddressTokenState::pending) &&
            (token.destination_.address == destination_address))
        {
            token.state_ = ecDeSABAddressTokenState::ready;
        }
    }
}


void cDeSABManager::onDeSABTransmitFinished(
    cPackage& packet,
    const void* const completion_context,
    const ecDeSABTransmitOutcome outcome) noexcept
{
    const auto* const context_token =
        static_cast<const cDeSABAddressToken*>(completion_context);

    cDeSABAddressToken* const token = findToken(context_token);

    if ((token != nullptr) &&
        (outcome == ecDeSABTransmitOutcome::final_failure))
    {
        token->state_ = ecDeSABAddressTokenState::degraded;
    }

    /* End the exclusive router loan without destroying reusable packet data. */
    packet.set_state(ecPackageState::free);
}

} // namespace nsDeSAB
