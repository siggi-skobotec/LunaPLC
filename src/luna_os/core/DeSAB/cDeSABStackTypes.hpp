// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file cDeSABStackTypes.hpp
 * @brief Shared setup, result and transaction types of the Luna DeSAB stack.
 *
 * The types in this file are intentionally independent from transports and
 * Zephyr. They form the bounded setup contract that can be driven by today's
 * C++ application and by a later Script Interpreter without changing the
 * runtime Stack/Router boundary.
 */

#include <cstddef>
#include <cstdint>


namespace nsDeSAB
{

/** Maximum number of bytes in a domain or peer name, excluding NUL. */
inline constexpr std::size_t desab_name_max_length = 20U;

/** Storage required for one maximum-length bounded name including NUL. */
inline constexpr std::size_t desab_name_storage_size =
    desab_name_max_length + 1U;


/**
 * @brief Structural lifecycle shared by Stack and Router.
 *
 * Only configuring permits structural mutation. ready is reached exclusively
 * by successful finishSetup(). error is terminal for the current object; a
 * partially allocated or invalid setup is never exposed as runtime-ready.
 */
enum class ecDeSABSetupState : uint8_t
{
    uninitialized = 0,
    configuring,
    ready,
    error,
};


/**
 * @brief Precise local results returned by the new Stack/Router foundation.
 *
 * These values are not wire-visible ACK/NACK numbers. In particular,
 * route_not_found and device_busy describe local submission failures, while
 * protocol-level NACK semantics remain a later Router responsibility.
 */
enum class ecDeSABStackResult : uint8_t
{
    ok = 0,
    invalid_argument,
    invalid_state,
    not_ready,
    allocation_failed,
    invalid_capacity,
    setup_locked,
    duplicate_network_name,
    invalid_network_name,
    network_name_too_long,
    unknown_network,
    invalid_default_network,
    duplicate_peer_name,
    duplicate_peer_address,
    invalid_peer_name,
    peer_name_too_long,
    peer_capacity_exceeded,
    token_capacity_exceeded,
    invalid_address,
    duplicate_route,
    unknown_device,
    device_already_attached,
    device_capacity_exceeded,
    route_capacity_exceeded,
    route_not_found,
    incomplete_configuration,
    manager_rejected,
    packet_busy,
    tx_inflight_capacity_exceeded,
    device_busy,
    packet_rejected,
    token_pending,
    token_degraded,
    unsupported_option,
};


/**
 * @brief Stack-wide capacities allocated once during setup.
 *
 * All fields are runtime configuration values but become immutable after
 * startSetup(). They bound every Stack-owned registry and packet resource.
 * The RX capacity counts owned cPackage objects. The TX capacity counts only
 * references/state for Service-owned packages, never payload copies.
 */
struct sDeSABStackSetup
{
    std::size_t network_capacity = 0U;
    std::size_t peer_capacity = 0U;
    std::size_t address_token_capacity = 0U;
    std::size_t rx_package_capacity = 0U;
    std::size_t tx_inflight_capacity = 0U;
};


/**
 * @brief Per-domain immutable structural capacities and local address.
 *
 * The local address belongs to exactly one network domain. Device and route
 * storage is allocated while the owning Stack is configuring and never grows
 * during runtime.
 */
struct sDeSABRouterSetup
{
    uint32_t local_address = 0U;
    std::size_t device_capacity = 0U;
    std::size_t route_capacity = 0U;
};


/**
 * @brief Options used while the Stack completes a Service-owned TX packet.
 *
 * source_port is application protocol identity, not a registered receive-port
 * requirement. ACK submission is represented now so the public boundary does
 * not later become blocking; the initial Router explicitly rejects it until a
 * bounded ACK/retry engine exists.
 */
struct sDeSABStackSendOptions
{
    uint16_t source_port = 0U;
    bool request_ack = false;
};


/**
 * @brief Lifecycle of one Stack-owned TX bookkeeping entry.
 *
 * completed entries retain the outcome for polling until the sender releases
 * the record. The referenced cPackage is never owned or copied by this entry.
 */
enum class ecDeSABTxState : uint8_t
{
    unknown = 0,
    in_flight,
    completed,
};


/**
 * @brief Asynchronous transaction outcome retained by the Stack.
 *
 * Only transmitted and transport_failure are produced by the initial
 * no-ACK implementation. The remaining values establish the documented
 * future result vocabulary without implementing ACK, retry or route repair.
 */
enum class ecDeSABTxResult : uint8_t
{
    none = 0,
    transmitted,
    acknowledged,
    negative_acknowledgement,
    timeout,
    route_lost,
    transport_failure,
};

} // namespace nsDeSAB
