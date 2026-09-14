/*
 * LunaPLC 0.1.1 - cBtt6030.cpp - Iteration 1
 * Created: 2026-08-31
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cBtt6030.hpp"

#include <zephyr/sys/util.h>

namespace nsLunaPLC::nsDevice
{

namespace
{

bool gpioReady(const gpio_dt_spec& spec) noexcept
{
	return (spec.port != nullptr) && gpio_is_ready_dt(&spec);
}

} // namespace

std::size_t cBtt6030::channelIndex(ecBtt6030Channel channel) noexcept
{
	return (channel == ecBtt6030Channel::channel_b) ? 1U : 0U;
}

const gpio_dt_spec& cBtt6030::inputSpec(ecBtt6030Channel channel) const noexcept
{
	return (channel == ecBtt6030Channel::channel_b)
		? this->setup_.input_b
		: this->setup_.input_a;
}

void cBtt6030::forceSafeInactive() noexcept
{
	/* Each write is independent so a partially configured instance still gets
	 * every possible opportunity to reach its safe state. */
	if (gpioReady(this->setup_.input_a))
	{
		(void)gpio_pin_set_dt(&this->setup_.input_a, 0);
	}
	if (gpioReady(this->setup_.input_b))
	{
		(void)gpio_pin_set_dt(&this->setup_.input_b, 0);
	}
	if (gpioReady(this->setup_.diagnostic_enable))
	{
		if (this->setup_.diagnostics_enabled)
		{
			(void)gpio_pin_set_dt(&this->setup_.diagnostic_enable, 0);
		}
		else
		{
			/* A disabled DEN is deliberately not actively driven. The weak
			 * pulldown defines the inactive level while retaining a benign pad
			 * state for this prototype and its external-device power domain. */
			(void)gpio_pin_configure_dt(
				&this->setup_.diagnostic_enable,
				GPIO_INPUT | GPIO_PULL_DOWN);
		}
	}
	this->snapshots_[0].requested_output = ecBtt6030OutputState::disabled;
	this->snapshots_[1].requested_output = ecBtt6030OutputState::disabled;
}

ecBtt6030Result cBtt6030::setup(const sBtt6030Setup& setup) noexcept
{
	if (this->setup_complete_)
	{
		return ecBtt6030Result::configuration_failed;
	}

	this->setup_ = setup;
	this->snapshots_[0] = {};
	this->snapshots_[1] = {};
	this->averages_[0].reset();
	this->averages_[1].reset();

	if ((setup.sense_resistor_ohms == 0U) ||
	    (setup.current_sense_ratio == 0U) ||
	    (setup.overrange_millivolts == 0U) ||
	    (setup.average_window_samples == 0U) ||
	    ((setup.sense_acquisition == ecBtt6030SenseAcquisition::adc_measurement) &&
	     ((setup.sense_adc.resolution == 0U) ||
	      (setup.sense_adc.resolution > 16U))))
	{
		this->forceSafeInactive();
		return ecBtt6030Result::invalid_argument;
	}

	const bool use_adc =
		setup.sense_acquisition == ecBtt6030SenseAcquisition::adc_measurement;
	const gpio_flags_t den_configuration = setup.diagnostics_enabled
		? GPIO_OUTPUT_INACTIVE
		: (GPIO_INPUT | GPIO_PULL_DOWN);
	if (!gpioReady(setup.input_a) || !gpioReady(setup.input_b) ||
	    !gpioReady(setup.diagnostic_enable) ||
	    !gpioReady(setup.diagnostic_select) ||
	    (use_adc && !adc_is_ready_dt(&setup.sense_adc)) ||
	    (!use_adc && !gpioReady(setup.sense_input)))
	{
		this->forceSafeInactive();
		return ecBtt6030Result::device_not_ready;
	}

	/* Configure power control first and explicitly request inactive levels. DEN
	 * remains inactive until the selected IS ownership mode is established. */
	if ((gpio_pin_configure_dt(&this->setup_.input_a, GPIO_OUTPUT_INACTIVE) != 0) ||
	    (gpio_pin_configure_dt(&this->setup_.input_b, GPIO_OUTPUT_INACTIVE) != 0) ||
	    (gpio_pin_configure_dt(
		    &this->setup_.diagnostic_enable, den_configuration) != 0) ||
	    (gpio_pin_configure_dt(&this->setup_.diagnostic_select, GPIO_OUTPUT_INACTIVE) != 0) ||
	    (use_adc
		    ? (adc_channel_setup_dt(&this->setup_.sense_adc) != 0)
		    : (gpio_pin_configure_dt(
			    &this->setup_.sense_input, GPIO_DISCONNECTED) != 0)))
	{
		this->forceSafeInactive();
		return ecBtt6030Result::configuration_failed;
	}

	if (setup.diagnostics_enabled &&
	    (gpio_pin_set_dt(&this->setup_.diagnostic_enable, 1) != 0))
	{
		this->forceSafeInactive();
		return ecBtt6030Result::configuration_failed;
	}

	this->setup_complete_ = true;
	for (sBtt6030Snapshot& channel : this->snapshots_)
	{
		channel.status = setup.diagnostics_enabled
			? ecBtt6030Status::not_measured
			: ecBtt6030Status::diagnostic_disabled;
	}
	return ecBtt6030Result::ok;
}

