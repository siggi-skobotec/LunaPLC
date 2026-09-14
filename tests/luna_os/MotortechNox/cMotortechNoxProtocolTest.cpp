/*
 * LunaPLC 0.1.1 - MOTORTECH 56.03.003 protocol tests
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>

#include "luna_os/driver/device/motortech_nox/cMotortechNoxProtocol.hpp"

using namespace nsLunaPLC::nsDevice::nsMotortechNoxDetail;

namespace
{
void testOperatingValues()
{
	/* Raw NOx 4000 is 0 ppm. Raw O2 64008 is approximately 20.9 %. */
	const std::array<uint8_t, 8> payload{
		0xA0U, 0x0FU, 0x08U, 0xFAU, 0x55U, 0x7FU, 0x1FU, 0x1FU};
	sData1Evaluation result{};
	assert(evaluateData1(payload.data(), payload.size(), result));
	assert(!result.malfunction);
	assert(result.values_valid);
	assert(result.power_status == 1U);
	assert(result.heater_temperature_status == 1U);
	assert(result.nox_status == 1U);
	assert(result.oxygen_status == 1U);
	assert(std::fabs(result.nox_ppm) < 0.01F);
	assert(std::fabs(result.oxygen_percent - 20.9F) < 0.02F);
}

void testPreHeatIsUnavailableButNotFaulted()
{
	const std::array<uint8_t, 8> payload{
		0U, 0U, 0U, 0U, 0x01U, 0x7FU, 0x1FU, 0x1FU};
	sData1Evaluation result{};
	assert(evaluateData1(payload.data(), payload.size(), result));
	assert(!result.malfunction);
	assert(!result.values_valid);
	assert(result.power_status == 1U);
	assert(result.heater_temperature_status == 0U);
	assert(result.nox_status == 0U);
	assert(result.oxygen_status == 0U);
	assert(result.nox_ppm == 0.0F);
	assert(result.oxygen_percent == -20.0F);
}

void testSupplyFaultAndImplausibleOxygen()
{
	std::array<uint8_t, 8> payload{
		0U, 0U, 0U, 0U, 0x56U, 0x7FU, 0x1FU, 0x1FU};
	sData1Evaluation result{};
	assert(evaluateData1(payload.data(), payload.size(), result));
	assert(result.malfunction);
	assert(!result.implausible);
	assert(!result.values_valid);

	payload = {0U, 0U, 0xFFU, 0xFFU, 0x55U, 0x7FU, 0x1FU, 0x1FU};
	assert(evaluateData1(payload.data(), payload.size(), result));
	assert(result.malfunction);
	assert(result.implausible);
	assert(!result.values_valid);
}

void testUnavailableInitialStateIsNotAClaimedFault()
{
	const std::array<uint8_t, 8> payload{
		0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0x7FU, 0x1FU, 0x1FU};
	sData1Evaluation result{};
	assert(evaluateData1(payload.data(), payload.size(), result));
	assert(result.power_status == 3U);
	assert(result.heater_temperature_status == 3U);
	assert(result.nox_status == 3U);
	assert(result.oxygen_status == 3U);
	assert(!result.malfunction);
	assert(!result.values_valid);
	assert(result.nox_ppm == 0.0F);
	assert(result.oxygen_percent == -20.0F);
}

void testMalformedInput()
{
	sData1Evaluation result{};
	assert(!evaluateData1(nullptr, 8U, result));
	const uint8_t byte = 0U;
	assert(!evaluateData1(&byte, 1U, result));
}
} // namespace

int main()
{
	testOperatingValues();
	testPreHeatIsUnavailableButNotFaulted();
	testSupplyFaultAndImplausibleOxygen();
	testUnavailableInitialStateIsNotAClaimedFault();
	testMalformedInput();
	return 0;
}
