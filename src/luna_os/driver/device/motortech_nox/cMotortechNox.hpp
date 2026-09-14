/*
 * LunaPLC 0.1.1 - MOTORTECH 56.03.003 NOx sensor
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef LUNA_OS_DRIVER_DEVICE_MOTORTECH_NOX_CMOTORTECHNOX_HPP_
#define LUNA_OS_DRIVER_DEVICE_MOTORTECH_NOX_CMOTORTECHNOX_HPP_

#include <array>
#include <cstddef>
#include <cstdint>

#include <zephyr/device.h>
#include <zephyr/drivers/can.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

namespace nsLunaPLC::nsDevice
{

/** Application-relevant state; it never claims an unobservable internal fault. */
enum class ecMotortechNoxStatus : uint8_t
{
	not_present = 0U,
	pre_heat,
	wait_for_drw,
	heating,
	operating,
	malfunction,
};

struct sMotortechNoxSnapshot
{
	ecMotortechNoxStatus status = ecMotortechNoxStatus::not_present;
	bool powered = false;
	bool communication_present = false;
	bool dewpoint_requested = false;
	bool dewpoint_condition_met = false;
	bool dewpoint_released = false;
	bool data1_received = false;
	bool values_valid = false;
	float nox_ppm = 0.0F;
	float oxygen_percent = -20.0F;
	uint32_t last_receive_ms = 0U;
	uint8_t power_status = 3U;
	uint8_t heater_temperature_status = 3U;
	uint8_t nox_status = 3U;
	uint8_t oxygen_status = 3U;
	uint8_t heater_mode = 3U;
};

struct sMotortechNoxDiagnostics
{
	uint32_t accepted_data1 = 0U;
	uint32_t malformed_frames = 0U;
	uint32_t implausible_frames = 0U;
	uint32_t presence_timeouts = 0U;
	uint32_t warmup_timeouts = 0U;
};

struct sMotortechNoxCanDiagnostics
{
	uint32_t received_frames = 0U;
	uint32_t receive_drops = 0U;
	uint32_t transmitted_drw_frames = 0U;
	uint32_t transmit_errors = 0U;
	can_state state = CAN_STATE_STOPPED;
	uint8_t transmit_error_counter = 0U;
	uint8_t receive_error_counter = 0U;
	bool tx_pending = false;
	uint8_t recovery_state = 0U; // running, stop worker, cooldown, start worker, fault
	uint32_t pending_age_ms = 0U;
	uint32_t maximum_pending_ms = 0U;
	uint32_t recovery_count = 0U;
	uint32_t recovery_errors = 0U;
	uint32_t ack_errors = 0U; // lifetime sum preserved across controller restarts
	int32_t last_tx_error = 0;
	uint32_t recovery_max_us = 0U;
	int32_t last_recovery_error = 0;
	uint8_t recovery_tx_counter = 0U;
	uint8_t recovery_rx_counter = 0U;
};

class cMotortechNoxCanBus;

/**
 * One powered MOTORTECH 56.03.003 sensor on one fixed J1939 source address.
 *
 * The App owns the instance for system lifetime. setup() stores no owning
 * pointer and allocates nothing. CAN callbacks never mutate this object;
 * cMotortechNoxCanBus dispatches queued frames from the 100 Hz Main process.
 * Invalid or unavailable values are published as NOx=0 and O2=-20 together
 * with values_valid=false, so consumers cannot mistake sentinels for samples.
 */
class cMotortechNoxSensor final
{
public:
	static constexpr float invalid_nox_ppm = 0.0F;
	static constexpr float invalid_oxygen_percent = -20.0F;
	static constexpr uint32_t presence_timeout_ms = 500U;

	[[nodiscard]] bool setup(uint8_t port, uint8_t source_address) noexcept;
	void setPowered(bool powered, uint32_t now_ms) noexcept;
	void requestDewPointRelease(bool requested) noexcept;
	void setDewPointConditionMet(bool met) noexcept;
	void setDewPointReleased(bool released) noexcept;
	void markWarmupTimeout() noexcept;
	void process(uint32_t now_ms) noexcept;

	[[nodiscard]] sMotortechNoxSnapshot snapshot() const noexcept;
	[[nodiscard]] const sMotortechNoxDiagnostics& diagnostics() const noexcept
	{
		return this->diagnostics_;
	}
	[[nodiscard]] uint8_t sourceAddress() const noexcept { return this->source_address_; }
	[[nodiscard]] bool isSetup() const noexcept { return this->setup_; }

private:
	friend class cMotortechNoxCanBus;
	void acceptFrame(const can_frame& frame, uint32_t now_ms) noexcept;
	void invalidateValues() noexcept;
	[[nodiscard]] ecMotortechNoxStatus evaluateStatus() const noexcept;

