/*
 * LunaPLC 0.1.1 - MOTORTECH 56.03.003 NOx sensor
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cMotortechNox.hpp"
#include "cMotortechNoxProtocol.hpp"
#include "cCanProbePolicy.hpp"

#include <cerrno>
#include <cstring>

namespace nsLunaPLC::nsDevice
{
namespace
{
constexpr uint32_t data1_address_51 = 0x18F00E51U;
constexpr uint32_t data1_address_52 = 0x18F00F52U;
constexpr uint32_t dewpoint_frame_id = 0x18FEDF00U;
K_THREAD_STACK_DEFINE(recovery_stack, 2048);
k_work_q recovery_queue{};
bool recovery_queue_started = false; // setup is single-threaded

bool deadlineReached(uint32_t now_ms, uint32_t deadline_ms) noexcept
{
	return static_cast<int32_t>(now_ms - deadline_ms) >= 0;
}

} // namespace

bool cMotortechNoxSensor::setup(uint8_t port, uint8_t source_address) noexcept
{
	if (this->setup_ || (port < 2U) || (port > 9U) ||
	    ((source_address != 0x51U) && (source_address != 0x52U)))
	{
		return false;
	}
	this->port_ = port;
	this->source_address_ = source_address;
	this->setup_ = true;
	this->invalidateValues();
	return true;
}

void cMotortechNoxSensor::setPowered(bool powered, uint32_t now_ms) noexcept
{
	if (!this->setup_ || (this->powered_ == powered))
	{
		return;
	}
	this->powered_ = powered;
	this->seen_frame_ = false;
	this->protocol_malfunction_ = false;
	this->warmup_timeout_latched_ = false;
	this->dewpoint_released_ = false;
	this->data1_received_ = false;
	this->heater_mode_ = 3U;
	this->power_status_ = 3U;
	this->heater_temperature_status_ = 3U;
	this->nox_status_ = 3U;
	this->oxygen_status_ = 3U;
	this->power_on_ms_ = now_ms;
	this->last_receive_ms_ = now_ms;
	this->invalidateValues();
}

void cMotortechNoxSensor::requestDewPointRelease(bool requested) noexcept
{
	this->dewpoint_requested_ = requested;
	if (!requested)
	{
		this->dewpoint_released_ = false;
	}
}

void cMotortechNoxSensor::setDewPointConditionMet(bool met) noexcept
{
	this->dewpoint_condition_met_ = met;
	if (!met)
	{
		this->dewpoint_released_ = false;
	}
}

void cMotortechNoxSensor::setDewPointReleased(bool released) noexcept
{
	this->dewpoint_released_ = released && this->powered_ &&
		this->dewpoint_requested_ && this->dewpoint_condition_met_ &&
		!this->warmup_timeout_latched_;
}

void cMotortechNoxSensor::markWarmupTimeout() noexcept
{
	this->warmup_timeout_latched_ = true;
	this->dewpoint_released_ = false;
	++this->diagnostics_.warmup_timeouts;
	this->invalidateValues();
}

void cMotortechNoxSensor::process(uint32_t now_ms) noexcept
{
	if (!this->powered_ || !this->seen_frame_)
	{
		return;
	}
	if (deadlineReached(now_ms, this->last_receive_ms_ + presence_timeout_ms))
	{
		this->seen_frame_ = false;
		this->data1_received_ = false;
		this->power_status_ = 3U;
		this->heater_temperature_status_ = 3U;
		this->nox_status_ = 3U;
		this->oxygen_status_ = 3U;
		this->dewpoint_released_ = false;
		this->invalidateValues();
		++this->diagnostics_.presence_timeouts;
	}
}

void cMotortechNoxSensor::invalidateValues() noexcept
{
	this->values_valid_ = false;
	this->nox_ppm_ = invalid_nox_ppm;
	this->oxygen_percent_ = invalid_oxygen_percent;
}

void cMotortechNoxSensor::acceptFrame(
	const can_frame& frame, uint32_t now_ms) noexcept
{
	if (!this->powered_ || ((frame.flags & CAN_FRAME_IDE) == 0U) ||
	    ((frame.flags & (CAN_FRAME_RTR | CAN_FRAME_FDF)) != 0U) ||
	    ((frame.id & 0xFFU) != this->source_address_))
	{
		return;
	}

	this->seen_frame_ = true;
	this->last_receive_ms_ = now_ms;
	const uint32_t expected_data1 = (this->source_address_ == 0x51U)
		? data1_address_51 : data1_address_52;
	if (frame.id != expected_data1)
	{
		return;
	}
	if (can_dlc_to_bytes(frame.dlc) != 8U)
	{
		++this->diagnostics_.malformed_frames;
		this->data1_received_ = false;
		this->protocol_malfunction_ = true;
		this->invalidateValues();
		return;
	}

	nsMotortechNoxDetail::sData1Evaluation evaluation{};
	if (!nsMotortechNoxDetail::evaluateData1(
		frame.data, can_dlc_to_bytes(frame.dlc), evaluation))
	{
		++this->diagnostics_.malformed_frames;
		this->data1_received_ = false;
		this->protocol_malfunction_ = true;
		this->invalidateValues();
		return;
	}
	this->data1_received_ = true;
	this->heater_mode_ = evaluation.heater_mode;
	this->power_status_ = evaluation.power_status;
	this->heater_temperature_status_ = evaluation.heater_temperature_status;
	this->nox_status_ = evaluation.nox_status;
	this->oxygen_status_ = evaluation.oxygen_status;
	this->protocol_malfunction_ = evaluation.malfunction;
	if (evaluation.values_valid)
	{
		this->values_valid_ = true;
		this->nox_ppm_ = evaluation.nox_ppm;
		this->oxygen_percent_ = evaluation.oxygen_percent;
	}
	else
	{
		this->invalidateValues();
		if (evaluation.implausible)
		{
			++this->diagnostics_.implausible_frames;
		}
	}
	++this->diagnostics_.accepted_data1;
}

ecMotortechNoxStatus cMotortechNoxSensor::evaluateStatus() const noexcept
{
	if (!this->powered_ || !this->seen_frame_)
	{
		return ecMotortechNoxStatus::not_present;
	}
	if (this->protocol_malfunction_ || this->warmup_timeout_latched_)
	{
		return ecMotortechNoxStatus::malfunction;
	}
	if (this->values_valid_)
	{
		return ecMotortechNoxStatus::operating;
	}
	if (this->dewpoint_released_)
	{
		return ecMotortechNoxStatus::heating;
	}
	if (this->dewpoint_requested_)
	{
		return ecMotortechNoxStatus::wait_for_drw;
	}
	return ecMotortechNoxStatus::pre_heat;
}

sMotortechNoxSnapshot cMotortechNoxSensor::snapshot() const noexcept
{
	return {
		this->evaluateStatus(), this->powered_, this->seen_frame_,
		this->dewpoint_requested_, this->dewpoint_condition_met_,
		this->dewpoint_released_, this->data1_received_, this->values_valid_,
		this->nox_ppm_, this->oxygen_percent_, this->last_receive_ms_,
		this->power_status_, this->heater_temperature_status_, this->nox_status_,
		this->oxygen_status_, this->heater_mode_};
}

bool cMotortechNoxCanBus::setup(
	const device& can_device,
	cMotortechNoxSensor& address_51,
	cMotortechNoxSensor& address_52, uint16_t probe_offset_ms) noexcept
{
	if (this->setup_ || !device_is_ready(&can_device) ||
	    !address_51.isSetup() || !address_52.isSetup() ||
	    (address_51.sourceAddress() != 0x51U) ||
	    (address_52.sourceAddress() != 0x52U))
	{
		return false;
	}
	this->can_device_ = &can_device;
	if (!recovery_queue_started)
	{
		k_work_queue_start(&recovery_queue, recovery_stack,
			K_THREAD_STACK_SIZEOF(recovery_stack), 10, nullptr);
		recovery_queue_started = true;
	}
	this->recovery_work_.owner = this;
	k_work_init(&this->recovery_work_.work, recoveryWorker);
	this->probe_offset_ms_ = probe_offset_ms;
	this->sensors_[0] = &address_51;
	this->sensors_[1] = &address_52;
	k_msgq_init(&this->receive_queue_, this->queue_storage_.data(),
		sizeof(can_frame), queue_capacity);

	const int stop_result = can_stop(this->can_device_);
	if ((stop_result != 0) && (stop_result != -EALREADY))
	{
		return false;
	}
	if ((can_set_mode(this->can_device_, CAN_MODE_NORMAL) != 0) ||
	    (can_set_bitrate(this->can_device_, bitrate) != 0))
	{
		return false;
	}
	for (std::size_t index = 0U; index < 2U; ++index)
	{
		const can_filter filter{
			.id = this->sensors_[index]->sourceAddress(),
			.mask = 0xFFU,
			.flags = CAN_FILTER_IDE,
		};
		this->filter_ids_[index] = can_add_rx_filter(
			this->can_device_, receiveCallback, this, &filter);
		if (this->filter_ids_[index] < 0)
		{
			for (std::size_t rollback = 0U; rollback < index; ++rollback)
			{
				can_remove_rx_filter(this->can_device_, this->filter_ids_[rollback]);
			}
			return false;
		}
	}
	if (can_start(this->can_device_) != 0)
	{
		for (int filter_id : this->filter_ids_)
		{
			can_remove_rx_filter(this->can_device_, filter_id);
		}
		return false;
	}
	this->next_dewpoint_ms_ = probe_offset_ms;
	this->setup_ = true;
	return true;
}

void cMotortechNoxCanBus::receiveCallback(
	const device*, can_frame* frame, void* user_data) noexcept
{
	auto* self = static_cast<cMotortechNoxCanBus*>(user_data);
	if ((self == nullptr) || (frame == nullptr) ||
	    (k_msgq_put(&self->receive_queue_, frame, K_NO_WAIT) != 0))
	{
		if (self != nullptr)
		{
			atomic_inc(&self->receive_drops_);
		}
		return;
	}
	atomic_inc(&self->received_frames_);
}

void cMotortechNoxCanBus::transmitCallback(
	const device*, int error, void* user_data) noexcept
{
	auto* self = static_cast<cMotortechNoxCanBus*>(user_data);
	if (self == nullptr)
	{
		return;
	}
	if (error == 0)
	{
		atomic_inc(&self->transmitted_drw_frames_);
	}
	else
	{
		atomic_inc(&self->transmit_errors_);
	}
	atomic_set(&self->last_tx_error_, error);
	atomic_clear(&self->tx_pending_);
}

void cMotortechNoxCanBus::recoveryWorker(k_work* work) noexcept
{
	auto* job = reinterpret_cast<sRecoveryWork*>(work); // work is first member
	auto* self = job->owner;
	const bool stopping = atomic_get(&self->recovery_state_) == 1;
	const uint32_t begin = k_cycle_get_32();
	const int result = stopping ? can_stop(self->can_device_) : can_start(self->can_device_);
	const uint32_t elapsed = k_cyc_to_us_floor32(k_cycle_get_32() - begin);
	if (elapsed > static_cast<uint32_t>(atomic_get(&self->recovery_max_us_)))
	{ atomic_set(&self->recovery_max_us_, elapsed); }
	atomic_set(&self->recovery_error_, result);
	// Publish result last; Main may resume normal hardware access afterwards.
	atomic_set(&self->recovery_state_, result == 0 ? (stopping ? 2 : 0) : 4);
}

void cMotortechNoxCanBus::process(uint32_t now_ms) noexcept
{
	if (!this->setup_)
	{
		return;
	}
	this->now_ms_ = now_ms;
	if (this->first_process_)
	{
		this->first_process_ = false;
		this->next_dewpoint_ms_ = now_ms + this->probe_offset_ms_;
	}
	for (std::size_t count = 0U; count < maximum_frames_per_process; ++count)
	{
		can_frame frame{};
		if (k_msgq_get(&this->receive_queue_, &frame, K_NO_WAIT) != 0)
		{
			break;
		}
		for (cMotortechNoxSensor* sensor : this->sensors_)
		{
			if ((frame.id & 0xFFU) == sensor->sourceAddress())
			{
				sensor->acceptFrame(frame, now_ms);
				break;
			}
		}
	}
	for (cMotortechNoxSensor* sensor : this->sensors_)
	{
		sensor->process(now_ms);
	}
	const uint32_t received = static_cast<uint32_t>(atomic_get(&this->received_frames_));
	if (received != this->observed_rx_count_)
	{
		this->observed_rx_count_ = received;
		this->last_rx_activity_ms_ = now_ms;
	}
	const bool active = this->sensors_[0]->snapshot().communication_present ||
		this->sensors_[1]->snapshot().communication_present ||
		(received != 0U && now_ms - this->last_rx_activity_ms_ < sCanProbePolicy::quiet_before_recovery_ms);
	const int recovery = atomic_get(&this->recovery_state_);
	if (active && !this->was_active_) { this->next_dewpoint_ms_ = now_ms; }
	this->was_active_ = active;
	if (recovery == 4)
	{
		if (!this->recovery_error_counted_) { ++this->recovery_errors_; this->recovery_error_counted_ = true; }
		return;
	}
	if (recovery == 1 || recovery == 3) { return; }
	if (recovery == 2)
	{
		if (deadlineReached(now_ms, this->recovery_deadline_ms_))
		{
			atomic_set(&this->recovery_state_, 3);
			const int submitted = k_work_submit_to_queue(&recovery_queue, &this->recovery_work_.work);
			if (submitted < 0)
			{ atomic_set(&this->recovery_error_, submitted); atomic_set(&this->recovery_state_, 4); }
			this->next_dewpoint_ms_ = now_ms + 10U;
		}
		return;
	}
	const bool pending = atomic_get(&this->tx_pending_) != 0;
	const uint32_t age = pending ? now_ms - this->pending_since_ms_ : 0U;
	if (age > this->maximum_pending_ms_) { this->maximum_pending_ms_ = age; }
	can_state state;
	if (can_get_state(this->can_device_, &state, nullptr) != 0) { return; }
	if (sCanProbePolicy::recover(active, pending, age, state == CAN_STATE_BUS_OFF))
	{
		can_bus_err_cnt errors{};
		(void)can_get_state(this->can_device_, &state, &errors);
		this->recovery_tx_counter_ = errors.tx_err_cnt;
		this->recovery_rx_counter_ = errors.rx_err_cnt;
#ifdef CONFIG_CAN_STATS
		this->ack_base_ += can_stats_get_ack_errors(this->can_device_);
#endif
		++this->recovery_count_;
		this->recovery_deadline_ms_ = now_ms + sCanProbePolicy::silent_period_ms + this->probe_offset_ms_;
		atomic_set(&this->recovery_state_, 1);
		const int submitted = k_work_submit_to_queue(&recovery_queue, &this->recovery_work_.work);
		if (submitted < 0)
		{ atomic_set(&this->recovery_error_, submitted); atomic_set(&this->recovery_state_, 4); }
		return;
	}
	if (deadlineReached(now_ms, this->next_dewpoint_ms_))
	{
		this->next_dewpoint_ms_ = now_ms + sCanProbePolicy::period(active);
		this->sendDewPointFrame(now_ms);
	}
}

void cMotortechNoxCanBus::sendDewPointFrame(uint32_t now_ms) noexcept
{
	// All booked buses are probed. Presence and power never gate a neutral probe.
	// Set pending BEFORE submission: completion can interrupt can_send().
	if (!atomic_cas(&this->tx_pending_, 0, 1)) { return; }
	this->pending_since_ms_ = now_ms;
	const auto intake_snapshot = this->sensors_[0]->snapshot();
	const auto outlet_snapshot = this->sensors_[1]->snapshot();
	can_frame frame{};
	frame.id = dewpoint_frame_id;
	frame.dlc = 8U;
	frame.flags = CAN_FRAME_IDE;
	std::memset(frame.data, 0xFF, sizeof(frame.data));
	const uint8_t intake = intake_snapshot.dewpoint_released ? 1U : 0U;
	const uint8_t outlet = outlet_snapshot.dewpoint_released ? 1U : 0U;
	frame.data[7] = static_cast<uint8_t>(0xF0U | intake | (outlet << 2U));
	const int result = can_send(this->can_device_, &frame, K_NO_WAIT, transmitCallback, this);
	if (result != 0)
	{
		atomic_inc(&this->transmit_errors_);
		atomic_set(&this->last_tx_error_, result);
		atomic_clear(&this->tx_pending_);
	}
}

sMotortechNoxCanDiagnostics cMotortechNoxCanBus::diagnostics() const noexcept
{
	sMotortechNoxCanDiagnostics result{
		static_cast<uint32_t>(atomic_get(&this->received_frames_)),
		static_cast<uint32_t>(atomic_get(&this->receive_drops_)),
		static_cast<uint32_t>(atomic_get(&this->transmitted_drw_frames_)),
		static_cast<uint32_t>(atomic_get(&this->transmit_errors_)),
	};
	result.tx_pending = atomic_get(&this->tx_pending_) != 0;
	result.pending_age_ms = result.tx_pending ? this->now_ms_ - this->pending_since_ms_ : 0U;
	result.maximum_pending_ms = this->maximum_pending_ms_;
	result.recovery_state = static_cast<uint8_t>(atomic_get(&this->recovery_state_));
	result.recovery_count = this->recovery_count_;
	result.recovery_errors = this->recovery_errors_;
	result.last_tx_error = atomic_get(&this->last_tx_error_);
	result.recovery_max_us = atomic_get(&this->recovery_max_us_);
	result.last_recovery_error = atomic_get(&this->recovery_error_);
	result.recovery_tx_counter = this->recovery_tx_counter_;
	result.recovery_rx_counter = this->recovery_rx_counter_;
	result.ack_errors = this->ack_base_;
	if (this->setup_ && (this->can_device_ != nullptr) && result.recovery_state == 0)
	{
#ifdef CONFIG_CAN_STATS
		result.ack_errors += can_stats_get_ack_errors(this->can_device_);
#endif
		can_bus_err_cnt counters{};
		if (can_get_state(this->can_device_, &result.state, &counters) == 0)
		{
			result.transmit_error_counter = counters.tx_err_cnt;
			result.receive_error_counter = counters.rx_err_cnt;
		}
	}
	return result;
}

} // namespace nsLunaPLC::nsDevice
