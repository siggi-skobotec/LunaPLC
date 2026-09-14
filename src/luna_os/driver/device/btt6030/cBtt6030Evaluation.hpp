/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cBtt6030Evaluation.hpp
 * Iteration:   1
 * Created:     2026-08-31
 *
 * Description:
 *   Pure conversion and averaging helpers shared by the BTT6030 hardware
 *   driver and host tests.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#ifndef LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030EVALUATION_HPP_
#define LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030EVALUATION_HPP_

#include <cstdint>

#include "cBtt6030Types.hpp"

namespace nsLunaPLC::nsDevice::nsBtt6030Detail
{

/** Fixed conversion data independent of Zephyr and the concrete ADC device. */
struct sEvaluationConfig
{
	uint16_t adc_reference_millivolts;
	uint8_t adc_resolution_bits;
	uint16_t sense_resistor_ohms;
	uint16_t current_sense_ratio;
	uint16_t overrange_millivolts;
	uint16_t low_load_milliamps;
};

/** Internal result transferred into the public channel snapshot. */
struct sEvaluation
{
	ecBtt6030Status status;
	uint16_t sense_millivolts;
	uint32_t current_milliamps;
	bool current_valid;
};

/**
 * Convert one ADC sample without claiming fault distinctions unavailable on IS.
 * Invalid configuration or a raw value outside the declared ADC resolution is
 * reported as invalid_sample and never used as current.
 */
[[nodiscard]] sEvaluation evaluateSample(
	uint16_t raw,
	ecBtt6030OutputState output_state,
	const sEvaluationConfig& config) noexcept;

/**
 * Bounded window accumulator used independently by each physical output.
 * A published average is valid only if every sample in the completed window
 * was a valid proportional-current sample.
 */
class cCurrentAverage
{
public:
	void reset() noexcept;

	/**
	 * Add one scheduled observation. Returns true when this call closes the
	 * configured window and published values have been updated.
	 */
	[[nodiscard]] bool add(
		const sEvaluation& sample,
		uint16_t window_samples) noexcept;

	[[nodiscard]] uint32_t publishedMilliamps() const noexcept;
	[[nodiscard]] uint16_t publishedAccepted() const noexcept;
	[[nodiscard]] uint16_t publishedRejected() const noexcept;
	[[nodiscard]] bool publishedValid() const noexcept;

private:
	uint64_t sum_milliamps_ = 0U;
	uint16_t accepted_ = 0U;
	uint16_t rejected_ = 0U;
	uint16_t observations_ = 0U;
	uint32_t published_milliamps_ = 0U;
	uint16_t published_accepted_ = 0U;
	uint16_t published_rejected_ = 0U;
	bool published_valid_ = false;
};

} // namespace nsLunaPLC::nsDevice::nsBtt6030Detail

#endif /* LUNA_OS_DRIVER_DEVICE_BTT6030_CBTT6030EVALUATION_HPP_ */