	uint8_t port_ = 0U;
	uint8_t source_address_ = 0U;
	bool setup_ = false;
	bool powered_ = false;
	bool seen_frame_ = false;
	bool dewpoint_requested_ = false;
	bool dewpoint_condition_met_ = false;
	bool dewpoint_released_ = false;
	bool data1_received_ = false;
	bool protocol_malfunction_ = false;
	bool warmup_timeout_latched_ = false;
	bool values_valid_ = false;
	uint8_t heater_mode_ = 3U;
	uint8_t power_status_ = 3U;
	uint8_t heater_temperature_status_ = 3U;
	uint8_t nox_status_ = 3U;
	uint8_t oxygen_status_ = 3U;
	uint32_t power_on_ms_ = 0U;
	uint32_t last_receive_ms_ = 0U;
	float nox_ppm_ = invalid_nox_ppm;
	float oxygen_percent_ = invalid_oxygen_percent;
	sMotortechNoxDiagnostics diagnostics_{};
};

/**
 * Bounded two-sensor CAN/J1939 endpoint for one physical board bus.
 *
 * setup() exclusively configures and starts the borrowed Zephyr CAN device at
 * 250 kbit/s. Two extended-ID source filters feed a fixed 16-frame queue from
 * ISR context. process() drains at most eight frames and submits one cyclic
 * dewpoint frame with K_NO_WAIT; it never waits for a mailbox or peer ACK.
 * One atomic pending slot spans submission through TX completion. Silent buses
 * are probed without granting heat permission. Stop/start is serialized on a
 * fixed, priority-10 recovery workqueue, never performed by process() or ISR.
 * Main alone owns sensor state and recovery policy; the worker publishes its
 * result atomically. Instances and borrowed devices must outlive all work.
 * E31B requires the reviewed bounded FlexCAN build adaptation. Recovery errors
 * latch the affected bus unavailable, never select a service-local FATAL.
 */
class cMotortechNoxCanBus final
{
public:
	static constexpr uint32_t bitrate = 250000U;
	static constexpr uint32_t dewpoint_period_ms = 250U;

	[[nodiscard]] bool setup(
		const device& can_device,
		cMotortechNoxSensor& address_51,
		cMotortechNoxSensor& address_52, uint16_t probe_offset_ms = 0U) noexcept;
	void process(uint32_t now_ms) noexcept;
	[[nodiscard]] sMotortechNoxCanDiagnostics diagnostics() const noexcept;
	[[nodiscard]] bool isSetup() const noexcept { return this->setup_; }

private:
	static constexpr std::size_t queue_capacity = 16U;
	static constexpr std::size_t maximum_frames_per_process = 8U;
	static void receiveCallback(
		const device* dev, can_frame* frame, void* user_data) noexcept;
	static void transmitCallback(
		const device* dev, int error, void* user_data) noexcept;
	void sendDewPointFrame(uint32_t now_ms) noexcept;
	static void recoveryWorker(k_work* work) noexcept;
	struct sRecoveryWork { k_work work; cMotortechNoxCanBus* owner; } recovery_work_{};
	// Worker only owns controller during states 1/3. Main never sends then.
	// Failed recovery latches state 4: no unbounded reset loop or service FATAL.
	atomic_t recovery_state_{};
	atomic_t recovery_max_us_{};
	atomic_t recovery_error_{};
	atomic_t tx_pending_{};
	atomic_t last_tx_error_{};
	uint32_t pending_since_ms_ = 0U;
	uint32_t now_ms_ = 0U;
	uint32_t maximum_pending_ms_ = 0U;
	uint32_t recovery_count_ = 0U;
	uint32_t recovery_errors_ = 0U;
	uint32_t ack_base_ = 0U;
	uint32_t recovery_deadline_ms_ = 0U;
	uint32_t last_rx_activity_ms_ = 0U;
	uint32_t observed_rx_count_ = 0U;
	uint16_t probe_offset_ms_ = 0U;
	bool recovery_error_counted_ = false;
	bool first_process_ = true;
	bool was_active_ = false;
	uint8_t recovery_tx_counter_ = 0U;
	uint8_t recovery_rx_counter_ = 0U;

	const device* can_device_ = nullptr;
	cMotortechNoxSensor* sensors_[2]{nullptr, nullptr};
	k_msgq receive_queue_{};
	alignas(4) std::array<char, sizeof(can_frame) * queue_capacity> queue_storage_{};
	int filter_ids_[2]{-1, -1};
	uint32_t next_dewpoint_ms_ = 0U;
	bool setup_ = false;
	atomic_t received_frames_{};
	atomic_t receive_drops_{};
	atomic_t transmitted_drw_frames_{};
	atomic_t transmit_errors_{};
};

} // namespace nsLunaPLC::nsDevice

#endif /* LUNA_OS_DRIVER_DEVICE_MOTORTECH_NOX_CMOTORTECHNOX_HPP_ */
