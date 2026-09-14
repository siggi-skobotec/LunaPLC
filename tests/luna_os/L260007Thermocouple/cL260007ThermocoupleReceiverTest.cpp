/*
 * LunaPLC 0.1.1 - legacy L260007 thermocouple receiver host tests
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "luna_os/driver/device/l260007_thermocouple/cL260007ThermocoupleReceiver.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>

using namespace nsLunaPLC;

namespace
{

class cFakeUart final : public nsCommunicationBuffer::vUARTByteChannel
{
public:
	void push(const std::string& text)
	{
		for (const char byte : text)
		{
			this->rx_.push_back(static_cast<uint8_t>(byte));
		}
	}

	bool isBooked() const noexcept override { return true; }
	std::size_t rxAvailable() const noexcept override { return this->rx_.size(); }
	bool readByte(uint8_t& byte) noexcept override
	{
		if (this->rx_.empty())
		{
			return false;
		}
		byte = this->rx_.front();
		this->rx_.pop_front();
		return true;
	}
	std::size_t txAvailable() const noexcept override { return 0U; }
	bool writeByte(uint8_t) noexcept override { return false; }
	nsCommunicationBuffer::ecUARTAtomicWriteResult tryWrite(
		const uint8_t* data, std::size_t size) noexcept override
	{
		if (data == nullptr && size != 0U)
		{ return nsCommunicationBuffer::ecUARTAtomicWriteResult::invalid; }
		return size == 0U
			? nsCommunicationBuffer::ecUARTAtomicWriteResult::accepted
			: nsCommunicationBuffer::ecUARTAtomicWriteResult::no_space;
	}
	void kickTx() noexcept override {}
	bool physicalTxComplete() noexcept override { return true; }
	nsCommunicationBuffer::sUARTDiagnostics diagnosticsSnapshot() const noexcept override
	{
		return {};
	}

private:
	std::deque<uint8_t> rx_{};
};

std::string encodeU64(uint64_t value)
{
	static constexpr char hex[] = "0123456789ABCDEF";
	std::string result;
	result.reserve(16U);
	for (std::size_t index = 0U; index < sizeof(value); ++index)
	{
		const uint8_t byte = static_cast<uint8_t>(value >> (index * 8U));
		result.push_back(hex[(byte >> 4U) & 0x0FU]);
		result.push_back(hex[byte & 0x0FU]);
	}
	return result;
}

std::string encodeFloat(float value)
{
	static constexpr char hex[] = "0123456789ABCDEF";
	uint32_t bits = 0U;
	std::memcpy(&bits, &value, sizeof(bits));
	std::string result;
	result.reserve(8U);
	for (std::size_t index = 0U; index < sizeof(bits); ++index)
	{
		const uint8_t byte = static_cast<uint8_t>(bits >> (index * 8U));
		result.push_back(hex[(byte >> 4U) & 0x0FU]);
		result.push_back(hex[byte & 0x0FU]);
	}
	return result;
}

std::string packet(
	uint64_t uptime_ms,
	float supply_adc_mv,
	float cold_junction_c,
	float thermocouple_uv,
	float transmitted_delta_adjustment = 0.0F)
{
	const float voltage_mv = thermocouple_uv / 1000.0F;
	const float delta_c = voltage_mv * (19.542F - (0.1652F * voltage_mv)) +
		transmitted_delta_adjustment;
	return std::string("L260007_V40-6-XT") + encodeU64(uptime_ms) +
		"XA" + encodeFloat(supply_adc_mv) +
		"XB" + encodeFloat(cold_junction_c) +
		"XC" + encodeFloat(thermocouple_uv) +
		"XD" + encodeFloat(delta_c);
}

void drain(nsDevice::cL260007ThermocoupleReceiver& receiver, cFakeUart& uart,
	uint32_t local_now_ms)
{
	while (uart.rxAvailable() != 0U)
	{
		receiver.process(local_now_ms);
	}
}

void testSuppliedPacketsDecode()
{
	cFakeUart uart;
	nsDevice::cL260007ThermocoupleReceiver receiver;
	assert(receiver.setup(uart));

	uart.push("L260007_V40-6-XTB85D000000000000XA009C3044XB0020E741XC553502C3XD7D0723C0");
	drain(receiver, uart, 23992U);
	const auto first = receiver.snapshot();
	assert(first.valid);
	assert(first.sensor_uptime_ms == 23992U);
	assert(std::fabs(first.cold_junction_c - 28.890625F) < 0.0001F);
	assert(std::fabs(first.thermocouple_uv - (-130.208328F)) < 0.001F);
	assert(std::fabs(first.measurement_temperature_c - 26.343293F) < 0.001F);

	uart.push("L260007_V40-6-XTA061000000000000XA009C3044XB0050E741XC553502C3XD7D0723C0");
	drain(receiver, uart, 24992U);
	const auto second = receiver.snapshot();
	assert(second.sensor_uptime_ms == 24992U);
	assert(second.time_plausible);
	assert(second.cold_junction_plausible);
	assert(receiver.diagnostics().accepted_packets == 2U);
}

void testTruncationImmediatelyResynchronizes()
{
	cFakeUart uart;
	nsDevice::cL260007ThermocoupleReceiver receiver;
	assert(receiver.setup(uart));
	uart.push("noiseL260007_V40-6-XT0011XA00Lgarbage");
	uart.push(packet(5000U, 700.0F, 25.0F, 1000.0F));
	drain(receiver, uart, 5000U);
	assert(receiver.snapshot().valid);
	assert(receiver.snapshot().sensor_uptime_ms == 5000U);
	assert(receiver.diagnostics().malformed_packets >= 1U);
}

void testBrokenRelationDoesNotOverwriteSnapshot()
{
	cFakeUart uart;
	nsDevice::cL260007ThermocoupleReceiver receiver;
	assert(receiver.setup(uart));
	uart.push(packet(1000U, 700.0F, 25.0F, 1000.0F));
	drain(receiver, uart, 1000U);
	assert(receiver.snapshot().sensor_uptime_ms == 1000U);

	uart.push(packet(2000U, 700.0F, 26.0F, 1000.0F, 1.0F));
	drain(receiver, uart, 2000U);
	assert(receiver.snapshot().sensor_uptime_ms == 1000U);
	assert(receiver.diagnostics().relation_errors == 1U);
}

void testTemporalChecksRemainDiagnosticOnly()
{
	cFakeUart uart;
	nsDevice::cL260007ThermocoupleReceiver receiver;
	assert(receiver.setup(uart));
	uart.push(packet(10000U, 700.0F, 25.0F, 1000.0F));
	drain(receiver, uart, 1000U);

	/* One missing one-second packet is consistent with the local elapsed time. */
	uart.push(packet(12000U, 700.0F, 25.1F, 1000.0F));
	drain(receiver, uart, 3000U);
	assert(receiver.snapshot().time_plausible);
	assert(receiver.diagnostics().estimated_missing_packets == 1U);

	/* An uptime reset and an impossible cold-junction step remain publishable,
	 * but both are explicitly marked for the logger. */
	uart.push(packet(100U, 700.0F, 80.0F, 1000.0F));
	drain(receiver, uart, 4000U);
	assert(receiver.snapshot().valid);
	assert(!receiver.snapshot().time_plausible);
	assert(!receiver.snapshot().cold_junction_plausible);
	assert(receiver.diagnostics().sensor_restarts == 1U);
	assert(receiver.diagnostics().cold_junction_anomalies == 1U);
}

