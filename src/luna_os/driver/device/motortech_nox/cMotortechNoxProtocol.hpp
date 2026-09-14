/*
 * LunaPLC 0.1.1 - MOTORTECH 56.03.003 DATA1 evaluation
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef LUNA_OS_DRIVER_DEVICE_MOTORTECH_NOX_CMOTORTECHNOXPROTOCOL_HPP_
#define LUNA_OS_DRIVER_DEVICE_MOTORTECH_NOX_CMOTORTECHNOXPROTOCOL_HPP_

#include <cstddef>
#include <cstdint>

namespace nsLunaPLC::nsDevice::nsMotortechNoxDetail
{

/** Transport-independent result of one complete manufacturer DATA1 payload. */
struct sData1Evaluation
{
	bool malfunction = false;
	bool implausible = false;
	bool values_valid = false;
	float nox_ppm = 0.0F;
	float oxygen_percent = -20.0F;
	uint8_t power_status = 3U;
	uint8_t heater_temperature_status = 3U;
	uint8_t nox_status = 3U;
	uint8_t oxygen_status = 3U;
	uint8_t heater_mode = 3U;
};

/**
 * Decode exactly one eight-byte DATA1 payload.
 *
 * The function performs no allocation and does not retain the borrowed input.
 * A syntactically valid frame may still return values_valid=false during
 * pre-heat. A documented fault or physically implausible scaled value sets
 * malfunction=true and leaves the public sentinel values in the result.
 */
[[nodiscard]] bool evaluateData1(
	const uint8_t* data, std::size_t size, sData1Evaluation& result) noexcept;

} // namespace nsLunaPLC::nsDevice::nsMotortechNoxDetail

#endif /* LUNA_OS_DRIVER_DEVICE_MOTORTECH_NOX_CMOTORTECHNOXPROTOCOL_HPP_ */
