/*
 * LunaPLC 0.1.1 - cBtt6030EvaluationTest.cpp - Iteration 1
 * Created: 2026-08-31
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include <cassert>
#include <cstdint>

#include "luna_os/driver/device/btt6030/cBtt6030Evaluation.hpp"

using namespace nsLunaPLC::nsDevice;
using namespace nsLunaPLC::nsDevice::nsBtt6030Detail;

namespace
{

constexpr sEvaluationConfig board_config{
	2048U,
	15U,
	1500U,
	2240U,
	2000U,
	10U,
};

void testNormalNoXHeaterCurrent()
{
	/* 16079/32767 * 2.048 V is approximately 1.005 V. With 1.5 kohm
	 * and kILIS=2240 this represents approximately 1.5 A load current. */
	const sEvaluation result = evaluateSample(
		16079U, ecBtt6030OutputState::enabled, board_config);
	assert(result.status == ecBtt6030Status::normal_current);
	assert(result.current_valid);
	assert(result.sense_millivolts >= 1003U);
	assert(result.sense_millivolts <= 1006U);
	assert(result.current_milliamps >= 1498U);
	assert(result.current_milliamps <= 1503U);
}

void testConservativeStatusMapping()
{
	const sEvaluation off = evaluateSample(
		8000U, ecBtt6030OutputState::disabled, board_config);
	assert(off.status == ecBtt6030Status::inactive_no_sense);
	assert(!off.current_valid);

	const sEvaluation low = evaluateSample(
		0U, ecBtt6030OutputState::enabled, board_config);
	assert(low.status == ecBtt6030Status::low_or_no_load);
	assert(!low.current_valid);

	const sEvaluation saturated = evaluateSample(
		32767U, ecBtt6030OutputState::enabled, board_config);
	assert(saturated.status == ecBtt6030Status::overrange_or_fault);
	assert(!saturated.current_valid);
}

void testLowCurrentUsesFifteenBitResultCode()
{
	/* 214 result codes are about 13.4 mV and therefore about 20 mA.
	 * Interpreting this same raw result as 12 bit would incorrectly report
	 * roughly eight times the physical input voltage and current. */
	const sEvaluation loaded = evaluateSample(
		214U, ecBtt6030OutputState::enabled, board_config);
	assert(loaded.status == ecBtt6030Status::normal_current);
	assert(loaded.current_valid);
	assert(loaded.sense_millivolts >= 13U);
	assert(loaded.sense_millivolts <= 14U);
	assert(loaded.current_milliamps >= 19U);
	assert(loaded.current_milliamps <= 21U);

	/* Five millivolts of positive zero-current noise remain below the board's
	 * conservative 10 mA validity threshold. */
	const sEvaluation zero_noise = evaluateSample(
		80U, ecBtt6030OutputState::enabled, board_config);
	assert(zero_noise.status == ecBtt6030Status::low_or_no_load);
	assert(!zero_noise.current_valid);
}

void testAverageRejectsIncompleteDiagnosticWindow()
{
	cCurrentAverage average;
	const sEvaluation valid{
		ecBtt6030Status::normal_current, 1000U, 1500U, true};
	for (uint16_t sample = 0U; sample < 49U; ++sample)
	{
		assert(!average.add(valid, 50U));
	}
	assert(average.add(valid, 50U));
	assert(average.publishedValid());
	assert(average.publishedMilliamps() == 1500U);
	assert(average.publishedAccepted() == 50U);
	assert(average.publishedRejected() == 0U);

	const sEvaluation fault{
		ecBtt6030Status::overrange_or_fault, 2048U, 0U, false};
	assert(!average.add(fault, 2U));
	assert(average.add(valid, 2U));
	assert(!average.publishedValid());
	assert(average.publishedMilliamps() == 0U);
	assert(average.publishedAccepted() == 1U);
	assert(average.publishedRejected() == 1U);
}

} // namespace

int main()
{
	testNormalNoXHeaterCurrent();
	testConservativeStatusMapping();
	testLowCurrentUsesFifteenBitResultCode();
	testAverageRejectsIncompleteDiagnosticWindow();
	return 0;
}
