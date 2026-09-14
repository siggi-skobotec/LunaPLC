/*
 * LunaPLC 0.1.1 - legacy L260007 thermocouple receiver
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef LUNA_OS_DRIVER_DEVICE_L260007_THERMOCOUPLE_CL260007THERMOCOUPLERECEIVER_HPP_
#define LUNA_OS_DRIVER_DEVICE_L260007_THERMOCOUPLE_CL260007THERMOCOUPLERECEIVER_HPP_

#include <array>
#include <cstddef>
#include <cstdint>

#include "luna_os/driver/device/vUARTByteChannel.hpp"

namespace nsLunaPLC::nsDevice
{

/** Tunable validation limits for the immutable L260007 V6 wire format. */
struct sL260007ThermocoupleConfig
{
	/** Maximum accepted difference between transmitted and recomputed XD. */
	float temperature_relation_tolerance_c = 0.01F;
	/** Diagnostic-only maximum rate of change of the TMP117 cold junction. */
	float maximum_cold_junction_rate_c_per_second = 5.0F;
	/** Fixed allowance when comparing the remote and local monotonic clocks. */
	uint32_t clock_interval_tolerance_ms = 20U;
	/** Additional allowance per elapsed second for independent clock drift. */
	uint32_t clock_drift_tolerance_ms_per_second = 1U;
	/** Bounded number of UART bytes consumed by one process() invocation. */
	std::size_t maximum_rx_bytes_per_process = 128U;
};

/** Last complete, internally consistent packet received from one sensor port. */
struct sL260007ThermocoupleSnapshot
{
	uint64_t sensor_uptime_ms = 0U;
	uint32_t local_receive_ms = 0U;
	float system_supply_adc_mv = 0.0F;
	float cold_junction_c = 0.0F;
	float thermocouple_uv = 0.0F;
	float temperature_delta_c = 0.0F;
	float measurement_temperature_c = 0.0F;
	bool valid = false;
	/** False marks an XT anomaly; the value remains available for logging. */
	bool time_plausible = false;
	/** False marks an implausible XB rate; the value remains available for logging. */
	bool cold_junction_plausible = false;
};

/** Bounded lifetime diagnostics for one physical legacy sensor link. */
struct sL260007ThermocoupleDiagnostics
{
	uint32_t accepted_packets = 0U;
	uint32_t malformed_packets = 0U;
	uint32_t non_finite_packets = 0U;
	uint32_t relation_errors = 0U;
	uint32_t time_anomalies = 0U;
	uint32_t cold_junction_anomalies = 0U;
	uint32_t sensor_restarts = 0U;
	uint32_t estimated_missing_packets = 0U;
};

/**
 * Receiver for the immutable raw-ASCII protocol emitted by L260007_V40 V6.
 *
 * One application-owned instance represents exactly one point-to-point UART
 * port. setup() borrows an already booked UART byte channel for the remaining
 * runtime; neither the channel nor any storage is allocated or owned here.
 * process() is nonblocking and consumes at most the configured byte budget.
 * Parser state and the 56-byte post-prefix working area are fixed members.
 *
 * A packet is published only when framing, hexadecimal decoding, finite-float
 * checks and the direct XC/XD polynomial relation succeed. XT discontinuities
 * and rapid XB changes are deliberately diagnostic-only: this legacy stream is
 * used for logging, and the next one-second sample is more valuable than a
 * sticky rejection state. A rejected packet never overwrites the last valid
 * snapshot.
 */
class cL260007ThermocoupleReceiver final
{
public:
	cL260007ThermocoupleReceiver() = default;
	cL260007ThermocoupleReceiver(const cL260007ThermocoupleReceiver&) = delete;
	cL260007ThermocoupleReceiver& operator=(const cL260007ThermocoupleReceiver&) = delete;

	[[nodiscard]] bool setup(
		nsCommunicationBuffer::vUARTByteChannel& uart,
		const sL260007ThermocoupleConfig& config = {}) noexcept;

	/**
	 * Drain a bounded amount of UART input and advance the persistent parser.
	 *
	 * One invocation stops after the first completed telegram attempt, regardless
	 * of whether validation accepted or rejected it. Remaining bytes stay in the
	 * owning cUART ring for a later scheduler cycle. This makes the parser's
	 * per-call workload independent of a burst containing several telegrams.
	 */
	void process(uint32_t local_now_ms) noexcept;

	[[nodiscard]] const sL260007ThermocoupleSnapshot& snapshot() const noexcept
	{
		return this->snapshot_;
	}

	[[nodiscard]] const sL260007ThermocoupleDiagnostics& diagnostics() const noexcept
	{
		return this->diagnostics_;
	}

private:
	static constexpr char prefix_[] = "L260007_V40-6-XT";
	static constexpr std::size_t payload_size_ = 56U;

	[[nodiscard]] bool consumeByte(uint8_t byte, uint32_t local_now_ms) noexcept;
	void resetParser() noexcept;
	void finishPacket(uint32_t local_now_ms) noexcept;
	[[nodiscard]] bool validateAndPublish(uint32_t local_now_ms) noexcept;
	[[nodiscard]] static bool decodeU64(
		const char* text, std::size_t characters, uint64_t& value) noexcept;
	[[nodiscard]] static bool decodeFloat(const char* text, float& value) noexcept;
	[[nodiscard]] static int hexNibble(char value) noexcept;

	nsCommunicationBuffer::vUARTByteChannel* uart_ = nullptr;
	sL260007ThermocoupleConfig config_{};
	std::array<char, payload_size_> payload_{};
	std::size_t prefix_position_ = 0U;
	std::size_t payload_position_ = 0U;
	bool collecting_payload_ = false;
	sL260007ThermocoupleSnapshot snapshot_{};
	sL260007ThermocoupleDiagnostics diagnostics_{};
};

} // namespace nsLunaPLC::nsDevice

#endif
