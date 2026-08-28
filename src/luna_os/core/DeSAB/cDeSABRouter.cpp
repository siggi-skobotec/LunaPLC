// SPDX-License-Identifier: Apache-2.0

/** @file cDeSABRouter.cpp */

#include "cDeSABRouter.hpp"

#include "cDeSABStack.hpp"

#include <new>


namespace nsDeSAB
{

cDeSABRouter::cDeSABRouter(
    const char* const domain_name,
    const sDeSABRouterSetup& setup) noexcept
    : domain_name_(domain_name),
      local_address_(setup.local_address),
      manager_(*this, setup.local_address),
      device_capacity_(setup.device_capacity),
      route_capacity_(setup.route_capacity)
{
    if ((domain_name_ == nullptr) ||
        (local_address_ == defADDRESS_UNASSIGNED) ||
        (local_address_ == defADDRESS_BROADCAST) ||
        (device_capacity_ == 0U) ||
        (route_capacity_ == 0U))
    {
        setup_state_ = ecDeSABSetupState::error;
        initialization_result_ = ecDeSABStackResult::invalid_capacity;
        return;
    }

    /* Allocate the complete immutable-capacity domain structure in setup. */
    devices_ = new (std::nothrow) vDeSABDevice*[device_capacity_]{};
    routes_ = new (std::nothrow) sRouteEntry[route_capacity_]{};

    if ((devices_ == nullptr) || (routes_ == nullptr))
    {
        delete[] devices_;
        delete[] routes_;
        devices_ = nullptr;
        routes_ = nullptr;
        setup_state_ = ecDeSABSetupState::error;
        initialization_result_ = ecDeSABStackResult::allocation_failed;
        return;
    }

    setup_state_ = ecDeSABSetupState::configuring;
    initialization_result_ = ecDeSABStackResult::ok;
}


cDeSABRouter::~cDeSABRouter()
{
    delete[] routes_;
    delete[] devices_;
}


bool cDeSABRouter::containsDevice(
    const vDeSABDevice& device) const noexcept
{
    for (std::size_t index = 0U; index < device_count_; ++index)
    {
        if (devices_[index] == &device)
        {
            return true;
        }
    }

    return false;
}


ecDeSABStackResult cDeSABRouter::attachDevice(
    vDeSABDevice& device) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return ecDeSABStackResult::setup_locked;
    }

    if (containsDevice(device))
    {
        return ecDeSABStackResult::device_already_attached;
    }

    if (device_count_ >= device_capacity_)
    {
        return ecDeSABStackResult::device_capacity_exceeded;
    }

    devices_[device_count_++] = &device;
    return ecDeSABStackResult::ok;
}


vDeSABDevice* cDeSABRouter::findRoute(
    const uint32_t destination_address) const noexcept
{
    for (std::size_t index = 0U; index < route_count_; ++index)
    {
        if (routes_[index].destination_address == destination_address)
        {
            return routes_[index].device;
        }
    }

    return nullptr;
}


bool cDeSABRouter::hasRoute(
    const uint32_t destination_address) const noexcept
{
    return findRoute(destination_address) != nullptr;
}


ecDeSABStackResult cDeSABRouter::addRoute(
    const uint32_t destination_address,
    vDeSABDevice& device) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return ecDeSABStackResult::setup_locked;
    }

    if ((destination_address == defADDRESS_UNASSIGNED) ||
        (destination_address == defADDRESS_BROADCAST))
    {
        return ecDeSABStackResult::invalid_address;
    }

    if (!containsDevice(device))
    {
        return ecDeSABStackResult::unknown_device;
    }

    if (hasRoute(destination_address))
    {
        return ecDeSABStackResult::duplicate_route;
    }

    if (route_count_ >= route_capacity_)
    {
        return ecDeSABStackResult::route_capacity_exceeded;
    }

    routes_[route_count_++] = {destination_address, &device};
    return ecDeSABStackResult::ok;
}