void testOneCompletedPacketPerProcessInvocation()
{
	cFakeUart uart;
	nsDevice::cL260007ThermocoupleReceiver receiver;
	assert(receiver.setup(uart));
	uart.push(packet(1000U, 700.0F, 25.0F, 1000.0F));
	uart.push(packet(2000U, 700.0F, 25.1F, 1000.0F));

	receiver.process(1000U);
	assert(receiver.diagnostics().accepted_packets == 1U);
	assert(receiver.snapshot().sensor_uptime_ms == 1000U);
	assert(uart.rxAvailable() != 0U);

	receiver.process(2000U);
	assert(receiver.diagnostics().accepted_packets == 2U);
	assert(receiver.snapshot().sensor_uptime_ms == 2000U);
	assert(uart.rxAvailable() == 0U);
}

} // namespace

int main()
{
    // Revision 12 changes only XB. The unchanged receiver must apply a constant
    // offset to its final temperature, with identical XC/XD and packet length.
    for (float uv : {-2000.0f, 0.0f, 6000.0f, 12000.0f}) {
        cFakeUart uart;
        nsDevice::cL260007ThermocoupleReceiver receiver;
        assert(receiver.setup(uart));
        const auto raw = packet(1000, 700, 30, uv);
        const auto corrected = packet(2000, 700, 25, uv);
        assert(raw.size() == 72 && corrected.size() == 72);
        uart.push(raw); drain(receiver, uart, 1000);
        const auto first = receiver.snapshot();
        uart.push(corrected); drain(receiver, uart, 2000);
        const auto second = receiver.snapshot();
        assert(first.valid && second.valid && receiver.diagnostics().relation_errors == 0);
        assert(first.thermocouple_uv == second.thermocouple_uv);
        assert(first.temperature_delta_c == second.temperature_delta_c);
        assert(std::fabs(second.measurement_temperature_c-first.measurement_temperature_c+5)<0.0001f);
    }
	testSuppliedPacketsDecode();
	testTruncationImmediatelyResynchronizes();
	testBrokenRelationDoesNotOverwriteSnapshot();
	testTemporalChecksRemainDiagnosticOnly();
	testOneCompletedPacketPerProcessInvocation();
	return 0;
}
