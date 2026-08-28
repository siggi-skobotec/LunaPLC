// SPDX-License-Identifier: Apache-2.0

/**
 * @file cDeSABStackTest.cpp
 * @brief Standalone host tests for Stack/Router architecture invariants.
 *
 * The repository build files intentionally remain unchanged. This test can be
 * compiled directly with the new Stack/Router sources plus the existing
 * Package/Manager sources. Its include directory supplies only a host CRC shim.
 */

#include "luna_os/core/DeSAB/cDeSABStack.hpp"

#include <cassert>
#include <cstring>


namespace
{

using namespace nsDeSAB;


class cMockDevice final : public vDeSABDevice
{
public:
    cMockDevice(
        const ecDeSABDeviceType type,
        const uint16_t hardware_instance) noexcept
        : vDeSABDevice(type, hardware_instance)
    {
    }

    ecDeSABDeviceSubmitResult submit(
        cPackage& packet,
        vDeSABDeviceEvents& events,
        const void* completion_context) noexcept override
    {
        if (immediate_result != ecDeSABDeviceSubmitResult::accepted)
        {
            return immediate_result;
        }

        assert(pending_packet == nullptr);
        pending_packet = &packet;
        pending_events = &events;
        pending_context = completion_context;
        ++submission_count;
        return ecDeSABDeviceSubmitResult::accepted;
    }

    void complete(const ecDeSABDeviceTransmitOutcome outcome) noexcept
    {
        assert(pending_packet != nullptr);
        assert(pending_events != nullptr);

        cPackage* const packet = pending_packet;
        vDeSABDeviceEvents* const events = pending_events;
        const void* const context = pending_context;

        pending_packet = nullptr;
        pending_events = nullptr;
        pending_context = nullptr;

        events->onDeSABDeviceTransmitFinished(
            *this,
            *packet,
            context,
            outcome);
    }

    ecDeSABDeviceSubmitResult immediate_result =
        ecDeSABDeviceSubmitResult::accepted;