ecBtt6030Result cBtt6030::setChannel(
	ecBtt6030Channel channel,
	ecBtt6030OutputState state) noexcept
{
	if (!this->setup_complete_)
	{
		return ecBtt6030Result::not_initialized;
	}

	const int logical_state =
		(state == ecBtt6030OutputState::enabled) ? 1 : 0;
	if (gpio_pin_set_dt(&this->inputSpec(channel), logical_state) != 0)
	{
		return ecBtt6030Result::configuration_failed;
	}

	this->snapshots_[this->channelIndex(channel)].requested_output = state;
	return ecBtt6030Result::ok;
}

ecBtt6030Result cBtt6030::disableAll() noexcept
{
	if (!this->setup_complete_)
	{
		this->forceSafeInactive();
		return ecBtt6030Result::not_initialized;
	}

	const int result_a = gpio_pin_set_dt(&this->setup_.input_a, 0);
	const int result_b = gpio_pin_set_dt(&this->setup_.input_b, 0);
	this->snapshots_[0].requested_output = ecBtt6030OutputState::disabled;
	this->snapshots_[1].requested_output = ecBtt6030OutputState::disabled;
	return ((result_a == 0) && (result_b == 0))
		? ecBtt6030Result::ok
		: ecBtt6030Result::configuration_failed;
}

sBtt6030Snapshot cBtt6030::snapshot(ecBtt6030Channel channel) const noexcept
{
	return this->snapshots_[this->channelIndex(channel)];
}

bool cBtt6030::isSetup() const noexcept
{
	return this->setup_complete_;
}

ecBtt6030Result cBtt6030::selectDiagnosticChannel(
	ecBtt6030Channel channel) noexcept
{
	if (!this->setup_complete_)
	{
		return ecBtt6030Result::not_initialized;
	}
	return (gpio_pin_set_dt(
		&this->setup_.diagnostic_select,
		(channel == ecBtt6030Channel::channel_b) ? 1 : 0) == 0)
		? ecBtt6030Result::ok
		: ecBtt6030Result::configuration_failed;
}

void cBtt6030::acceptRawSample(
	ecBtt6030Channel channel,
	uint16_t raw,
	ecBtt6030OutputState measured_output_state) noexcept
{
	const std::size_t index = this->channelIndex(channel);
	sBtt6030Snapshot& snapshot = this->snapshots_[index];
	const nsBtt6030Detail::sEvaluationConfig evaluation_config{
		this->setup_.sense_adc.vref_mv,
		this->setup_.sense_adc.resolution,
		this->setup_.sense_resistor_ohms,
		this->setup_.current_sense_ratio,
		this->setup_.overrange_millivolts,
		this->setup_.low_load_milliamps,
	};
	const nsBtt6030Detail::sEvaluation evaluation =
		nsBtt6030Detail::evaluateSample(
			raw, measured_output_state, evaluation_config);

	snapshot.adc_raw = raw;
	snapshot.measured_output = measured_output_state;
	snapshot.sense_millivolts = evaluation.sense_millivolts;
	snapshot.current_milliamps = evaluation.current_milliamps;
	snapshot.current_valid = evaluation.current_valid;
	snapshot.status = evaluation.status;

	if (this->averages_[index].add(
			evaluation, this->setup_.average_window_samples))
	{
		snapshot.average_current_milliamps =
			this->averages_[index].publishedMilliamps();
		snapshot.average_accepted_samples =
			this->averages_[index].publishedAccepted();
		snapshot.average_rejected_samples =
			this->averages_[index].publishedRejected();
		snapshot.average_valid = this->averages_[index].publishedValid();
	}
}

void cBtt6030::acceptAdcError(ecBtt6030Channel channel) noexcept
{
	const std::size_t index = this->channelIndex(channel);
	sBtt6030Snapshot& snapshot = this->snapshots_[index];
	snapshot.status = ecBtt6030Status::adc_error;
	snapshot.current_valid = false;
	const nsBtt6030Detail::sEvaluation invalid{
		ecBtt6030Status::adc_error, 0U, 0U, false};
	if (this->averages_[index].add(invalid, this->setup_.average_window_samples))
	{
		snapshot.average_current_milliamps = 0U;
		snapshot.average_accepted_samples =
			this->averages_[index].publishedAccepted();
		snapshot.average_rejected_samples =
			this->averages_[index].publishedRejected();
		snapshot.average_valid = false;
	}
}

