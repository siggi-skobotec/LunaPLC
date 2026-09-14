/* SPDX-License-Identifier: Apache-2.0 */
#include "luna_os/monitor/cLunaMonitor.hpp"
#include "apps/L260009_V10/MCXE31B_0/C0_M7F/cL260009MonitorService.hpp"
#include "apps/L260009_V10/status_wire.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace nsLunaPLC::nsMonitor;

namespace
{
class cFakeUart final : public nsLunaPLC::nsCommunicationBuffer::vUARTByteChannel
{
public:
    bool isBooked() const noexcept override { return booked; }
    std::size_t rxAvailable() const noexcept override { return rx.size() - rx_position; }
    bool readByte(uint8_t& byte) noexcept override
    {
        if (rx_position == rx.size()) { return false; }
        byte = rx[rx_position++];
        return true;
    }
    std::size_t txAvailable() const noexcept override { return tx_capacity - tx.size(); }
    bool writeByte(uint8_t byte) noexcept override
    {
        if (txAvailable() == 0U) { return false; }
        tx.push_back(byte);
        return true;
    }
    nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult tryWrite(
        const uint8_t* data, std::size_t size) noexcept override
    {
        if ((data == nullptr && size != 0U))
        { return nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult::invalid; }
        if (size > txAvailable())
        { return nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult::no_space; }
        tx.insert(tx.end(), data, data + size);
        ++atomic_writes;
        return nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult::accepted;
    }
    void kickTx() noexcept override {}
    bool physicalTxComplete() noexcept override { return true; }
    nsLunaPLC::nsCommunicationBuffer::sUARTDiagnostics diagnosticsSnapshot() const noexcept override
    { return {}; }

    void feed(const std::vector<uint8_t>& bytes)
    { rx.insert(rx.end(), bytes.begin(), bytes.end()); }

    bool booked = true;
    std::size_t tx_capacity = 4096U;
    std::size_t atomic_writes = 0U;
    std::vector<uint8_t> rx{};
    std::size_t rx_position = 0U;
    std::vector<uint8_t> tx{};
};

std::vector<uint8_t> frame(
    uint8_t process, uint8_t sub, uint16_t sequence,
    const std::vector<uint8_t>& payload)
{
    std::vector<uint8_t> result{0xA5U, 0x5AU, process, sub,
        static_cast<uint8_t>(sequence), static_cast<uint8_t>(sequence >> 8U),
        static_cast<uint8_t>(payload.size()), static_cast<uint8_t>(payload.size() >> 8U)};
    result.insert(result.end(), payload.begin(), payload.end());
    const uint16_t crc = cLunaMonitorManager::crc16(&result[2], result.size() - 2U);
    result.push_back(static_cast<uint8_t>(crc));
    result.push_back(static_cast<uint8_t>(crc >> 8U));
    return result;
}

class cCaptureService final : public vLunaMonitorService
{
public:
    ecLunaMonitorProcessId processId() const noexcept override
    { return ecLunaMonitorProcessId::l260009; }
    sLunaMonitorServiceCapabilities capabilities() const noexcept override
    { return {static_cast<uint8_t>(ecLunaMonitorCapability::snapshots)}; }
    void handlePacket(const sLunaMonitorPacketView& packet) noexcept override
    {
        ++calls;
        sub = packet.sub_id;
        sequence = packet.sender_sequence;
        payload.assign(packet.payload.data, packet.payload.data + packet.payload.size);
    }
    uint32_t calls = 0U;
    uint8_t sub = 0U;
    uint16_t sequence = 0U;
    std::vector<uint8_t> payload{};
};

class cAppOwner final : public nsL260009::vL260009MonitorOwner
{
public:
    bool enqueueDewpoint(int16_t value, uint16_t sequence, uint32_t host) noexcept override {
        requested_temperature = value; settings.sequence = sequence;
        settings.host_session = host; ++settings_commands; return accept_commands;
    }
    nsL260009::sDewpointMonitorSnapshot monitorSettings() const noexcept override { return settings; }
    nsL260009::sDewpointMonitorSnapshot settings{};
    int16_t requested_temperature = 0;
    unsigned settings_commands = 0;
    bool enqueueMonitorCommand(
        nsL260009::ecL260009MonitorCommand command, uint8_t port) noexcept override
    { last_command = command; last_port = port; ++commands; return accept_commands; }
    bool monitorSnapshot(uint8_t port, uint32_t,
        nsL260009::sL260009MonitorSnapshot& snapshot) const noexcept override
    {
        snapshot.port = port; snapshot.sensor_state = 3U; snapshot.flags = 0x1234U;
        snapshot.temperature_tenths_c = -123; snapshot.oxygen_tenths_percent = 456;
        snapshot.nox_tenths_ppm = 789; snapshot.thermocouple_age_ms = 10U;
        snapshot.can_age_ms = 20U; snapshot.accepted_can_frames = 0x12345678U;
        snapshot.report_status_bits = 0xE4U;
        return true;
    }
    bool monitorCanSnapshot(uint8_t bus,
        nsL260009::sL260009MonitorCanSnapshot& snapshot) const noexcept override
    {
        snapshot.bus = bus; snapshot.state = 2U; snapshot.received_frames = 123U;
        return true;
    }
    bool accept_commands = true;
    uint32_t commands = 0U;
    uint8_t last_port = 0U;
    nsL260009::ecL260009MonitorCommand last_command{};
};

class cAppPublisher final : public vLunaMonitorPublisher
{
public:
    ecLunaMonitorTxResult tryPublish(ecLunaMonitorProcessId process, uint8_t sub,
        sLunaMonitorPayloadView payload) noexcept override
    {
        last_process = process; last_sub = sub;
        bytes.assign(payload.data, payload.data + payload.size); ++publications;
        return result;
    }
    bool isClientInterested(ecLunaMonitorProcessId process, uint8_t view) const noexcept override
    { return interested && process == ecLunaMonitorProcessId::l260009 && view == 0U; }
    bool interested = false;
    uint32_t publications = 0U;
    ecLunaMonitorTxResult result = ecLunaMonitorTxResult::accepted;
    ecLunaMonitorProcessId last_process = ecLunaMonitorProcessId::invalid;
    uint8_t last_sub = 0U;
    std::vector<uint8_t> bytes{};
};
}

