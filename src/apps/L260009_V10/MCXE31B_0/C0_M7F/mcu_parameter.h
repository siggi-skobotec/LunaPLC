/*
 * mcu_parameter.h
 *
 *  Created on: 23.06.2026
 *      Author: skoda
 */

#ifndef APPS_L260009_V10_MCXE31B_C0_M7F_MCU_PARAMETER_H_
#define APPS_L260009_V10_MCXE31B_C0_M7F_MCU_PARAMETER_H_

/**
 * Für den ADC-Converter, wie viele Listen für ADC-Converter angelegt werden müsse.
 * Der MCX A156 hat zwei unterschiedliche ADC-Converter.
 */
#define ADC_CONTROLLER_COUNT 3

/* Human-facing firmware revision printed in the local diagnostic banner. */
#define LUNA_FIRMWARE_VERSION "012-dewpoint-eeprom"

/*
 * Temporary laboratory characterization mode for the current prototype.
 *
 * The firmware performs no ADC conversion and configures the four MCU pads
 * wired to IS as GPIO_DISCONNECTED (input/output/pulls all disabled). DEN is
 * also disabled for every assembled BTT and configured as an undriven input
 * with its internal pulldown active. This reduces intentional loading of a
 * potentially unsafe IS fault voltage but cannot replace the missing
 * board-level clamp.
 *
 * The normal NOx release condition is the fresh thermocouple measurement
 * below. A port-specific dewpoint override can be enabled and disabled at
	 * runtime from that port's Monitor service; it is deliberately never enabled by a
 * build-time default. The shared warm-up/token algorithm remains mandatory.
 */
#define LUNA_BTT6030_ADC_MEASUREMENT_ENABLED 0
#define LUNA_BTT6030_DIAGNOSTICS_ENABLED 0

/* Global dewpoint gate now belongs to cDewpointSettings (M24C01, default 140 C).
 * Generic NOx drivers still receive only the resulting permission. */

/*
 * This unattended target deliberately overrides LunaOS's recommended
 * permanent-halt FATAL default. The central FATAL policy shall enter fail-safe,
 * retain/emit bounded best-effort diagnostics for up to this interval and then
 * request a controlled restart. Watchdog and brownout handling remain
 * independent fallback layers.
 */
#define LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART 1
#define LUNA_FATAL_RECOVERY_COOLDOWN_MS 3000U

/*
 * Dedicated LPUART0 diagnostics; unrelated to the LPUART8 DeSAB transport.
 * The RX ring absorbs bounded host bursts while the 8 KiB TX ring holds
 * monitor frames and concurrent bounded Zephyr diagnostic chunks. Both are
 * allocated once during setup and remain bounded.
 */
#define LUNA_DEBUG_UART_RX_RING_BYTES 1024U
#define LUNA_DEBUG_UART_TX_RING_BYTES 8192U

/*
 * Independent receive-only legacy L260007 thermocouple links on ports 2..9.
 * One immutable V6 telegram is 72 wire bytes. A 256-byte RX ring tolerates a
 * complete burst plus scheduler/IRQ latency without coupling these status
 * streams to DeSAB. TX exists only because cUART is bidirectional; the board
 * transceivers remain forced into receive mode and application code never uses
 * these small TX rings.
 */
#define LUNA_THERMOCOUPLE_UART_RX_RING_BYTES 256U
#define LUNA_THERMOCOUPLE_UART_TX_RING_BYTES 16U

/* Longer than the FATAL cooldown, so controlled recovery gets first chance. */
#define LUNA_WATCHDOG_TIMEOUT_MS 6000U

#define LUNA_DESAB_MAX_PAYLOAD 40U
#define LUNA_DESAB_HOP_COUNT_LIMIT 8U
#define LUNA_DESAB_ACK_TIMEOUT_MS 500U
#define LUNA_DESAB_MAX_RETRIES 2U
/*
 * The Verdin M4 starts substantially later than the E31B.  Missing ACKs during
 * that interval are summarized by the application instead of emitted once per
 * replaceable status record.  Ten final failures assert M4 OFFLINE and the
 * ERROR LED; five consecutive acknowledged records restore M4 ONLINE.
 */
#define LUNA_M4_OFFLINE_DELIVERY_FAILURES 10U
#define LUNA_M4_ONLINE_ACKNOWLEDGEMENTS 5U
#define LUNA_DESAB_NETWORK_CAPACITY 1U
#define LUNA_DESAB_UART_RX_RING_BYTES 128U
#define LUNA_DESAB_UART_TX_RING_BYTES 128U
/* 16 B/ms exceeds the 11.52 B/ms wire maximum at 115200 baud while bounding
 * parser/serializer work in the 1-kHz FastRun callback. */
#define LUNA_DESAB_UART_RX_PROCESS_BYTES_PER_TICK 16U
#define LUNA_DESAB_UART_TX_PROCESS_BYTES_PER_TICK 16U
#define LUNA_DESAB_TRANSPORT_DECODED_FRAME_BYTES 80U
#define LUNA_DESAB_PEER_CAPACITY 4U
#define LUNA_DESAB_ROUTE_CAPACITY 4U
#define LUNA_DESAB_SERVICE_CAPACITY 8U
#define LUNA_DESAB_ADDRESS_TOKEN_CAPACITY 8U
#define LUNA_DESAB_TRANSPORT_CAPACITY 1U
#define LUNA_DESAB_TX_POOL_CAPACITY 8U
#define LUNA_DESAB_CONTROL_TX_RESERVE 2U

#include "config/luna_project_ids.hpp"
#define LUNA_DESAB_LOCAL_NET_ID nsLunaProjectIdentity::l260009_e31b
#define LUNA_DESAB_PEER_NET_ID nsLunaProjectIdentity::l260009_controller



#endif /* APPS_L260009_V10_MCXE31B_C0_M7F_MCU_PARAMETER_H_ */
