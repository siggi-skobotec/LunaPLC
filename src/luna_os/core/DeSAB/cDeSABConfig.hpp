// SPDX-License-Identifier: Apache-2.0
#pragma once

/** Typed access to the one target-local DeSAB configuration authority. */

#include <mcu_parameter.h>

#include <cstddef>
#include <cstdint>

#ifndef LUNA_DESAB_MAX_PAYLOAD
#error "mcu_parameter.h must define LUNA_DESAB_MAX_PAYLOAD"
#endif
#ifndef LUNA_DESAB_HOP_COUNT_LIMIT
#error "mcu_parameter.h must define LUNA_DESAB_HOP_COUNT_LIMIT"
#endif
#ifndef LUNA_DESAB_ACK_TIMEOUT_MS
#error "mcu_parameter.h must define LUNA_DESAB_ACK_TIMEOUT_MS"
#endif
#ifndef LUNA_DESAB_MAX_RETRIES
#error "mcu_parameter.h must define LUNA_DESAB_MAX_RETRIES"
#endif
#ifndef LUNA_DESAB_NETWORK_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_NETWORK_CAPACITY"
#endif
#ifndef LUNA_DESAB_UART_RX_RING_BYTES
#error "mcu_parameter.h must define LUNA_DESAB_UART_RX_RING_BYTES"
#endif
#ifndef LUNA_DESAB_UART_TX_RING_BYTES
#error "mcu_parameter.h must define LUNA_DESAB_UART_TX_RING_BYTES"
#endif
#ifndef LUNA_DESAB_UART_RX_PROCESS_BYTES_PER_TICK
#error "mcu_parameter.h must define LUNA_DESAB_UART_RX_PROCESS_BYTES_PER_TICK"
#endif
#ifndef LUNA_DESAB_UART_TX_PROCESS_BYTES_PER_TICK
#error "mcu_parameter.h must define LUNA_DESAB_UART_TX_PROCESS_BYTES_PER_TICK"
#endif
#ifndef LUNA_DESAB_TRANSPORT_DECODED_FRAME_BYTES
#error "mcu_parameter.h must define LUNA_DESAB_TRANSPORT_DECODED_FRAME_BYTES"
#endif
#ifndef LUNA_DESAB_PEER_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_PEER_CAPACITY"
#endif
#ifndef LUNA_DESAB_ROUTE_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_ROUTE_CAPACITY"
#endif
#ifndef LUNA_DESAB_SERVICE_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_SERVICE_CAPACITY"
#endif
#ifndef LUNA_DESAB_ADDRESS_TOKEN_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_ADDRESS_TOKEN_CAPACITY"
#endif
#ifndef LUNA_DESAB_TRANSPORT_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_TRANSPORT_CAPACITY"
#endif
#ifndef LUNA_DESAB_TX_POOL_CAPACITY
#error "mcu_parameter.h must define LUNA_DESAB_TX_POOL_CAPACITY"
#endif
#ifndef LUNA_DESAB_CONTROL_TX_RESERVE
#error "mcu_parameter.h must define LUNA_DESAB_CONTROL_TX_RESERVE"
#endif

namespace nsDeSAB::config
{
inline constexpr std::size_t max_payload = LUNA_DESAB_MAX_PAYLOAD;
inline constexpr uint8_t hop_count_limit = LUNA_DESAB_HOP_COUNT_LIMIT;
inline constexpr uint32_t ack_timeout_ms = LUNA_DESAB_ACK_TIMEOUT_MS;
inline constexpr uint8_t max_retries = LUNA_DESAB_MAX_RETRIES;
inline constexpr std::size_t network_capacity = LUNA_DESAB_NETWORK_CAPACITY;
inline constexpr std::size_t uart_rx_ring_bytes = LUNA_DESAB_UART_RX_RING_BYTES;
inline constexpr std::size_t uart_tx_ring_bytes = LUNA_DESAB_UART_TX_RING_BYTES;
inline constexpr std::size_t uart_rx_process_bytes_per_tick =
    LUNA_DESAB_UART_RX_PROCESS_BYTES_PER_TICK;
inline constexpr std::size_t uart_tx_process_bytes_per_tick =
    LUNA_DESAB_UART_TX_PROCESS_BYTES_PER_TICK;
inline constexpr std::size_t transport_decoded_frame_bytes =
    LUNA_DESAB_TRANSPORT_DECODED_FRAME_BYTES;
inline constexpr std::size_t peer_capacity = LUNA_DESAB_PEER_CAPACITY;
inline constexpr std::size_t route_capacity = LUNA_DESAB_ROUTE_CAPACITY;
inline constexpr std::size_t service_capacity = LUNA_DESAB_SERVICE_CAPACITY;
inline constexpr std::size_t address_token_capacity = LUNA_DESAB_ADDRESS_TOKEN_CAPACITY;
inline constexpr std::size_t transport_capacity = LUNA_DESAB_TRANSPORT_CAPACITY;
inline constexpr std::size_t tx_pool_capacity = LUNA_DESAB_TX_POOL_CAPACITY;
inline constexpr std::size_t control_tx_reserve = LUNA_DESAB_CONTROL_TX_RESERVE;

static_assert(max_payload == 40U,
              "DeSAB V1 currently requires a 40-byte payload capacity");
static_assert(hop_count_limit > 0U, "The hop-count limit must be nonzero");
static_assert(ack_timeout_ms > 0U && ack_timeout_ms <= 1000U,
              "DeSAB V1 ACK timeout must be in the range 1..1000 ms");
static_assert(network_capacity > 0U, "At least one domain slot is required");
static_assert(uart_rx_ring_bytes >= 2U && uart_tx_ring_bytes >= 2U,
              "UART SPSC rings require at least two storage positions");
static_assert(uart_rx_process_bytes_per_tick > 0U &&
              uart_tx_process_bytes_per_tick > 0U,
              "UART transport processing budgets must be nonzero");
static_assert(transport_decoded_frame_bytes >= 63U,
              "The transport must hold one maximum decoded V1 packet");
static_assert(peer_capacity > 0U && route_capacity >= peer_capacity,
              "Every configured peer requires explicit route capacity");
static_assert(service_capacity > 0U && address_token_capacity > 0U &&
              transport_capacity > 0U, "DeSAB setup tables must be bounded and nonempty");
static_assert(control_tx_reserve > 0U && control_tx_reserve < tx_pool_capacity,
              "The TX pool must retain both application and control capacity");
}