namespace nsLunaPLC::nsMonitor
{
class cLunaMonitorCoreService final : public vLunaMonitorService
{
public:
    explicit cLunaMonitorCoreService(cLunaMonitorManager& manager) : manager_(manager) {}
    ecLunaMonitorProcessId processId() const noexcept override
    { return ecLunaMonitorProcessId::core; }
    sLunaMonitorServiceCapabilities capabilities() const noexcept override { return {}; }
    void handlePacket(const sLunaMonitorPacketView& packet) noexcept override
    {
        if (packet.sub_id != 8U || packet.payload.size != 7U) { return; }
        const uint32_t session = static_cast<uint32_t>(packet.payload.data[0]) |
            (static_cast<uint32_t>(packet.payload.data[1]) << 8U) |
            (static_cast<uint32_t>(packet.payload.data[2]) << 16U) |
            (static_cast<uint32_t>(packet.payload.data[3]) << 24U);
        manager_.updateClientInterest(session, packet.payload.data[4],
            static_cast<ecLunaMonitorProcessId>(packet.payload.data[5]), packet.payload.data[6]);
    }
private:
    cLunaMonitorManager& manager_;
};
}

int main()
{
    {
        cFakeUart uart;
        cLunaMonitorManager manager;
        cCaptureService service;
        sLunaMonitorConfig config;
        config.rx_bytes_per_tick = 1;
        assert(manager.configure(uart, config));
        assert(manager.registerService(service) == ecLunaMonitorRegistrationResult::ok);
        assert(manager.seal());
        std::vector<uint8_t> payload(512);
        for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<uint8_t>(i);
        auto packet = frame(static_cast<uint8_t>(service.processId()), 7, 123, payload);
        uart.feed(packet);
        uint32_t now = 0;
        while (uart.rxAvailable()) manager.process1kHz(++now);
        assert(service.calls == 1 && service.payload == payload);
        packet.back() ^= 1;
        uart.feed(packet);
        uart.feed(frame(static_cast<uint8_t>(service.processId()), 8, 124, {}));
        while (uart.rxAvailable()) manager.process1kHz(++now);
        assert(service.calls == 2 && service.payload.empty());
        assert(manager.diagnostics().crc_errors == 1);
    }
    {
        cFakeUart uart, usb;
        cLunaMonitorManager primary, peer;
        cLunaMonitorCoreService first(primary), second(peer);
        cCaptureService shared;
        assert(primary.configure(uart) && peer.configure(usb));
        assert(primary.registerService(first) == ecLunaMonitorRegistrationResult::ok);
        assert(primary.registerService(shared) == ecLunaMonitorRegistrationResult::ok);
        assert(peer.registerService(second) == ecLunaMonitorRegistrationResult::ok);
        assert(primary.linkPeer(peer) && primary.seal());
        uart.feed(frame(0, 8, 1, {1,0,0,0,0,0x80,0}));
        primary.process1kHz(1); primary.process1kHz(2);
        assert(!primary.isBusy() && peer.isBusy());
        usb.feed(frame(0, 8, 1, {2,0,0,0,0,0x80,0}));
        primary.process1kHz(3); primary.process1kHz(4);
        usb.feed(frame(0x80, 1, 2, {})); primary.process1kHz(5);
        assert(shared.calls == 0);
        uart.feed(frame(0x80, 1, 2, {})); primary.process1kHz(6);
        assert(shared.calls == 1);
        primary.process1kHz(4000);
        usb.feed(frame(0, 8, 3, {2,0,0,0,0,0x80,0}));
        primary.process1kHz(4001); primary.process1kHz(4002);
        assert(primary.isBusy() && !peer.isBusy() && primary.hostSessionId() == 2);
        assert(primary.isClientInterested(ecLunaMonitorProcessId::l260009));
        const uint8_t value = 42;
        assert(primary.tryPublish(ecLunaMonitorProcessId::l260009, 1, {&value,1}) == ecLunaMonitorTxResult::accepted);
        assert(uart.tx.empty() && !usb.tx.empty());
        usb.feed(frame(0x80, 1, 4, {})); primary.process1kHz(4003);
        assert(shared.calls == 2);
    }
	{
		nsL260009Status::sSensorBatch source{};
		source.kind = nsL260009Status::ecBatchKind::temperature;
		source.valid_bitmap = 0x81U;
		source.values[0] = -123;
		source.values[7] = 456;
		uint8_t encoded[nsL260009Status::batch_size]{};
		nsL260009Status::encodeBatch(encoded, source);
		nsL260009Status::sSensorBatch decoded{};
		assert(nsL260009Status::decodeBatch(encoded, sizeof(encoded), decoded));
		assert(decoded.kind == source.kind && decoded.valid_bitmap == 0x81U);
		assert(decoded.values[0] == -123 && decoded.values[7] == 456);
		encoded[0] = static_cast<uint8_t>(
			nsL260009Status::ecBatchKind::sensor_status);
		assert(!nsL260009Status::decodeBatch(encoded, sizeof(encoded), decoded));
	}
	{
		nsL260009Status::sSensorStateBatch source{};
		for (std::size_t index = 0U;
		     index < nsL260009Status::batch_value_count; ++index)
		{
			source.status[index] = nsL260009Status::makeStatus(
				nsL260009Status::ecSensorState::operating, true,
				(index & 1U) != 0U, true);
		}
		uint8_t encoded[nsL260009Status::state_batch_size]{};
		nsL260009Status::encodeStateBatch(encoded, source);
		nsL260009Status::sSensorStateBatch decoded{};
		assert(nsL260009Status::decodeStateBatch(
			encoded, sizeof(encoded), decoded));
		assert(decoded.status[0] == source.status[0]);
		assert(decoded.status[7] == source.status[7]);
	}
    assert(cLunaMonitorManager::crc16(
        reinterpret_cast<const uint8_t*>("123456789"), 9U) == 0x29B1U);
    cFakeUart uart;
    cLunaMonitorManager manager;
    sLunaMonitorConfig config{};
    config.rx_bytes_per_tick = 3U;
    config.control_tx_reserve = 0U;
    assert(manager.configure(uart, config));
    nsLunaPLC::nsMonitor::cLunaMonitorCoreService core(manager);
    cCaptureService service;
    assert(manager.registerService(core) == ecLunaMonitorRegistrationResult::ok);
    assert(manager.registerService(service) == ecLunaMonitorRegistrationResult::ok);
    assert(manager.registerService(service) == ecLunaMonitorRegistrationResult::duplicate);
    assert(manager.seal());

    uint64_t now_ms = 0U;

    uart.feed({0x00U, 0xA5U, 0x11U});
    uart.feed(frame(0x80U, 0x44U, 0x1234U, {1U, 2U, 3U}));
    while (uart.rxAvailable() != 0U) { manager.process1kHz(++now_ms); }
    assert(service.calls == 1U && service.sub == 0x44U && service.sequence == 0x1234U);
    assert((service.payload == std::vector<uint8_t>{1U, 2U, 3U}));

    auto bad = frame(0x80U, 2U, 1U, {});
    bad.back() ^= 0x80U;
    uart.feed(bad);
    uart.feed(frame(0x70U, 1U, 2U, {}));
    while (uart.rxAvailable() != 0U) { manager.process1kHz(++now_ms); }
    assert(manager.diagnostics().crc_errors == 1U);
    assert(manager.diagnostics().unknown_process == 1U);

    uart.feed(frame(0x00U, 8U, 3U, {0x78U, 0x56U, 0x34U, 0x12U, 0U, 0x80U, 7U}));
    while (uart.rxAvailable() != 0U) { manager.process1kHz(++now_ms); }
    assert(manager.hostSessionId() == 0x12345678U);
    assert(manager.isClientInterested(ecLunaMonitorProcessId::l260009, 7U));
    for (uint32_t tick = 0U; tick <= config.client_timeout_ms; ++tick)
    { manager.process1kHz(++now_ms); }
    assert(!manager.isClientInterested(ecLunaMonitorProcessId::l260009, 7U));

    const std::array<uint8_t, 2U> publication{{0xAAU, 0x55U}};
    assert(manager.tryPublish(ecLunaMonitorProcessId::l260009, 9U,
        {publication.data(), publication.size()}) == ecLunaMonitorTxResult::accepted);
    assert(uart.atomic_writes == 1U && uart.tx.size() == 12U);
    assert(cLunaMonitorManager::crc16(&uart.tx[2], 8U) ==
        static_cast<uint16_t>(uart.tx[10] | (static_cast<uint16_t>(uart.tx[11]) << 8U)));

    cAppOwner owner;
    cAppPublisher publisher;
    nsL260009::cL260009MonitorService app_service;
    assert(app_service.setup(owner, publisher));
    assert(app_service.capabilities().bits == 0x47U);
    const uint8_t temperature[] = {0xf4, 1};
    app_service.handlePacket({ecLunaMonitorProcessId::l260009, 0x14, 42, 99, {temperature, 2}});
    assert(owner.settings_commands == 1 && owner.requested_temperature == 500);
    assert(owner.settings.sequence == 42 && owner.settings.host_session == 99);
    app_service.process(0);
    assert(publisher.last_sub == 5 && publisher.bytes.size() == 26);
    assert(publisher.bytes[4] == 99 && publisher.bytes[8] == 42);
    const uint8_t invalid_temperature[] = {0xf5, 1};
    app_service.handlePacket({ecLunaMonitorProcessId::l260009, 0x14, 43, 99, {invalid_temperature, 2}});
    app_service.handlePacket({ecLunaMonitorProcessId::l260009, 0x14, 44, 99, {temperature, 1}});
    assert(owner.settings_commands == 1);
    app_service.handlePacket({ecLunaMonitorProcessId::l260009, 6, 45, 99, {nullptr, 0}});
    app_service.process(0);
    assert(publisher.last_sub == 5);
    publisher.publications = 0;
    const uint8_t port = 4U;
    app_service.handlePacket({ecLunaMonitorProcessId::l260009,
        nsL260009::MonitorSubId::activate_sensor, 1U, 0U, {&port, 1U}});
    assert(owner.commands == 1U && owner.last_port == 4U &&
        owner.last_command == nsL260009::ecL260009MonitorCommand::activate);
    app_service.handlePacket({ecLunaMonitorProcessId::l260009,
        nsL260009::MonitorSubId::set_dewpoint_override, 2U, 0U, {&port, 1U}});
    assert(owner.commands == 2U && owner.last_port == 4U &&
        owner.last_command == nsL260009::ecL260009MonitorCommand::set_dewpoint_override);
    const uint8_t bus = 2U;
    app_service.handlePacket({ecLunaMonitorProcessId::l260009,
        nsL260009::MonitorSubId::can_bus_snapshot_request, 2U, 0U, {&bus, 1U}});
    app_service.process(1U);
    assert(publisher.last_sub == nsL260009::MonitorSubId::can_bus_snapshot);
    assert(publisher.bytes.size() == 56U && publisher.bytes[0] == bus);
    app_service.handlePacket({ecLunaMonitorProcessId::l260009,
        nsL260009::MonitorSubId::sensor_snapshot_request, 2U, 0U, {&port, 1U}});
    app_service.process(10U);
    assert(publisher.publications == 2U && publisher.last_sub ==
        nsL260009::MonitorSubId::sensor_snapshot && publisher.bytes.size() == 19U);
    assert(publisher.bytes[0] == 4U && publisher.bytes[2] == 0x34U &&
        publisher.bytes[3] == 0x12U && publisher.bytes[14] == 0x78U &&
        publisher.bytes[17] == 0x12U && publisher.bytes[18] == 0xE4U);
    publisher.interested = true;
    app_service.process(125U);
    app_service.process(249U);
    assert(publisher.publications == 3U && publisher.bytes[0] == 2U);
    app_service.process(250U);
    assert(publisher.publications == 4U && publisher.bytes[0] == 3U);
    const uint8_t invalid_port = 1U;
    app_service.handlePacket({ecLunaMonitorProcessId::l260009, 0xFEU, 3U, 0U,
        {&invalid_port, 1U}});
    assert(app_service.diagnostics().invalid_packets == 3U);
    return 0;
}
