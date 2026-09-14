/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cBtt6030.hpp
 * Iteration:   1
 * Created:     2026-08-31
 *
 * Description:
 *   Zephyr-backed driver for one BTT6030-2ERA and the single coordinated ADC
 *   measurement process shared by all instances in an application.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#ifndef LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030_HPP_
#define LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030_HPP_

#include <cstddef>
#include <cstdint>

#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>

#include "cBtt6030Evaluation.hpp"
#include "cBtt6030Types.hpp"

namespace nsLunaPLC::nsDevice
{

/**
 * Complete setup description for one physical BTT6030-2ERA.
 *
 * Zephyr owns every referenced device. The driver copies these specifications
 * and retains them non-owningly for its system lifetime. All values are fixed
 * during setup and no runtime allocation or hidden resource creation occurs.
 */
struct sBtt6030Setup
{
	gpio_dt_spec input_a;
	gpio_dt_spec input_b;
	gpio_dt_spec diagnostic_enable;
	gpio_dt_spec diagnostic_select;
	gpio_dt_spec sense_input;
	adc_dt_spec sense_adc;
	ecBtt6030SenseAcquisition sense_acquisition;
	bool diagnostics_enabled;
	uint16_t sense_resistor_ohms;
	uint16_t current_sense_ratio;
	uint16_t overrange_millivolts;
	uint16_t low_load_milliamps;
	uint16_t average_window_samples;
};

class cBtt6030MeasurementCoordinator;

/**
 * One BTT6030-2ERA with two independently commanded high-side outputs.
 *
 * The application owns the instance in fixed storage. The trivial constructor
 * touches no hardware. setup() must be called exactly once during app_setup;
 * it verifies every resource needed by the selected sense-acquisition mode,
 * initializes IN0/IN1 and DEN inactive, and configures DSEL for channel A. In
 * ADC mode it configures the ADC channel before enabling DEN. In external
 * observation mode it first disconnects the MCU IS pad through Zephyr's GPIO
 * API. Diagnostic enable is an independent setup policy: when enabled, DEN is
 * driven active only after the selected sense path is ready; when disabled,
 * DEN is left undriven as a GPIO input with an internal pulldown. Any setup
 * failure leaves both power outputs and diagnostic output disabled as far as
 * the available GPIO devices permit.
 *
 * The class never toggles an output automatically to clear a latched BTT fault.
 * Every IN transition originates in an explicit setChannel() request. Fault
 * recovery/retry policy therefore remains an application responsibility.
 */
class cBtt6030
{
public:
	cBtt6030() = default;

	cBtt6030(const cBtt6030&) = delete;
	cBtt6030& operator=(const cBtt6030&) = delete;

	[[nodiscard]] ecBtt6030Result setup(const sBtt6030Setup& setup) noexcept;

	/** Explicitly set one IN pin. No implicit retry or latch reset is performed. */
	[[nodiscard]] ecBtt6030Result setChannel(
		ecBtt6030Channel channel,
		ecBtt6030OutputState state) noexcept;

	/** Best-effort fail-safe helper that drives both IN pins inactive. */
	[[nodiscard]] ecBtt6030Result disableAll() noexcept;

	/** Return a copy of the last completely processed channel state. */
	[[nodiscard]] sBtt6030Snapshot snapshot(
		ecBtt6030Channel channel) const noexcept;

	[[nodiscard]] bool isSetup() const noexcept;

private:
	friend class cBtt6030MeasurementCoordinator;

	static constexpr std::size_t channel_count_ = 2U;

	[[nodiscard]] static std::size_t channelIndex(ecBtt6030Channel channel) noexcept;
	[[nodiscard]] const gpio_dt_spec& inputSpec(ecBtt6030Channel channel) const noexcept;
	[[nodiscard]] ecBtt6030Result selectDiagnosticChannel(
		ecBtt6030Channel channel) noexcept;
	void acceptRawSample(
		ecBtt6030Channel channel,
		uint16_t raw,
		ecBtt6030OutputState measured_output_state) noexcept;
	void acceptAdcError(ecBtt6030Channel channel) noexcept;
	void forceSafeInactive() noexcept;

	sBtt6030Setup setup_{};
	sBtt6030Snapshot snapshots_[channel_count_]{};
	nsBtt6030Detail::cCurrentAverage averages_[channel_count_]{};
	bool setup_complete_ = false;
};

/** Runtime diagnostics for the one shared measurement process. */
struct sBtt6030CoordinatorDiagnostics
{
	uint32_t completed_sequences = 0U;
	uint32_t adc_errors = 0U;
	uint32_t gpio_errors = 0U;
};

/**
 * Coordinates one synchronous multi-channel ADC sequence for a fixed array of
 * BTT6030 instances.
 *
 * setup() borrows the application-owned contiguous instance array for the
 * entire runtime; it neither owns nor allocates it. All instances must use the
 * same ADC controller and strictly increasing logical ADC channel IDs, matching
 * the NXP SAR driver's ascending result order. The maximum is deliberately
 * bounded at eight devices.
 *
 * inputPhase() synchronously completes ADC writes into raw_samples_ before it
 * returns and then changes every DSEL for the next 10 ms cycle. outputPhase()
 * alone interprets the completed raw buffer. Consequently ADC and Output never
 * access the same buffer concurrently, without timing assumptions or double
 * buffering.
 */
class cBtt6030MeasurementCoordinator
{
public:
	static constexpr std::size_t maximum_devices = 8U;

	cBtt6030MeasurementCoordinator() = default;

	[[nodiscard]] ecBtt6030Result setup(
		cBtt6030* devices,
		std::size_t device_count) noexcept;

	/** Called exactly once in the 100 Hz Luna Input phase. */
	[[nodiscard]] ecBtt6030Result inputPhase() noexcept;

	/** Called exactly once in the matching Luna Output phase. */
	void outputPhase() noexcept;

	[[nodiscard]] const sBtt6030CoordinatorDiagnostics& diagnostics() const noexcept;

private:
	cBtt6030* devices_ = nullptr;
	std::size_t device_count_ = 0U;
	const device* adc_device_ = nullptr;
	uint32_t adc_channel_mask_ = 0U;
	uint16_t raw_samples_[maximum_devices]{};
	ecBtt6030OutputState measured_output_states_[maximum_devices]{};
	ecBtt6030Channel selected_channel_ = ecBtt6030Channel::channel_a;
	ecBtt6030Channel completed_channel_ = ecBtt6030Channel::channel_a;
	bool setup_complete_ = false;
	bool measurement_ready_ = false;
	bool completed_adc_ok_ = false;
	bool skip_first_input_for_settling_ = true;
	sBtt6030CoordinatorDiagnostics diagnostics_{};
};

} // namespace nsLunaPLC::nsDevice

#endif /* LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030_HPP_ */