ecDeSABStackResult cDeSABRouter::registerReceiveService(
    const uint16_t port,
    cvDeSABReceiveService& service) noexcept
{
    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return ecDeSABStackResult::setup_locked;
    }

    return (manager_.registerReceiveService(port, service) ==
            ecDeSABManagerResult::ok)
        ? ecDeSABStackResult::ok
        : ecDeSABStackResult::manager_rejected;
}


ecDeSABManagerResult cDeSABRouter::receiveLocalPackage(
    const cPackage& packet) noexcept
{
    if (setup_state_ != ecDeSABSetupState::ready)
    {
        return ecDeSABManagerResult::packet_rejected;
    }

    return manager_.receiveLocalPackage(packet);
}


ecDeSABStackResult cDeSABRouter::finishSetup() noexcept
{
    if (setup_state_ == ecDeSABSetupState::ready)
    {
        return ecDeSABStackResult::setup_locked;
    }

    if (setup_state_ != ecDeSABSetupState::configuring)
    {
        return ecDeSABStackResult::invalid_state;
    }

    if ((device_count_ == 0U) || (route_count_ == 0U))
    {
        return ecDeSABStackResult::incomplete_configuration;
    }

    /* Every route must still reference one attachment owned by this domain. */
    for (std::size_t index = 0U; index < route_count_; ++index)
    {
        if ((routes_[index].device == nullptr) ||
            !containsDevice(*routes_[index].device))
        {
            return ecDeSABStackResult::incomplete_configuration;
        }
    }

    setup_state_ = ecDeSABSetupState::ready;
    return ecDeSABStackResult::ok;
}


ecDeSABStackResult cDeSABRouter::sendPackage(
    cPackage& packet,
    cDeSABTxInFlight& transaction) noexcept
{
    if (setup_state_ != ecDeSABSetupState::ready)
    {
        return ecDeSABStackResult::not_ready;
    }

    vDeSABDevice* const device =
        findRoute(packet.destination().address);

    if (device == nullptr)
    {
        return ecDeSABStackResult::route_not_found;
    }

    transaction.device_ = device;

    const ecDeSABDeviceSubmitResult result =
        device->submit(packet, *this, &transaction);

    switch (result)
    {
        case ecDeSABDeviceSubmitResult::accepted:
            return ecDeSABStackResult::ok;

        case ecDeSABDeviceSubmitResult::busy:
            transaction.device_ = nullptr;
            return ecDeSABStackResult::device_busy;

        case ecDeSABDeviceSubmitResult::rejected:
        default:
            transaction.device_ = nullptr;
            return ecDeSABStackResult::packet_rejected;
    }
}


ecDeSABRouteRequestResult cDeSABRouter::requestRouteResolution(
    const uint32_t destination_address,
    cvDeSABRouterEvents& events) noexcept
{
    (void)destination_address;
    (void)events;
    return ecDeSABRouteRequestResult::rejected;
}


ecDeSABRouterSubmitResult cDeSABRouter::submit(
    cPackage& packet,
    cvDeSABRouterEvents& events,
    const void* const completion_context) noexcept
{
    (void)packet;
    (void)events;
    (void)completion_context;
    return ecDeSABRouterSubmitResult::rejected;
}


void cDeSABRouter::onDeSABDeviceTransmitFinished(
    vDeSABDevice& device,
    cPackage& packet,
    const void* const completion_context,
    const ecDeSABDeviceTransmitOutcome outcome) noexcept
{
    auto* const transaction =
        const_cast<cDeSABTxInFlight*>(
            static_cast<const cDeSABTxInFlight*>(completion_context));

    if ((transaction == nullptr) ||
        (transaction->owner_ == nullptr) ||
        (transaction->router_ != this) ||
        (transaction->device_ != &device) ||
        (transaction->package_ != &packet) ||
        (transaction->state_ != ecDeSABTxState::in_flight))
    {
        return;
    }

    transaction->owner_->onRouterTransmitFinished(*transaction, outcome);
}

} // namespace nsDeSAB