    cPackage* pending_packet = nullptr;
    vDeSABDeviceEvents* pending_events = nullptr;
    const void* pending_context = nullptr;
    std::size_t submission_count = 0U;
};


sDeSABStackSetup stackSetup() noexcept
{
    return {
        3U,  // networks
        6U,  // peers
        8U,  // tokens
        4U,  // shared RX packages
        3U,  // TX in-flight references/state
    };
}


sDeSABRouterSetup routerSetup(const uint32_t local_address) noexcept
{
    return {
        local_address,
        2U,
        3U,
    };
}


void testInvalidCapacityAndIncompleteSetup()
{
    cDeSABStack invalid;
    assert(invalid.startSetup({}) == ecDeSABStackResult::invalid_capacity);
    assert(invalid.setupState() == ecDeSABSetupState::error);

    cDeSABStack incomplete;
    cMockDevice uart7(ecDeSABDeviceType::uart, 7U);

    assert(incomplete.startSetup(stackSetup()) == ecDeSABStackResult::ok);
    assert(incomplete.addNetwork(
        "hauptkreis", routerSetup(0x1000U)) == ecDeSABStackResult::ok);
    assert(incomplete.attachDevice("hauptkreis", uart7) ==
           ecDeSABStackResult::ok);
    assert(incomplete.registerPeer(
        "hauptkreis", "sensor7", 0x2000U) == ecDeSABStackResult::ok);

    /* A peer never acquires an implicit route from the sole attached Device. */
    assert(incomplete.finishSetup() ==
           ecDeSABStackResult::incomplete_configuration);
    assert(incomplete.setupState() == ecDeSABSetupState::configuring);
}


void testNamesDomainsTokensAndRoutes()
{
    cDeSABStack stack;
    cMockDevice uart7(ecDeSABDeviceType::uart, 7U);
    cMockDevice can1(ecDeSABDeviceType::can, 1U);

    assert(stack.startSetup(stackSetup()) == ecDeSABStackResult::ok);
    assert(stack.setupState() == ecDeSABSetupState::configuring);
    assert(stack.rxPackageCapacity() == 4U);
    assert(stack.rxPackagesAvailable() == 4U);

    char network_name[] = "hauptkreis";
    assert(stack.addNetwork(network_name, routerSetup(0x1000U)) ==
           ecDeSABStackResult::ok);
    network_name[0] = 'X';

    /* The first name was copied and automatically became the default. */
    assert(std::strcmp(stack.defaultNetworkName(), "hauptkreis") == 0);
    assert(stack.addNetwork("hauptkreis", routerSetup(0x1100U)) ==
           ecDeSABStackResult::duplicate_network_name);
    assert(stack.addNetwork("bad.name", routerSetup(0x1100U)) ==
           ecDeSABStackResult::invalid_network_name);
    assert(stack.addNetwork("123456789012345678901", routerSetup(0x1100U)) ==
           ecDeSABStackResult::network_name_too_long);

    assert(stack.attachDevice("hauptkreis", uart7) ==
           ecDeSABStackResult::ok);
    assert(stack.attachDevice("hauptkreis", uart7) ==
           ecDeSABStackResult::device_already_attached);

    char peer_name[] = "sensor7";
    assert(stack.registerPeer("hauptkreis", peer_name, 0x2000U) ==
           ecDeSABStackResult::ok);
    peer_name[0] = 'X';

    assert(stack.registerPeer("hauptkreis", "sensor7", 0x2001U) ==
           ecDeSABStackResult::duplicate_peer_name);
    assert(stack.registerPeer("hauptkreis", "sensor.7", 0x2001U) ==
           ecDeSABStackResult::invalid_peer_name);
    assert(stack.registerPeer(
        "hauptkreis", "123456789012345678901", 0x2001U) ==
           ecDeSABStackResult::peer_name_too_long);
    assert(stack.registerPeer(
        "hauptkreis", "12345678901234567890", 0x2002U) ==
           ecDeSABStackResult::ok);
    assert(stack.addRoute("hauptkreis", 0x2002U, uart7) ==
           ecDeSABStackResult::ok);

    const cDeSABStackAddressToken* haupt_token = nullptr;
    assert(stack.getAddressToken("sensor7", 17U, haupt_token) ==
           ecDeSABStackResult::route_not_found);
    assert(haupt_token != nullptr);
    assert(haupt_token->state() == ecDeSABStackAddressTokenState::pending);
    assert(std::strcmp(haupt_token->name(), "sensor7") == 0);

    const cDeSABStackAddressToken* invalid_token = nullptr;
    assert(stack.getAddressToken(
        "hauptkreis", "123456789012345678901", 1U, invalid_token) ==
           ecDeSABStackResult::peer_name_too_long);
    assert(invalid_token == nullptr);

    /* An unattached Device cannot be smuggled into this Router's route table. */
    assert(stack.addRoute("hauptkreis", 0x2000U, can1) ==
           ecDeSABStackResult::unknown_device);
    assert(stack.addRoute("hauptkreis", 0x2000U, uart7) ==
           ecDeSABStackResult::ok);
    assert(stack.addRoute("hauptkreis", 0x2000U, uart7) ==
           ecDeSABStackResult::duplicate_route);
    assert(haupt_token->state() == ecDeSABStackAddressTokenState::ready);

    const cDeSABStackAddressToken* second_port = nullptr;
    assert(stack.getAddressToken(
        "hauptkreis", "sensor7", 18U, second_port) ==
           ecDeSABStackResult::ok);
    assert(second_port != haupt_token);
    /* Both accessors point into the one PeerRecord-owned name buffer. */
    assert(second_port->name() == haupt_token->name());

    assert(stack.addNetwork("service", routerSetup(0x3000U)) ==
           ecDeSABStackResult::ok);
    assert(stack.attachDevice("service", uart7) ==
           ecDeSABStackResult::device_already_attached);
    assert(stack.attachDevice("service", can1) == ecDeSABStackResult::ok);

    /* Equal numeric addresses are valid because domains are isolated. */
    assert(stack.registerPeer("service", "sensor7", 0x2000U) ==
           ecDeSABStackResult::ok);
    assert(stack.addRoute("service", 0x2000U, can1) ==
           ecDeSABStackResult::ok);

    assert(stack.setDefaultNetwork("service") == ecDeSABStackResult::ok);
    assert(std::strcmp(stack.defaultNetworkName(), "service") == 0);

    const cDeSABStackAddressToken* service_token = nullptr;
    assert(stack.getAddressToken("sensor7", 17U, service_token) ==
           ecDeSABStackResult::ok);
    assert(service_token != haupt_token);
    assert(std::strcmp(service_token->domainName(), "service") == 0);

    /* A previously resolved default token remains canonical to hauptkreis. */
    assert(std::strcmp(haupt_token->domainName(), "hauptkreis") == 0);

    const cDeSABStackAddressToken* interned = nullptr;
    assert(stack.getAddressToken(
        "hauptkreis", "sensor7", 17U, interned) ==
           ecDeSABStackResult::ok);
    assert(interned == haupt_token);

    assert(uart7.type() == ecDeSABDeviceType::uart);
    assert(uart7.hardwareInstance() == 7U);

    assert(stack.finishSetup() == ecDeSABStackResult::ok);
    assert(stack.setupState() == ecDeSABSetupState::ready);

    /* Every structural entry point is locked after finalization. */
    assert(stack.setDefaultNetwork("hauptkreis") ==
           ecDeSABStackResult::setup_locked);
    assert(stack.addRoute("service", 0x2001U, can1) ==
           ecDeSABStackResult::setup_locked);
    assert(stack.registerPeer("service", "other", 0x2001U) ==
           ecDeSABStackResult::setup_locked);
    assert(stack.finishSetup() == ecDeSABStackResult::setup_locked);

    cPackage haupt_package;
    const sDeSABStackSendOptions send_options{23U, false};

    assert(stack.sendPackage(haupt_token, haupt_package, send_options) ==
           ecDeSABStackResult::ok);
    assert(uart7.pending_packet == &haupt_package);
    assert(can1.pending_packet == nullptr);
    assert((haupt_package.source() == sEndpoint{0x1000U, 23U}));
    assert((haupt_package.destination() == sEndpoint{0x2000U, 17U}));
    assert(haupt_package.state() == ecPackageState::waiting_for_transmit);
    assert(stack.sendPackage(haupt_token, haupt_package, send_options) ==
           ecDeSABStackResult::packet_busy);
    assert(stack.releaseCompletedTransmission(haupt_package) ==
           ecDeSABStackResult::packet_busy);

    ecDeSABTxState tx_state = ecDeSABTxState::unknown;
    ecDeSABTxResult tx_result = ecDeSABTxResult::none;
    assert(stack.transmissionStatus(
        haupt_package, tx_state, tx_result) == ecDeSABStackResult::ok);
    assert(tx_state == ecDeSABTxState::in_flight);
    assert(tx_result == ecDeSABTxResult::none);

    uart7.complete(ecDeSABDeviceTransmitOutcome::transmitted);
    assert(haupt_package.state() == ecPackageState::free);
    assert(stack.transmissionStatus(
        haupt_package, tx_state, tx_result) == ecDeSABStackResult::ok);
    assert(tx_state == ecDeSABTxState::completed);
    assert(tx_result == ecDeSABTxResult::transmitted);
    assert(stack.releaseCompletedTransmission(haupt_package) ==
           ecDeSABStackResult::ok);

    /* Immediate rejection preserves both ownership and caller header state. */
    cPackage rejected_package;
    rejected_package.set_source({0xAAAAU, 4U});
    rejected_package.set_destination({0xBBBBU, 5U});
    rejected_package.set_flag(ecPackageFlag::system_message);
    rejected_package.set_state(ecPackageState::preparing);
    uart7.immediate_result = ecDeSABDeviceSubmitResult::busy;
    assert(stack.sendPackage(haupt_token, rejected_package, send_options) ==
           ecDeSABStackResult::device_busy);
    assert((rejected_package.source() == sEndpoint{0xAAAAU, 4U}));
    assert((rejected_package.destination() == sEndpoint{0xBBBBU, 5U}));
    assert(rejected_package.has_flag(ecPackageFlag::system_message));
    assert(rejected_package.state() == ecPackageState::preparing);
    uart7.immediate_result = ecDeSABDeviceSubmitResult::accepted;

    /* Domain selection through the Token reaches only service/CAN1. */
    cPackage service_package;
    assert(stack.sendPackage(service_token, service_package, send_options) ==
           ecDeSABStackResult::ok);
    assert(can1.pending_packet == &service_package);
    assert(uart7.pending_packet == nullptr);

    can1.complete(ecDeSABDeviceTransmitOutcome::failed);
    assert(service_token->state() == ecDeSABStackAddressTokenState::degraded);
    assert(stack.transmissionStatus(
        service_package, tx_state, tx_result) == ecDeSABStackResult::ok);
    assert(tx_state == ecDeSABTxState::completed);
    assert(tx_result == ecDeSABTxResult::transport_failure);
    assert(stack.releaseCompletedTransmission(service_package) ==
           ecDeSABStackResult::ok);
    assert(stack.sendPackage(service_token, service_package, send_options) ==
           ecDeSABStackResult::token_degraded);

    /* ACK is explicit and nonblocking, but not falsely implemented yet. */
    cPackage ack_package;
    const sDeSABStackSendOptions ack_options{23U, true};
    assert(stack.sendPackage(haupt_token, ack_package, ack_options) ==
           ecDeSABStackResult::unsupported_option);
    assert(ack_package.state() == ecPackageState::free);
}

} // anonymous namespace


int main()
{
    testInvalidCapacityAndIncompleteSetup();
    testNamesDomainsTokensAndRoutes();
    return 0;
}
