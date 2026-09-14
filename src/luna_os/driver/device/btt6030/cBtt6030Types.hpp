/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cBtt6030Types.hpp
 * Iteration:   1
 * Created:     2026-08-31
 *
 * Description:
 *   Hardware-independent public types for one BTT6030-2ERA dual-channel
 *   high-side switch.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#ifndef LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030TYPES_HPP_
#define LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030TYPES_HPP_

#include <cstdint>

namespace nsLunaPLC::nsDevice
{

/** Physical output channel selected by IN0/IN1 and DSEL. */
enum class ecBtt6030Channel : uint8_t
{
	channel_a = 0U,
	channel_b = 1U,
};

/** Explicit application request for one high-side output. */
enum class ecBtt6030OutputState : uint8_t
{
	disabled = 0U,
	enabled = 1U,
};

/**
 * Setup-time ownership of the physical IS connection.
 *
 * adc_measurement connects/configures the Zephyr ADC channel for coordinated
 * acquisition. external_observation instead configures the MCU pad with
 * GPIO_DISCONNECTED: no digital input buffer, output buffer or internal pull
 * remains enabled. DEN stays active, so IS can still be observed at the board
 * test point. This is a laboratory mitigation, not an overvoltage clamp.
 */
enum class ecBtt6030SenseAcquisition : uint8_t
{
	adc_measurement = 0U,
	external_observation,
};

/** Result returned by setup and hardware-access operations. */
enum class ecBtt6030Result : uint8_t
{
	ok = 0U,
	not_initialized,
	invalid_argument,
	device_not_ready,
	configuration_failed,
	adc_error,
};

/**
 * Conservative interpretation of the multiplexed IS signal.
 *
 * The BTT6030-2ERA does not encode every datasheet operating mode uniquely on
 * IS. In particular, short-to-ground, current limitation and overtemperature
 * can all produce IIS(FAULT), while open load, inverse current and underload
 * can all look like little or no current in ON state. The API therefore reports
 * only distinctions supported by this board's observable signals.
 */
enum class ecBtt6030Status : uint8_t
{
	not_initialized = 0U,
	not_measured,
	diagnostic_disabled,
	inactive_no_sense,
	normal_current,
	low_or_no_load,
	overrange_or_fault,
	adc_error,
	invalid_sample,
};

/**
 * Last measurement and approximately one-second current average for a channel.
 *
 * A current value is valid only when current_valid is true. Saturated/fault IS
 * values are deliberately never converted to load current. average_valid is
 * true only when an entire averaging window contained acceptable proportional
 * sense samples; rejected samples are exposed instead of being hidden.
 */
struct sBtt6030Snapshot
{
	ecBtt6030OutputState requested_output = ecBtt6030OutputState::disabled;
	ecBtt6030OutputState measured_output = ecBtt6030OutputState::disabled;
	ecBtt6030Status status = ecBtt6030Status::not_initialized;
	uint16_t adc_raw = 0U;
	uint16_t sense_millivolts = 0U;
	uint32_t current_milliamps = 0U;
	uint32_t average_current_milliamps = 0U;
	uint16_t average_accepted_samples = 0U;
	uint16_t average_rejected_samples = 0U;
	bool current_valid = false;
	bool average_valid = false;
};

} // namespace nsLunaPLC::nsDevice

#endif /* LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030TYPES_HPP_ */