ecBtt6030Result cBtt6030MeasurementCoordinator::setup(
	cBtt6030* devices,
	std::size_t device_count) noexcept
{
	if (this->setup_complete_ || (devices == nullptr) ||
	    (device_count == 0U) || (device_count > maximum_devices))
	{
		return ecBtt6030Result::invalid_argument;
	}

	const device* const adc = devices[0].setup_.sense_adc.dev;
	uint32_t mask = 0U;
	uint8_t previous_channel = 0U;
	for (std::size_t index = 0U; index < device_count; ++index)
	{
		const adc_dt_spec& spec = devices[index].setup_.sense_adc;
		if (!devices[index].isSetup() ||
		    (devices[index].setup_.sense_acquisition !=
		     ecBtt6030SenseAcquisition::adc_measurement) ||
		    (spec.dev != adc) ||
		    (spec.channel_id >= 32U) ||
		    ((index > 0U) && (spec.channel_id <= previous_channel)) ||
		    ((mask & BIT(spec.channel_id)) != 0U))
		{
			return ecBtt6030Result::invalid_argument;
		}
		mask |= BIT(spec.channel_id);
		previous_channel = spec.channel_id;
	}

	this->devices_ = devices;
	this->device_count_ = device_count;
	this->adc_device_ = adc;
	this->adc_channel_mask_ = mask;
	this->selected_channel_ = ecBtt6030Channel::channel_a;
	this->completed_channel_ = ecBtt6030Channel::channel_a;
	this->measurement_ready_ = false;
	this->completed_adc_ok_ = false;
	this->skip_first_input_for_settling_ = true;
	this->setup_complete_ = true;
	return ecBtt6030Result::ok;
}

ecBtt6030Result cBtt6030MeasurementCoordinator::inputPhase() noexcept
{
	if (!this->setup_complete_)
	{
		return ecBtt6030Result::not_initialized;
	}

	/* setup() selects A and enables DEN. Skipping one complete 10 ms cycle gives
	 * much more than the BTT6030's 150 us maximum diagnostic settling time before
	 * the first sample, independent of how soon the scheduler starts. */
	if (this->skip_first_input_for_settling_)
	{
		this->skip_first_input_for_settling_ = false;
		return ecBtt6030Result::ok;
	}

	adc_sequence sequence{};
	sequence.channels = this->adc_channel_mask_;
	sequence.buffer = this->raw_samples_;
	sequence.buffer_size = this->device_count_ * sizeof(this->raw_samples_[0]);
	sequence.resolution = this->devices_[0].setup_.sense_adc.resolution;
	sequence.oversampling = this->devices_[0].setup_.sense_adc.oversampling;
	sequence.calibrate = false;

	/* Capture the IN state belonging to this conversion before Processing can
	 * issue a new output request. Evaluation in Output must describe the state
	 * that was actually present during sampling, not a later command. */
	for (std::size_t index = 0U; index < this->device_count_; ++index)
	{
		this->measured_output_states_[index] =
			this->devices_[index].snapshots_[
				cBtt6030::channelIndex(this->selected_channel_)].requested_output;
	}

	const int adc_result = adc_read(this->adc_device_, &sequence);
	this->completed_channel_ = this->selected_channel_;
	this->measurement_ready_ = true;
	this->completed_adc_ok_ = (adc_result == 0);
	if (adc_result == 0)
	{
		++this->diagnostics_.completed_sequences;
	}
	else
	{
		++this->diagnostics_.adc_errors;
	}

	const ecBtt6030Channel next_channel =
		(this->selected_channel_ == ecBtt6030Channel::channel_a)
			? ecBtt6030Channel::channel_b
			: ecBtt6030Channel::channel_a;
	bool select_ok = true;
	for (std::size_t index = 0U; index < this->device_count_; ++index)
	{
		if (this->devices_[index].selectDiagnosticChannel(next_channel) !=
		    ecBtt6030Result::ok)
		{
			select_ok = false;
			++this->diagnostics_.gpio_errors;
		}
	}
	if (select_ok)
	{
		this->selected_channel_ = next_channel;
	}
	else
	{
		/* A failed multi-device DSEL update can leave a mixed selection. Restore
		 * the previously known selection best-effort so the following 10 ms
		 * settling interval leads back to one coherent acquisition phase. */
		for (std::size_t index = 0U; index < this->device_count_; ++index)
		{
			if (this->devices_[index].selectDiagnosticChannel(
					this->selected_channel_) != ecBtt6030Result::ok)
			{
				++this->diagnostics_.gpio_errors;
			}
		}
	}

	if (adc_result != 0)
	{
		return ecBtt6030Result::adc_error;
	}
	return select_ok
		? ecBtt6030Result::ok
		: ecBtt6030Result::configuration_failed;
}

void cBtt6030MeasurementCoordinator::outputPhase() noexcept
{
	if (!this->setup_complete_ || !this->measurement_ready_)
	{
		return;
	}

	for (std::size_t index = 0U; index < this->device_count_; ++index)
	{
		if (this->completed_adc_ok_)
		{
			this->devices_[index].acceptRawSample(
				this->completed_channel_, this->raw_samples_[index],
				this->measured_output_states_[index]);
		}
		else
		{
			this->devices_[index].acceptAdcError(this->completed_channel_);
		}
	}
	this->measurement_ready_ = false;
}

const sBtt6030CoordinatorDiagnostics&
cBtt6030MeasurementCoordinator::diagnostics() const noexcept
{
	return this->diagnostics_;
}

} // namespace nsLunaPLC::nsDevice
