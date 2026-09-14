// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>

/**
 * Application-specific E31B -> M4 -> Linux sensor payloads.
 *
 * These are DeSAB payloads, not DeSAB transport headers. The current E31B
 * producer sends one eight-port batch for each quantity. The legacy single
 * sensor record remains available until the M4 consumer is migrated.
 * Multi-byte fields are encoded explicitly in little-endian order; no native
 * C++ struct layout is placed on the wire.
 */
namespace nsL260009Status
{
inline constexpr uint16_t desab_port = 0x0100U;
inline constexpr uint8_t first_physical_port = 2U;
inline constexpr std::size_t batch_value_count = 8U;
inline constexpr std::size_t batch_size = 2U + (batch_value_count * 2U);
inline constexpr std::size_t state_batch_size = 1U + batch_value_count;
inline constexpr std::size_t batches_per_cycle = 4U;
inline constexpr uint32_t batch_spacing_ms = 200U;
inline constexpr uint32_t cycle_period_ms = 1000U;
inline constexpr std::size_t record_size = 8U;
inline constexpr std::size_t max_payload_size = batch_size;
inline constexpr uint8_t first_sensor_id = 1U;
inline constexpr uint8_t last_sensor_id = 7U;

/** Quantity carried by all eight values of a current-format batch. */
enum class ecBatchKind : uint8_t
{
	temperature = 1U,
	nox = 2U,
	oxygen = 3U,
	sensor_status = 4U,
};

struct sSensorBatch
{
	ecBatchKind kind = ecBatchKind::temperature;
	/** Bit 0 maps port 2, bit 7 maps port 9. */
	uint8_t valid_bitmap = 0U;
	int16_t values[batch_value_count]{};
};

struct sSensorStateBatch
{
	uint8_t status[batch_value_count]{};
};

static_assert(state_batch_size <= batch_size);

/** Low three status bits mirror the existing MOTORTECH sensor state model. */
enum class ecSensorState : uint8_t
{
	not_present = 0U,
	pre_heat = 1U,
	wait_for_drw = 2U,
	heating = 3U,
	operating = 4U,
	malfunction = 5U,
};

inline constexpr uint8_t status_state_mask = 0x07U;
inline constexpr uint8_t status_values_valid = 0x08U;
inline constexpr uint8_t status_communication_present = 0x10U;
inline constexpr uint8_t status_powered = 0x20U;
inline constexpr uint8_t status_reserved_mask = 0xC0U;

struct sSensorRecord
{
	uint8_t sensor_id = 0U;
	int16_t temperature_tenths_c = 0;
	int16_t oxygen_tenths_percent = 0;
	int16_t nox_tenths_ppm = 0;
	uint8_t status = 0U;
};

[[nodiscard]] constexpr uint8_t makeStatus(
	ecSensorState state,
	bool values_valid,
	bool communication_present,
	bool powered) noexcept
{
	return static_cast<uint8_t>(state) |
		(values_valid ? status_values_valid : 0U) |
		(communication_present ? status_communication_present : 0U) |
		(powered ? status_powered : 0U);
}

[[nodiscard]] constexpr ecSensorState stateFromStatus(uint8_t status) noexcept
{
	return static_cast<ecSensorState>(status & status_state_mask);
}

[[nodiscard]] constexpr bool validStatus(uint8_t status) noexcept
{
	return ((status & status_reserved_mask) == 0U) &&
		((status & status_state_mask) <=
		 static_cast<uint8_t>(ecSensorState::malfunction));
}

[[nodiscard]] constexpr bool validSensorId(uint8_t sensor_id) noexcept
{
	return (sensor_id >= first_sensor_id) && (sensor_id <= last_sensor_id);
}

inline void writeInt16LittleEndian(uint8_t* output, int16_t value) noexcept
{
	const uint16_t bits = static_cast<uint16_t>(value);
	output[0] = static_cast<uint8_t>(bits);
	output[1] = static_cast<uint8_t>(bits >> 8U);
}

[[nodiscard]] inline int16_t readInt16LittleEndian(const uint8_t* input) noexcept
{
	const uint16_t bits = static_cast<uint16_t>(input[0]) |
		(static_cast<uint16_t>(input[1]) << 8U);
	return (bits <= 0x7FFFU)
		? static_cast<int16_t>(bits)
		: static_cast<int16_t>(static_cast<int32_t>(bits) - 0x10000L);
}

[[nodiscard]] constexpr bool validValueBatchKind(ecBatchKind kind) noexcept
{
	return (kind == ecBatchKind::temperature) ||
		(kind == ecBatchKind::nox) || (kind == ecBatchKind::oxygen);
}

inline void encodeStateBatch(
	uint8_t* output, const sSensorStateBatch& batch) noexcept
{
	output[0] = static_cast<uint8_t>(ecBatchKind::sensor_status);
	for (std::size_t index = 0U; index < batch_value_count; ++index)
	{
		output[index + 1U] = batch.status[index];
	}
}

[[nodiscard]] inline bool decodeStateBatch(
	const uint8_t* input, std::size_t size, sSensorStateBatch& batch) noexcept
{
	if ((input == nullptr) || (size != state_batch_size) ||
	    (input[0] != static_cast<uint8_t>(ecBatchKind::sensor_status)))
	{
		return false;
	}
	for (std::size_t index = 0U; index < batch_value_count; ++index)
	{
		if (!validStatus(input[index + 1U]))
		{
			return false;
		}
		batch.status[index] = input[index + 1U];
	}
	return true;
}

inline void encodeBatch(uint8_t* output, const sSensorBatch& batch) noexcept
{
	output[0] = static_cast<uint8_t>(batch.kind);
	output[1] = batch.valid_bitmap;
	for (std::size_t index = 0U; index < batch_value_count; ++index)
	{
		writeInt16LittleEndian(&output[2U + (index * 2U)], batch.values[index]);
	}
}

[[nodiscard]] inline bool decodeBatch(
	const uint8_t* input, std::size_t size, sSensorBatch& batch) noexcept
{
	if ((input == nullptr) || (size != batch_size))
	{
		return false;
	}
	const auto kind = static_cast<ecBatchKind>(input[0]);
	if (!validValueBatchKind(kind))
	{
		return false;
	}
	batch.kind = kind;
	batch.valid_bitmap = input[1];
	for (std::size_t index = 0U; index < batch_value_count; ++index)
	{
		batch.values[index] = readInt16LittleEndian(
			&input[2U + (index * 2U)]);
	}
	return true;
}

inline void encodeRecord(uint8_t* output, const sSensorRecord& record) noexcept
{
	output[0] = record.sensor_id;
	writeInt16LittleEndian(&output[1], record.temperature_tenths_c);
	writeInt16LittleEndian(&output[3], record.oxygen_tenths_percent);
	writeInt16LittleEndian(&output[5], record.nox_tenths_ppm);
	output[7] = record.status;
}

[[nodiscard]] inline bool decodeRecord(
	const uint8_t* input, std::size_t size, sSensorRecord& record) noexcept
{
	if ((input == nullptr) || (size != record_size) ||
	    !validSensorId(input[0]) || !validStatus(input[7]))
	{
		return false;
	}
	record = {
		input[0],
		readInt16LittleEndian(&input[1]),
		readInt16LittleEndian(&input[3]),
		readInt16LittleEndian(&input[5]),
		input[7],
	};
	return true;
}

[[nodiscard]] inline bool validPayloadSize(std::size_t size) noexcept
{
	return (size == batch_size) || (size == state_batch_size) ||
		(size == record_size);
}
} // namespace nsL260009Status
