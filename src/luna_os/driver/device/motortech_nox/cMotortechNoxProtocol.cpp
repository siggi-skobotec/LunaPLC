/*
 * LunaPLC 0.1.1 - MOTORTECH 56.03.003 DATA1 evaluation
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cMotortechNoxProtocol.hpp"

namespace nsLunaPLC::nsDevice::nsMotortechNoxDetail
{
namespace
{
uint16_t readLittleEndian16(const uint8_t* data) noexcept
{
	return static_cast<uint16_t>(data[0]) |
		(static_cast<uint16_t>(data[1]) << 8U);
}
} // namespace

bool evaluateData1(
	const uint8_t* data, std::size_t size, sData1Evaluation& result) noexcept
{
	result = {};
	if ((data == nullptr) || (size != 8U))
	{
		return false;
	}

	result.power_status = data[4] & 0x03U;
	result.heater_temperature_status = (data[4] >> 2U) & 0x03U;
	result.nox_status = (data[4] >> 4U) & 0x03U;
	result.oxygen_status = (data[4] >> 6U) & 0x03U;
	const uint8_t heater_error = data[5] & 0x1FU;
	result.heater_mode = (data[5] >> 5U) & 0x03U;
	const uint8_t nox_error = data[6] & 0x1FU;
	const uint8_t oxygen_error = data[7] & 0x1FU;

	/* Measuring-cell validity may be zero during pre-heat. Status 3 is the
	 * protocol's unavailable/initial value and therefore suppresses a sample but
	 * does not by itself prove a fault. Supply state 0 explicitly says out of
	 * range and state 2 is the generic fault indication; both are malfunctions.
	 * Any documented FMI other than the no-error value is likewise a real fault,
	 * without inventing a more specific diagnosis than DATA1 provides. */
	result.malfunction = (result.power_status == 0U) ||
		(result.power_status == 2U) ||
		(result.heater_temperature_status == 2U) || (result.nox_status == 2U) ||
		(result.oxygen_status == 2U) || (heater_error != 0x1FU) ||
		(nox_error != 0x1FU) || (oxygen_error != 0x1FU);
	const bool ready = (result.power_status == 1U) &&
		(result.heater_temperature_status == 1U) && (result.nox_status == 1U) &&
		(result.oxygen_status == 1U) && !result.malfunction;
	if (!ready)
	{
		return true;
	}

	const float nox = static_cast<float>(readLittleEndian16(&data[0])) * 0.05F - 200.0F;
	const float oxygen =
		static_cast<float>(readLittleEndian16(&data[2])) * 0.000514F - 12.0F;
	if ((nox < -200.0F) || (nox > 3076.75F) ||
	    (oxygen < -12.0F) || (oxygen > 21.0F))
	{
		result.malfunction = true;
		result.implausible = true;
		return true;
	}

	result.values_valid = true;
	result.nox_ppm = nox;
	result.oxygen_percent = oxygen;
	return true;
}

} // namespace nsLunaPLC::nsDevice::nsMotortechNoxDetail
