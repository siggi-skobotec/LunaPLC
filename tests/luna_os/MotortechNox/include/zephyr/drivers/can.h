// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <zephyr/device.h>
enum can_state { CAN_STATE_ERROR_ACTIVE, CAN_STATE_ERROR_WARNING, CAN_STATE_ERROR_PASSIVE,
                 CAN_STATE_BUS_OFF, CAN_STATE_STOPPED };
struct can_bus_err_cnt { uint8_t tx_err_cnt=0, rx_err_cnt=0; };
struct can_frame { uint32_t id=0; uint8_t dlc=0, flags=0, data[8]{}; };
struct can_filter { uint32_t id, mask; uint8_t flags; };
constexpr uint8_t CAN_FRAME_IDE=1, CAN_FRAME_FDF=2, CAN_FRAME_RTR=4, CAN_FILTER_IDE=1;
constexpr int CAN_MODE_NORMAL=0;
using TxCallback = void (*)(const device*, int, void*);
using RxCallback = void (*)(const device*, can_frame*, void*);
inline unsigned can_dlc_to_bytes(unsigned d) { return d; }
int can_stop(const device*);
int can_start(const device*);
int can_set_mode(const device*, int);
int can_set_bitrate(const device*, unsigned);
int can_add_rx_filter(const device*, RxCallback, void*, const can_filter*);
void can_remove_rx_filter(const device*, int);
int can_send(const device*, const can_frame*, int, TxCallback, void*);
int can_get_state(const device*, can_state*, can_bus_err_cnt*);
uint32_t can_stats_get_ack_errors(const device*);
