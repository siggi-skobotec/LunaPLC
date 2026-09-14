/*
 * LunaPLC 0.1.1 - legacy L260007 thermocouple receiver
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cL260007ThermocoupleReceiver.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace nsLunaPLC::nsDevice
{

constexpr char cL260007ThermocoupleReceiver::prefix_[];

namespace
{

constexpr std::size_t xt_offset = 0U;
constexpr std::size_t xa_tag_offset = 16U;
constexpr std::size_t xa_value_offset = 18U;
constexpr std::size_t xb_tag_offset = 26U;
constexpr std::size_t xb_value_offset = 28U;
constexpr std::size_t xc_tag_offset = 36U;
constexpr std::size_t xc_value_offset = 38U;
constexpr std::size_t xd_tag_offset = 46U;
constexpr std::size_t xd_value_offset = 48U;
constexpr uint64_t nominal_packet_interval_ms = 1000U;

bool hasTag(const std::array<char, 56U>& payload, std::size_t offset, char suffix) noexcept
{
	return (payload[offset] == 'X') && (payload[offset + 1U] == suffix);
}

uint64_t absoluteDifference(uint64_t left, uint64_t right) noexcept
{
	return (left >= right) ? (left - right) : (right - left);
}

} // namespace

bool cL260007ThermocoupleReceiver::setup(
	nsCommunicationBuffer::vUARTByteChannel& uart,
	const sL260007ThermocoupleConfig& config) noexcept
{
	if ((this->uart_ != nullptr) || !uart.isBooked() ||
	    !std::isfinite(config.temperature_relation_tolerance_c) ||
	    (config.temperature_relation_tolerance_c <= 0.0F) ||
	    !std::isfinite(config.maximum_cold_junction_rate_c_per_second) ||
	    (config.maximum_cold_junction_rate_c_per_second <= 0.0F) ||
	    (config.maximum_rx_bytes_per_process == 0U))
	{
		return false;
	}

	this->uart_ = &uart;
	this->config_ = config;
	this->snapshot_ = {};
	this->diagnostics_ = {};
	this->resetParser();
	return true;
}

void cL260007ThermocoupleReceiver::process(uint32_t local_now_ms) noexcept
{
	if (this->uart_ == nullptr)
	{
		return;
	}

	for (std::size_t count = 0U;
	     count < this->config_.maximum_rx_bytes_per_process;
	     ++count)
	{
		uint8_t byte = 0U;
		if (!this->uart_->readByte(byte))
		{
			break;
		}
		if (this->consumeByte(byte, local_now_ms))
		{
			/* A burst may contain several old samples. Leave every subsequent
			 * telegram in the bounded UART ring so the application can enforce its
			 * global one-telegram-per-main-cycle scheduling policy. */
			break;
		}
	}
}

bool cL260007ThermocoupleReceiver::consumeByte(
	uint8_t byte, uint32_t local_now_ms) noexcept
{
	const char character = static_cast<char>(byte);

	if (this->collecting_payload_)
	{
		/* 'L' cannot occur in the hexadecimal payload or its XA..XD tags. It is
		 * therefore an unambiguous opportunity to recover immediately from a
		 * truncated frame instead of sacrificing the following complete frame. */
		if (character == prefix_[0])
		{
			++this->diagnostics_.malformed_packets;
			this->collecting_payload_ = false;
			this->payload_position_ = 0U;
			this->prefix_position_ = 1U;
			return true;
		}

		this->payload_[this->payload_position_++] = character;
		if (this->payload_position_ == this->payload_.size())
		{
			this->finishPacket(local_now_ms);
			return true;
		}
		return false;
	}

	if (character == prefix_[this->prefix_position_])
	{
		++this->prefix_position_;
		if (this->prefix_position_ == (sizeof(prefix_) - 1U))
		{
			this->collecting_payload_ = true;
			this->payload_position_ = 0U;
			this->prefix_position_ = 0U;
		}
	}
	else
	{
		/* The prefix contains no second 'L', so a one-byte fallback is a full
		 * prefix matcher for this immutable protocol. */
		this->prefix_position_ = (character == prefix_[0]) ? 1U : 0U;
	}
	return false;
}

void cL260007ThermocoupleReceiver::resetParser() noexcept
{
	this->prefix_position_ = 0U;
	this->payload_position_ = 0U;
	this->collecting_payload_ = false;
}

void cL260007ThermocoupleReceiver::finishPacket(uint32_t local_now_ms) noexcept
{
	(void)this->validateAndPublish(local_now_ms);
	this->resetParser();
}

