/*
 * LunaPLC 0.1.1 - cBtt6030Evaluation.cpp - Iteration 1
 * Created: 2026-08-31
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cBtt6030Evaluation.hpp"

#include <limits>

namespace nsLunaPLC::nsDevice::nsBtt6030Detail
{

sEvaluation evaluateSample(
	uint16_t raw,
	ecBtt6030OutputState output_state,
	const sEvaluationConfig& config) noexcept
{
	if ((config.adc_resolution_bits == 0U) ||
	    (config.adc_resolution_bits > 16U) ||
	    (config.adc_reference_millivolts == 0U) ||
	    (config.sense_resistor_ohms == 0U) ||
	    (config.current_sense_ratio == 0U) ||
	    (config.overrange_millivolts == 0U))
	{
		return {ecBtt6030Status::invalid_sample, 0U, 0U, false};
	}

	const uint32_t full_scale =
		(config.adc_resolution_bits == 16U)
			? std::numeric_limits<uint16_t>::max()
			: ((1UL << config.adc_resolution_bits) - 1UL);
	if (raw > full_scale)
	{
		return {ecBtt6030Status::invalid_sample, 0U, 0U, false};
	}

	const uint16_t sense_mv = static_cast<uint16_t>(
		(static_cast<uint64_t>(raw) * config.adc_reference_millivolts +
		 (full_scale / 2U)) /
		full_scale);

	/* A saturated or near-saturated ADC value may be IIS(FAULT), but the same
	 * observation can also be a valid load above the configured measurement
	 * range. Preserve that ambiguity in the published status. */
	if (sense_mv >= config.overrange_millivolts)
	{
		return {ecBtt6030Status::overrange_or_fault, sense_mv, 0U, false};
	}

	/* With the output disabled, this board has no ROL network for OFF-state open
	 * load diagnosis. A low IS value therefore means only that no sense current
	 * was observed; it is not evidence for any particular load condition. */
	if (output_state == ecBtt6030OutputState::disabled)
	{
		return {ecBtt6030Status::inactive_no_sense, sense_mv, 0U, false};
	}

	/* Convert directly from the ADC code. Converting through the rounded integer
	 * millivolt value first would unnecessarily quantize low currents in roughly
	 * kILIS/Rsense mA steps (about 1.5 mA on L260009_V10). */
	const uint64_t current_denominator =
		static_cast<uint64_t>(full_scale) * config.sense_resistor_ohms;
	const uint32_t current_ma = static_cast<uint32_t>(
		(static_cast<uint64_t>(raw) * config.adc_reference_millivolts *
		 config.current_sense_ratio + (current_denominator / 2U)) /
		current_denominator);
	const ecBtt6030Status status =
		(current_ma <= config.low_load_milliamps)
			? ecBtt6030Status::low_or_no_load
			: ecBtt6030Status::normal_current;

	/* A near-zero ON-state indication is shared by underload, open load and
	 * inverse/reduced-current conditions. Preserve the approximate number for
	 * diagnostics, but do not admit that ambiguous sample into a normal-current
	 * average. */
	return {status, sense_mv, current_ma,
		status == ecBtt6030Status::normal_current};
}

void cCurrentAverage::reset() noexcept
{
	this->sum_milliamps_ = 0U;
	this->accepted_ = 0U;
	this->rejected_ = 0U;
	this->observations_ = 0U;
	this->published_milliamps_ = 0U;
	this->published_accepted_ = 0U;
	this->published_rejected_ = 0U;
	this->published_valid_ = false;
}

bool cCurrentAverage::add(
	const sEvaluation& sample,
	uint16_t window_samples) noexcept
{
	if (window_samples == 0U)
	{
		return false;
	}

	++this->observations_;
	if (sample.current_valid)
	{
		this->sum_milliamps_ += sample.current_milliamps;
		++this->accepted_;
	}
	else
	{
		++this->rejected_;
	}

	if (this->observations_ < window_samples)
	{
		return false;
	}

	this->published_accepted_ = this->accepted_;
	this->published_rejected_ = this->rejected_;
	this->published_valid_ =
		(this->accepted_ == window_samples) && (this->rejected_ == 0U);
	this->published_milliamps_ = this->published_valid_
		? static_cast<uint32_t>(this->sum_milliamps_ / this->accepted_)
		: 0U;

	this->sum_milliamps_ = 0U;
	this->accepted_ = 0U;
	this->rejected_ = 0U;
	this->observations_ = 0U;
	return true;
}

uint32_t cCurrentAverage::publishedMilliamps() const noexcept
{
	return this->published_milliamps_;
}

uint16_t cCurrentAverage::publishedAccepted() const noexcept
{
	return this->published_accepted_;
}

uint16_t cCurrentAverage::publishedRejected() const noexcept
{
	return this->published_rejected_;
}

bool cCurrentAverage::publishedValid() const noexcept
{
	return this->published_valid_;
}

} // namespace nsLunaPLC::nsDevice::nsBtt6030Detail