bool cL260007ThermocoupleReceiver::validateAndPublish(uint32_t local_now_ms) noexcept
{
	if (!hasTag(this->payload_, xa_tag_offset, 'A') ||
	    !hasTag(this->payload_, xb_tag_offset, 'B') ||
	    !hasTag(this->payload_, xc_tag_offset, 'C') ||
	    !hasTag(this->payload_, xd_tag_offset, 'D'))
	{
		++this->diagnostics_.malformed_packets;
		return false;
	}

	uint64_t sensor_uptime_ms = 0U;
	float supply_adc_mv = 0.0F;
	float cold_junction_c = 0.0F;
	float thermocouple_uv = 0.0F;
	float temperature_delta_c = 0.0F;
	if (!decodeU64(this->payload_.data() + xt_offset, 16U, sensor_uptime_ms) ||
	    !decodeFloat(this->payload_.data() + xa_value_offset, supply_adc_mv) ||
	    !decodeFloat(this->payload_.data() + xb_value_offset, cold_junction_c) ||
	    !decodeFloat(this->payload_.data() + xc_value_offset, thermocouple_uv) ||
	    !decodeFloat(this->payload_.data() + xd_value_offset, temperature_delta_c))
	{
		++this->diagnostics_.malformed_packets;
		return false;
	}

	if (!std::isfinite(supply_adc_mv) || !std::isfinite(cold_junction_c) ||
	    !std::isfinite(thermocouple_uv) || !std::isfinite(temperature_delta_c))
	{
		++this->diagnostics_.non_finite_packets;
		return false;
	}

	const float thermocouple_mv = thermocouple_uv / 1000.0F;
	const float expected_delta_c = thermocouple_mv *
		(19.542F - (0.1652F * thermocouple_mv));
	if (!std::isfinite(expected_delta_c) ||
	    (std::fabs(expected_delta_c - temperature_delta_c) >
	     this->config_.temperature_relation_tolerance_c))
	{
		++this->diagnostics_.relation_errors;
		return false;
	}

	bool time_plausible = true;
	bool cold_junction_plausible = true;
	if (this->snapshot_.valid)
	{
		const uint64_t local_delta_ms = static_cast<uint32_t>(
			local_now_ms - this->snapshot_.local_receive_ms);
		if (sensor_uptime_ms <= this->snapshot_.sensor_uptime_ms)
		{
			time_plausible = false;
			++this->diagnostics_.time_anomalies;
			if (sensor_uptime_ms < this->snapshot_.sensor_uptime_ms)
			{
				++this->diagnostics_.sensor_restarts;
			}
		}
		else
		{
			const uint64_t sensor_delta_ms =
				sensor_uptime_ms - this->snapshot_.sensor_uptime_ms;
			const uint64_t elapsed_seconds =
				(local_delta_ms + 999U) / nominal_packet_interval_ms;
			const uint64_t allowed_clock_error =
				this->config_.clock_interval_tolerance_ms +
				(elapsed_seconds * this->config_.clock_drift_tolerance_ms_per_second);
			if (absoluteDifference(sensor_delta_ms, local_delta_ms) > allowed_clock_error)
			{
				time_plausible = false;
				++this->diagnostics_.time_anomalies;
			}

			/* Missing frames are informational. Round the source interval to its
			 * nearest nominal one-second period only when both clocks agree. */
			if (time_plausible && (sensor_delta_ms >= 1500U))
			{
				const uint64_t periods =
					(sensor_delta_ms + 500U) / nominal_packet_interval_ms;
				if ((periods > 1U) &&
				    (periods - 1U <= std::numeric_limits<uint32_t>::max()))
				{
					this->diagnostics_.estimated_missing_packets +=
						static_cast<uint32_t>(periods - 1U);
				}
			}
		}

		const uint64_t plausibility_interval_ms =
			(local_delta_ms == 0U) ? nominal_packet_interval_ms : local_delta_ms;
		const float allowed_cold_junction_change =
			this->config_.maximum_cold_junction_rate_c_per_second *
			(static_cast<float>(plausibility_interval_ms) / 1000.0F);
		if (std::fabs(cold_junction_c - this->snapshot_.cold_junction_c) >
		    allowed_cold_junction_change)
		{
			cold_junction_plausible = false;
			++this->diagnostics_.cold_junction_anomalies;
		}
	}

	this->snapshot_ = {
		sensor_uptime_ms,
		local_now_ms,
		supply_adc_mv,
		cold_junction_c,
		thermocouple_uv,
		temperature_delta_c,
		cold_junction_c + temperature_delta_c,
		true,
		time_plausible,
		cold_junction_plausible,
	};
	++this->diagnostics_.accepted_packets;
	return true;
}

bool cL260007ThermocoupleReceiver::decodeU64(
	const char* text, std::size_t characters, uint64_t& value) noexcept
{
	if ((text == nullptr) || (characters != 16U))
	{
		return false;
	}

	value = 0U;
	for (std::size_t byte_index = 0U; byte_index < 8U; ++byte_index)
	{
		const int high = hexNibble(text[byte_index * 2U]);
		const int low = hexNibble(text[(byte_index * 2U) + 1U]);
		if ((high < 0) || (low < 0))
		{
			return false;
		}
		const uint64_t byte = static_cast<uint64_t>((high << 4) | low);
		value |= byte << (byte_index * 8U);
	}
	return true;
}

bool cL260007ThermocoupleReceiver::decodeFloat(const char* text, float& value) noexcept
{
	static_assert(sizeof(float) == sizeof(uint32_t));
	static_assert(std::numeric_limits<float>::is_iec559);
	if (text == nullptr)
	{
		return false;
	}

	uint32_t bits = 0U;
	for (std::size_t byte_index = 0U; byte_index < sizeof(bits); ++byte_index)
	{
		const int high = hexNibble(text[byte_index * 2U]);
		const int low = hexNibble(text[(byte_index * 2U) + 1U]);
		if ((high < 0) || (low < 0))
		{
			return false;
		}
		bits |= static_cast<uint32_t>((high << 4) | low) << (byte_index * 8U);
	}
	std::memcpy(&value, &bits, sizeof(value));
	return true;
}

int cL260007ThermocoupleReceiver::hexNibble(char value) noexcept
{
	if ((value >= '0') && (value <= '9'))
	{
		return value - '0';
	}
	if ((value >= 'A') && (value <= 'F'))
	{
		return value - 'A' + 10;
	}
	if ((value >= 'a') && (value <= 'f'))
	{
		return value - 'a' + 10;
	}
	return -1;
}

} // namespace nsLunaPLC::nsDevice
