// SPDX-License-Identifier: Apache-2.0

#include "luna_os/core/DeSAB/cLunaNet.hpp"
#include "luna_os/core/DeSAB/cDeSAB_UART_Device.hpp"
#include "luna_os/core/DeSAB/cLunaNetContainer.hpp"
#include "luna_os/core/cLunaNamespace/cLunaNamespace.hpp"
#include "common/hash.hpp"
#include "luna_os/core/cBuffer.tpp"

#include <array>
#include <cassert>
#include <cstring>

namespace
{
using namespace nsDeSAB;

class cErrorSink final : public vDeSABErrorSink
{
public:
    void reportDeSABError(ecDeSABSeverity severity, ecDeSABError error, uint32_t detail) noexcept override
    { last_severity = severity; last_error = error; last_detail = detail; ++count; }
    ecDeSABSeverity last_severity = ecDeSABSeverity::warning;
    ecDeSABError last_error = ecDeSABError::received_nack;
    uint32_t last_detail = 0U;
    uint32_t count = 0U;
};

class cFakeTransport final : public vDeSABTransport
{
public:
    explicit cFakeTransport(uint16_t instance) noexcept : instance_(instance) {}
    ecDeSABTransportSubmitResult submit(const cPackage& packet) noexcept override
    {
        if (active_ != nullptr) { return ecDeSABTransportSubmitResult::busy; }
        active_ = &packet;
        ++submit_count;
        return ecDeSABTransportSubmitResult::accepted;
    }
    void process(vDeSABTransportEvents& events) noexcept override
    {
        if (rx_size_ != 0U)
        {
            const std::size_t size = rx_size_;
            rx_size_ = 0U;
            events.onDeSABFrame(*this, rx_.data(), size);
        }
        if (complete_ && active_ != nullptr)
        {
            const cPackage* packet = active_;
            active_ = nullptr;
            complete_ = false;
            events.onDeSABTransmitComplete(*this, *packet, complete_success_);
        }
    }
    bool isOperational() const noexcept override { return true; }
    uint16_t hardwareInstance() const noexcept override { return instance_; }
    const sDeSABTransportDiagnostics& diagnostics() const noexcept override { return diagnostics_; }
    sDeSABTransportDiagnostics& diagnosticsForOwner() noexcept override { return diagnostics_; }
    void complete(bool success = true) noexcept { complete_success_ = success; complete_ = true; }
    void inject(const cPackage& packet) noexcept
    {
        assert(packet.serialize(rx_.data(), rx_.size(), rx_size_) == ecPackageResult::ok);
    }
    const cPackage* active() const noexcept { return active_; }
    std::size_t submit_count = 0U;
private:
    uint16_t instance_;
    const cPackage* active_ = nullptr;
    bool complete_ = false;
    bool complete_success_ = true;
    std::array<uint8_t, cPackage::max_serialized_size> rx_{};
    std::size_t rx_size_ = 0U;
    sDeSABTransportDiagnostics diagnostics_{};
};

class cService final : public vDeSABReceiveService
{
public:
    ecDeSABReceiveResult receive(const cPackage& packet, cDeSABReplyToken token) noexcept override
    {
        last_token = token;
        if (next_result != ecDeSABReceiveResult::accepted) { return next_result; }
        assert(storage.copyContentFrom(packet) == ecPackageResult::ok);
        ++received;
        return ecDeSABReceiveResult::accepted;
    }
    cPackage storage{};
    cDeSABReplyToken last_token{};
    ecDeSABReceiveResult next_result = ecDeSABReceiveResult::accepted;
    uint32_t received = 0U;
};

class cFakeUART final : public nsLunaPLC::nsCommunicationBuffer::vUARTByteChannel
{
public:
    bool isBooked() const noexcept override { return booked; }
    std::size_t rxAvailable() const noexcept override { return rx_size - rx_position; }
    bool readByte(uint8_t& byte) noexcept override
    {
        if (rx_position == rx_size) { return false; }
        byte = rx[rx_position++];
        return true;
    }
    std::size_t txAvailable() const noexcept override { return tx.size() - tx_size; }
    bool writeByte(uint8_t byte) noexcept override
    {
        if (tx_size == tx.size()) { return false; }
        tx[tx_size++] = byte;
        ++diagnostics.tx_bytes;
        return true;
    }
    nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult tryWrite(
        const uint8_t* data, std::size_t size) noexcept override
    {
        if (data == nullptr && size != 0U)
        { return nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult::invalid; }
        if (size > txAvailable())
        { return nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult::no_space; }
        for (std::size_t index = 0U; index < size; ++index)
        { tx[tx_size++] = data[index]; }
        diagnostics.tx_bytes += static_cast<uint32_t>(size);
        return nsLunaPLC::nsCommunicationBuffer::ecUARTAtomicWriteResult::accepted;
    }
    void kickTx() noexcept override {}
    bool physicalTxComplete() noexcept override { return physical_complete; }
    nsLunaPLC::nsCommunicationBuffer::sUARTDiagnostics diagnosticsSnapshot() const noexcept override
    { return diagnostics; }
    void feed(uint8_t byte) noexcept
    {
        assert(rx_size < rx.size());
        rx[rx_size++] = byte;
        ++diagnostics.rx_bytes;
    }
    void clearRx() noexcept { rx_size = 0U; rx_position = 0U; }
    bool booked = true;
    bool physical_complete = false;
    std::array<uint8_t, 512U> rx{};
    std::size_t rx_size = 0U;
    std::size_t rx_position = 0U;
    std::array<uint8_t, 512U> tx{};
    std::size_t tx_size = 0U;
    nsLunaPLC::nsCommunicationBuffer::sUARTDiagnostics diagnostics{};
};

class cTransportEvents final : public vDeSABTransportEvents
{
public:
    void onDeSABFrame(vDeSABTransport&, const uint8_t* bytes, std::size_t size) noexcept override
    {
        assert(size <= frame.size());
        std::memcpy(frame.data(), bytes, size);
        frame_size = size;
        ++frames;
    }
    void onDeSABTransmitComplete(vDeSABTransport&, const cPackage& packet, bool success) noexcept override
    { completed = &packet; completion_success = success; ++completions; }
    std::array<uint8_t, cPackage::max_serialized_size> frame{};
    std::size_t frame_size = 0U;
    std::size_t frames = 0U;
    const cPackage* completed = nullptr;
    bool completion_success = false;
    std::size_t completions = 0U;
};

sLunaNetSetup setup() noexcept
{
    return {0x1001U, 2U, 2U, 3U, 4U, 1U, 3U, 1U};
}

void testCrcAndPacketWire()
{
    static_assert(static_cast<uint8_t>(ecNackReason::undefined_invalid) == 0x00U);
    static_assert(static_cast<uint8_t>(ecNackReason::protocol_not_supported) == 0x01U);
    static_assert(static_cast<uint8_t>(ecNackReason::payload_or_config_incompatible) == 0x02U);
    static_assert(static_cast<uint8_t>(ecNackReason::firewall_rejected) == 0x03U);
    static_assert(static_cast<uint8_t>(ecNackReason::buffer_overflow) == 0x04U);
    static constexpr uint8_t check[] = {'1','2','3','4','5','6','7','8','9'};
    assert(nsCommon::crc32c(check, sizeof(check)) == 0xE3069283U);

    cPackage packet;
    auto& header = packet.headerForConstruction();
    header.destination = {0x11223344U, 0x5566U};
    header.source = {0x778899AAU, 0xBBCDU};
    header.package_id = 0x1234U;
    header.hop_count = 2U;
    packet.setFlag(ecPackageFlag::request_ack);
    const uint8_t payload[] = {0x00U, 0xAAU, 0x55U, 0x0FU, 0xA5U};
    assert(packet.assignPayload(payload, sizeof(payload)) == ecPackageResult::ok);

    std::array<uint8_t, cPackage::max_serialized_size> raw{};
    std::size_t size = 0U;
    assert(packet.serialize(raw.data(), raw.size(), size) == ecPackageResult::ok);
    const std::array<uint8_t, 19U> expected_header = {
        0x01U,0x01U,0x44U,0x33U,0x22U,0x11U,0x66U,0x55U,
        0xAAU,0x99U,0x88U,0x77U,0xCDU,0xBBU,0x34U,0x12U,
        0x02U,0x05U,0x00U};
    assert(std::memcmp(raw.data(), expected_header.data(), expected_header.size()) == 0);
    assert(size == 28U);
    assert(raw[size - 4U] == 0x3BU && raw[size - 3U] == 0xCEU &&
           raw[size - 2U] == 0x77U && raw[size - 1U] == 0x23U);

    cPackage::cSerializeCursor cursor(packet);
    std::size_t index = 0U;
    uint8_t byte = 0U;
    while (cursor.next(byte)) { assert(byte == raw[index++]); }
    assert(index == size && cursor.done());

    cPackage decoded;
    assert(decoded.deserialize(raw.data(), size) == ecPackageResult::ok);
    assert(decoded.header().destination == header.destination);
    assert(decoded.payloadSize() == sizeof(payload));
    raw[3] ^= 1U;
    assert(decoded.deserialize(raw.data(), size) == ecPackageResult::crc_error);
    assert(decoded.header().source.net_id == desab_unassigned_id);

    cPackage ack;
    ack.makeAcknowledgeFor(packet);
    assert(ack.profile() == ecPackageProfile::acknowledge);
    assert(ack.header().destination == packet.header().source);
    cPackage nack;
    assert(nack.makeNegativeAcknowledgeFor(packet, ecNackReason::buffer_overflow));
    assert(nack.profile() == ecPackageProfile::negative_acknowledge);
    assert(!nack.makeNegativeAcknowledgeFor(packet, ecNackReason::undefined_invalid));

    packet.setFlag(ecPackageFlag::broadcast);
    assert(packet.profile() == ecPackageProfile::unsupported);
    packet.clearFlags();
    packet.setFlag(ecPackageFlag::system_message);
    assert(packet.profile() == ecPackageProfile::unsupported);
    packet.clearFlags();
    packet.setFlag(ecPackageFlag::reserved);
    assert(packet.profile() == ecPackageProfile::unsupported);
    packet.headerForConstruction().hop_count = config::hop_count_limit;
    assert(!packet.hopCountAccepted());

    std::array<uint8_t, cPackage::payload_capacity> maximum{};
    cPackage maximum_packet;
    assert(maximum_packet.assignPayload(maximum.data(), maximum.size()) == ecPackageResult::ok);
    assert(maximum_packet.serializedSize() == cPackage::max_serialized_size);
    assert(maximum_packet.appendPayload(payload, 1U) == ecPackageResult::payload_overflow);

    maximum_packet.headerForConstruction().payload_length =
        static_cast<uint16_t>(cPackage::payload_capacity + 1U);
    cPackage::cSerializeCursor invalid_cursor(maximum_packet);
    assert(invalid_cursor.done() && !invalid_cursor.next(byte));
    assert(maximum_packet.serialize(raw.data(), raw.size(), size) ==
           ecPackageResult::payload_overflow);
}

void testSpscRingWrapAndExhaustion()
{
    std::array<uint8_t, 4U> storage{};
    cBuffer<uint8_t> ring;
    assert(ring.setup(storage.size(), storage.data()));
    assert(ring.push(1U) && ring.push(2U) && ring.push(3U));
    assert(!ring.push(4U));
    uint8_t value = 0U;
    assert(ring.pop(value) && value == 1U);
    assert(ring.push(4U));
    assert(ring.pop(value) && value == 2U);
    assert(ring.pop(value) && value == 3U);
    assert(ring.pop(value) && value == 4U);
    assert(!ring.pop(value));
}

void testNetworkPoolTransactionsAndReceive()
{
    cErrorSink errors;
    cLunaNet network;
    assert(network.configure(setup(), &errors) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network.createTransport(transport, 7U) == ecLunaNetResult::ok);
    assert(network.addPeer("sensor", 0x2002U) == ecLunaNetResult::ok);
    assert(network.addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    cService service;
    assert(network.bindService(42U, service) == ecLunaNetResult::ok);
    const cDeSABAddressToken* token = nullptr;
    assert(network.createAddressToken("sensor", 17U, token) == ecLunaNetResult::ok);
    assert(token->peerNetId() == 0x2002U && std::strcmp(token->peerName(), "sensor") == 0);
    assert(network.up() == ecLunaNetResult::ok);
    assert(network.enterOnline() == ecLunaNetResult::ok);

    {
        cLunaNet::cTxReservation abandoned;
        assert(network.reserveApplicationTx(abandoned) == ecLunaNetResult::ok);
        assert(network.diagnostics().tx_pool_current_use == 1U);
    }
    assert(network.diagnostics().tx_pool_current_use == 0U);

    cLunaNet::cTxReservation first;
    cLunaNet::cTxReservation second;
    cLunaNet::cTxReservation exhausted;
    assert(network.reserveApplicationTx(first) == ecLunaNetResult::ok);
    assert(network.reserveApplicationTx(second) == ecLunaNetResult::ok);
    assert(network.reserveApplicationTx(exhausted) == ecLunaNetResult::application_tx_exhausted);
    second.cancel();
    const uint8_t value = 9U;
    assert(first.packet()->assignPayload(&value, 1U) == ecPackageResult::ok);
    assert(first.commit(*token, 23U, true) == ecLunaNetResult::ok);
    network.process1kHz(1U);
    assert(transport->active() != nullptr);
    const uint16_t id = transport->active()->header().package_id;
    transport->complete();
    network.process1kHz(2U);

    cPackage ack;
    auto& ah = ack.headerForConstruction();
    ah.source = {0x2002U, 17U};
    ah.destination = {0x1001U, 23U};
    ah.package_id = id;
    ah.flags = ecPackageFlag::acknowledge;
    transport->inject(ack);
    network.process1kHz(3U);
    assert(network.diagnostics().ack_received == 1U);
    assert(network.diagnostics().application_acknowledged == 1U);
    assert(network.diagnostics().consecutive_application_acknowledged == 1U);
    assert(network.diagnostics().consecutive_application_delivery_failed == 0U);
    assert(network.diagnostics().tx_pool_current_use == 0U);

    cLunaNet::cTxReservation timeout;
    assert(network.reserveApplicationTx(timeout) == ecLunaNetResult::ok);
    assert(timeout.commit(*token, 23U, true) == ecLunaNetResult::ok);
    network.process1kHz(10U);
    const uint16_t timeout_id = transport->active()->header().package_id;
    transport->complete();
    network.process1kHz(11U);
    network.process1kHz(1011U);
    assert(network.diagnostics().timeout == 1U);
    assert(network.diagnostics().retry == 1U);
    network.process1kHz(1012U);
    assert(transport->active() != nullptr);
    assert(transport->active()->header().package_id == timeout_id);
    transport->complete();
    network.process1kHz(1013U);

    cPackage incoming;
    auto& ih = incoming.headerForConstruction();
    ih.source = {0x2002U, 88U};
    ih.destination = {0x1001U, 42U};
    ih.package_id = 55U;
    ih.flags = ecPackageFlag::request_ack;
    assert(incoming.assignPayload(&value, 1U) == ecPackageResult::ok);
    transport->inject(incoming);
    network.process1kHz(1014U);
    assert(service.received == 1U);
    assert(service.last_token.receivedPackageId() == 55U);
    assert(network.diagnostics().ack_generated == 1U);
    assert(transport->active() != nullptr); // immediate ACK uses the control reserve
    transport->complete();
    network.process1kHz(1015U);

    cLunaNet::cTxReservation reply;
    assert(network.reserveApplicationTx(reply) == ecLunaNetResult::ok);
    assert(reply.packet()->assignPayload(&value, 1U) == ecPackageResult::ok);
    assert(reply.commitReply(service.last_token, false) == ecLunaNetResult::ok);
    network.process1kHz(1016U);
    assert(transport->active() != nullptr);
    assert(transport->active()->header().package_id != 55U);
    assert((transport->active()->header().destination == sEndpoint{0x2002U, 88U}));
    assert((transport->active()->header().source == sEndpoint{0x1001U, 42U}));
    transport->complete();
    network.process1kHz(1017U);
}

void testRetryLimitAndFinalDeliveryError()
{
    cErrorSink errors;
    cLunaNet network;
    assert(network.configure(setup(), &errors) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network.createTransport(transport, 13U) == ecLunaNetResult::ok);
    assert(network.addPeer("peer", 0x2002U) == ecLunaNetResult::ok);
    assert(network.addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    const cDeSABAddressToken* token = nullptr;
    assert(network.createAddressToken("peer", 17U, token) == ecLunaNetResult::ok);
    assert(network.up() == ecLunaNetResult::ok);
    assert(network.enterOnline() == ecLunaNetResult::ok);

    cLunaNet::cTxReservation reservation;
    assert(network.reserveApplicationTx(reservation) == ecLunaNetResult::ok);
    assert(reservation.commit(*token, 23U, true) == ecLunaNetResult::ok);
    network.process1kHz(0U);
    const uint16_t id = transport->active()->header().package_id;
    transport->complete();
    network.process1kHz(1U);

    uint32_t deadline = 1U + config::ack_timeout_ms;
    for (uint8_t retry = 0U; retry < config::max_retries; ++retry)
    {
        network.process1kHz(deadline);
        assert(transport->active() != nullptr);
        assert(transport->active()->header().package_id == id);
        transport->complete();
        network.process1kHz(deadline + 1U);
        deadline += config::ack_timeout_ms + 1U;
    }
    network.process1kHz(deadline);
    assert(network.diagnostics().timeout == config::max_retries + 1U);
    assert(network.diagnostics().retry == config::max_retries);
    assert(network.diagnostics().tx_pool_current_use == 0U);
    assert(network.diagnostics().application_delivery_failed == 1U);
    assert(network.diagnostics().consecutive_application_delivery_failed == 1U);
    assert(network.diagnostics().consecutive_application_acknowledged == 0U);
    assert(errors.last_error == ecDeSABError::delivery_failed);
    assert(errors.last_detail == id);
}

void testAggregatedPeerUnavailabilityPolicy()
{
    cErrorSink errors;
    cLunaNet network;
    sLunaNetSetup aggregate_setup = setup();
    aggregate_setup.operational_error_policy =
        ecDeSABOperationalErrorPolicy::aggregate_peer_unavailability;
    assert(network.configure(aggregate_setup, &errors) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network.createTransport(transport, 14U) == ecLunaNetResult::ok);
    assert(network.addPeer("peer", 0x2002U) == ecLunaNetResult::ok);
    assert(network.addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    const cDeSABAddressToken* token = nullptr;
    assert(network.createAddressToken("peer", 17U, token) == ecLunaNetResult::ok);
    assert(network.up() == ecLunaNetResult::ok);
    assert(network.enterOnline() == ecLunaNetResult::ok);

    cLunaNet::cTxReservation reservation;
    assert(network.reserveApplicationTx(reservation) == ecLunaNetResult::ok);
    assert(reservation.commit(*token, 23U, true) == ecLunaNetResult::ok);
    network.process1kHz(0U);
    transport->complete();
    network.process1kHz(1U);

    uint32_t deadline = 1U + config::ack_timeout_ms;
    for (uint8_t retry = 0U; retry < config::max_retries; ++retry)
    {
        network.process1kHz(deadline);
        transport->complete();
        network.process1kHz(deadline + 1U);
        deadline += config::ack_timeout_ms + 1U;
    }
    network.process1kHz(deadline);
    assert(network.diagnostics().application_delivery_failed == 1U);
    assert(network.diagnostics().consecutive_application_delivery_failed == 1U);
    assert(errors.count == 0U);

    cLunaNet::cTxReservation one;
    cLunaNet::cTxReservation two;
    cLunaNet::cTxReservation exhausted;
    assert(network.reserveApplicationTx(one) == ecLunaNetResult::ok);
    assert(network.reserveApplicationTx(two) == ecLunaNetResult::ok);
    assert(network.reserveApplicationTx(exhausted) ==
           ecLunaNetResult::application_tx_exhausted);
    assert(network.diagnostics().tx_pool_exhausted == 1U);
    assert(errors.count == 0U);
}

void testNackRetryAndMalformedControls()
{
    cErrorSink errors;
    cLunaNet network;
    assert(network.configure(setup(), &errors) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network.createTransport(transport, 9U) == ecLunaNetResult::ok);
    assert(network.addPeer("peer", 0x2002U) == ecLunaNetResult::ok);
    assert(network.addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    const cDeSABAddressToken* token = nullptr;
    assert(network.createAddressToken("peer", 17U, token) == ecLunaNetResult::ok);
    assert(network.up() == ecLunaNetResult::ok);
    assert(network.enterOnline() == ecLunaNetResult::ok);

    cLunaNet::cTxReservation reservation;
    assert(network.reserveApplicationTx(reservation) == ecLunaNetResult::ok);
    assert(reservation.commit(*token, 23U, true) == ecLunaNetResult::ok);
    network.process1kHz(1U);
    const uint16_t id = transport->active()->header().package_id;
    transport->complete();
    network.process1kHz(2U);

    cPackage nack;
    auto& nh = nack.headerForConstruction();
    nh.source = {0x2002U, 17U};
    nh.destination = {0x1001U, 23U};
    nh.package_id = id;
    nh.flags = ecPackageFlag::negative_acknowledge;
    const uint8_t overflow = static_cast<uint8_t>(ecNackReason::buffer_overflow);
    assert(nack.assignPayload(&overflow, 1U) == ecPackageResult::ok);
    transport->inject(nack);
    network.process1kHz(3U);
    assert(network.diagnostics().nack_received == 1U);
    assert(network.diagnostics().retry == 1U);
    assert(transport->active() != nullptr);
    assert(transport->active()->header().package_id == id);
    transport->complete();
    network.process1kHz(4U);

    const uint8_t firewall = static_cast<uint8_t>(ecNackReason::firewall_rejected);
    assert(nack.assignPayload(&firewall, 1U) == ecPackageResult::ok);
    transport->inject(nack);
    network.process1kHz(5U);
    assert(network.diagnostics().nack_received == 2U);
    assert(network.diagnostics().tx_pool_current_use == 0U);
    assert(errors.last_error == ecDeSABError::delivery_failed);

    cPackage late_ack;
    auto& lh = late_ack.headerForConstruction();
    lh.source = {0x2002U, 17U};
    lh.destination = {0x1001U, 23U};
    lh.package_id = id;
    lh.flags = ecPackageFlag::acknowledge;
    transport->inject(late_ack);
    network.process1kHz(6U);
    assert(network.diagnostics().unexpected_response == 1U);

    lh.flags = ecPackageFlag::acknowledge | ecPackageFlag::negative_acknowledge;
    transport->inject(late_ack);
    network.process1kHz(7U);
    assert(network.diagnostics().malformed_control == 1U);
    assert(network.diagnostics().profile_rejected == 1U);
}

void testAdmissionDiagnosticsAndControlPriority()
{
    cErrorSink errors;
    cLunaNet network;
    assert(network.configure(setup(), &errors) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network.createTransport(transport, 11U) == ecLunaNetResult::ok);
    assert(network.addPeer("peer", 0x2002U) == ecLunaNetResult::ok);
    assert(network.addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    cService service;
    assert(network.bindService(42U, service) == ecLunaNetResult::ok);
    const cDeSABAddressToken* token = nullptr;
    assert(network.createAddressToken("peer", 9U, token) == ecLunaNetResult::ok);
    assert(network.up() == ecLunaNetResult::ok);
    assert(network.enterOnline() == ecLunaNetResult::ok);

    cLunaNet::cTxReservation application;
    assert(network.reserveApplicationTx(application) == ecLunaNetResult::ok);
    assert(application.commit(*token, 8U, false) == ecLunaNetResult::ok);

    cPackage incoming;
    auto& header = incoming.headerForConstruction();
    header.source = {0x2002U, 5U};
    header.destination = {0x1001U, 42U};
    header.package_id = 44U;
    header.flags = ecPackageFlag::request_ack;
    transport->inject(incoming);
    network.process1kHz(1U);
    assert(transport->active() != nullptr);
    assert(transport->active()->profile() == ecPackageProfile::acknowledge);
    transport->complete();
    network.process1kHz(2U);
    assert(transport->active() != nullptr);
    assert(transport->active()->profile() == ecPackageProfile::normal);
    transport->complete();
    network.process1kHz(3U);

    header.flags = ecPackageFlag::system_message;
    transport->inject(incoming);
    network.process1kHz(4U);
    assert(network.diagnostics().profile_rejected == 1U);
    assert(errors.last_error == ecDeSABError::profile_unsupported);

    header.flags = ecPackageFlag::none;
    header.hop_count = config::hop_count_limit;
    transport->inject(incoming);
    network.process1kHz(5U);
    assert(network.diagnostics().hop_limit_rejected == 1U);
    assert(errors.last_error == ecDeSABError::hop_limit);

    header.hop_count = 0U;
    header.source.net_id = 0x3003U;
    transport->inject(incoming);
    network.process1kHz(6U);
    assert(network.diagnostics().unknown_source == 1U);
    assert(network.diagnostics().packet_rejected == 3U);
}

void testControlReserveAndServiceOverflow()
{
    cErrorSink errors;
    cLunaNet network;
    assert(network.configure(setup(), &errors) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network.createTransport(transport, 10U) == ecLunaNetResult::ok);
    assert(network.addPeer("peer", 0x2002U) == ecLunaNetResult::ok);
    assert(network.addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    cService service;
    assert(network.bindService(42U, service) == ecLunaNetResult::ok);
    assert(network.up() == ecLunaNetResult::ok);
    assert(network.enterOnline() == ecLunaNetResult::ok);

    cLunaNet::cTxReservation application_one;
    cLunaNet::cTxReservation application_two;
    assert(network.reserveApplicationTx(application_one) == ecLunaNetResult::ok);
    assert(network.reserveApplicationTx(application_two) == ecLunaNetResult::ok);

    cPackage incoming;
    auto& header = incoming.headerForConstruction();
    header.source = {0x2002U, 5U};
    header.destination = {0x1001U, 42U};
    header.package_id = 1U;
    header.flags = ecPackageFlag::request_ack;
    transport->inject(incoming);
    network.process1kHz(1U);
    assert(network.diagnostics().ack_generated == 1U);
    assert(network.diagnostics().tx_pool_current_use == 3U);
    assert(transport->active() != nullptr);

    header.package_id = 2U;
    transport->inject(incoming);
    network.process1kHz(2U);
    assert(network.diagnostics().control_tx_exhausted == 1U);
    assert(errors.last_error == ecDeSABError::control_tx_exhausted);
    application_one.cancel();
    application_two.cancel();
    transport->complete();
    network.process1kHz(3U);

    service.next_result = ecDeSABReceiveResult::buffer_overflow;
    header.flags = ecPackageFlag::none;
    header.package_id = 3U;
    transport->inject(incoming);
    network.process1kHz(4U);
    assert(network.diagnostics().service_overflow == 1U);
    assert(errors.last_error == ecDeSABError::service_overflow);
}

void testUartTransportStateMachine()
{
    cErrorSink errors;
    cFakeUART tx_uart;
    cDeSAB_UART_Device sender(tx_uart, 7U, cPackage::max_serialized_size, &errors);
    cTransportEvents tx_events;
    cPackage packet;
    auto& header = packet.headerForConstruction();
    header.source = {0x1001U, 1U};
    header.destination = {0x2002U, 2U};
    const uint8_t special[] = {0xAAU, 0x55U, 0x0FU, 0xA5U, 0x00U, 0xFFU};
    assert(packet.assignPayload(special, sizeof(special)) == ecPackageResult::ok);
    assert(sender.submit(packet) == ecDeSABTransportSubmitResult::accepted);
    for (std::size_t tick = 0U; tick < 8U; ++tick) { sender.process(tx_events); }
    assert(tx_events.completions == 0U);
    assert(tx_uart.tx_size > packet.serializedSize());
    assert(tx_uart.tx[0] == 0xA5U && tx_uart.tx[1] == 0xA1U);
    assert(tx_uart.tx[tx_uart.tx_size - 2U] == 0xA5U &&
           tx_uart.tx[tx_uart.tx_size - 1U] == 0xAAU);
    const auto contains_pair = [&tx_uart](uint8_t second) {
        for (std::size_t index = 1U; index < tx_uart.tx_size; ++index)
        { if (tx_uart.tx[index - 1U] == 0xA5U && tx_uart.tx[index] == second) { return true; } }
        return false;
    };
    assert(contains_pair(0xA2U));
    assert(contains_pair(0xA3U));
    assert(contains_pair(0xA4U));
    assert(contains_pair(0xA5U));
    tx_uart.physical_complete = true;
    sender.process(tx_events);
    assert(tx_events.completions == 1U && tx_events.completed == &packet);

    cFakeUART rx_uart;
    cDeSAB_UART_Device receiver(rx_uart, 8U, cPackage::max_serialized_size, &errors);
    cTransportEvents rx_events;
    for (std::size_t index = 0U; index < tx_uart.tx_size; ++index)
    {
        rx_uart.feed(tx_uart.tx[index]);
        receiver.process(rx_events);
    }
    assert(rx_events.frames == 1U);
    cPackage decoded;
    assert(decoded.deserialize(rx_events.frame.data(), rx_events.frame_size) == ecPackageResult::ok);
    assert(decoded.payloadSize() == sizeof(special));
    assert(std::memcmp(decoded.payloadData(), special, sizeof(special)) == 0);

    rx_uart.clearRx();
    const uint8_t resync[] = {
        0xA5U,0xA1U, static_cast<uint8_t>(0x11U ^ 0xAAU),
        0xA5U,0xA1U, static_cast<uint8_t>(0x22U ^ 0xAAU),
        0xA5U,0xA0U,
        0xA5U,0xA1U,0xA5U,0x99U,
    };
    for (uint8_t byte : resync) { rx_uart.feed(byte); }
    receiver.process(rx_events);
    assert(receiver.diagnostics().resync_event == 1U);
    assert(receiver.diagnostics().aborted_frame == 1U);
    assert(receiver.diagnostics().frame_error >= 2U);

    rx_uart.clearRx();
    rx_uart.feed(0xA5U); rx_uart.feed(0xA1U);
    for (std::size_t index = 0U; index <= cPackage::max_serialized_size; ++index)
    { rx_uart.feed(static_cast<uint8_t>(0x01U ^ 0xAAU)); }
    while (rx_uart.rxAvailable() != 0U) { receiver.process(rx_events); }
    assert(receiver.diagnostics().oversize_frame == 1U);

    ++rx_uart.diagnostics.line_errors;
    receiver.process(rx_events);
    assert(errors.last_error == ecDeSABError::uart_line_error);
    ++rx_uart.diagnostics.rx_overruns;
    receiver.process(rx_events);
    assert(receiver.diagnostics().uart_rx_overrun == 1U);
    assert(errors.last_error == ecDeSABError::uart_line_error);
}

void testNetworkNamespaceDelegation()
{
    cLunaNetContainer container;
    assert(container.configure(2U) == ecLunaNetResult::ok);
    cLunaNet* network = nullptr;
    assert(container.createNetwork("main", setup(), network) == ecLunaNetResult::ok);
    cFakeTransport* transport = nullptr;
    assert(network->createTransport(transport, 12U) == ecLunaNetResult::ok);
    assert(network->addPeer("peer", 0x2002U) == ecLunaNetResult::ok);
    assert(network->addPeer("peer", 0x3003U) == ecLunaNetResult::duplicate);
    assert(network->addRoute(0x2002U, *transport) == ecLunaNetResult::ok);
    assert(network->addRoute(0x2002U, *transport) == ecLunaNetResult::duplicate);
    nsLunaPLC::cLunaNamespace luna_namespace;
    assert(luna_namespace.appendPath("/net", container) ==
           nsLunaPLC::ecLunaNamespaceResult::ok);
    cLunaNet* resolved = nullptr;
    assert(luna_namespace.getPath("/net/main", resolved) ==
           nsLunaPLC::ecLunaNamespaceResult::ok);
    assert(resolved == network);
    resolved = nullptr;
    assert(luna_namespace.getPath("/net/default", resolved) ==
           nsLunaPLC::ecLunaNamespaceResult::ok);
    assert(resolved == network);
    assert(container.setDefault(nullptr) == ecLunaNetResult::invalid_argument);
    assert(container.seal() == ecLunaNetResult::ok);
    assert(network->state() == ecLunaNetState::armed);
    cLunaNet* rejected = nullptr;
    assert(container.createNetwork("late", setup(), rejected) == ecLunaNetResult::invalid_state);
    assert(network->addPeer("late", 0x3003U) == ecLunaNetResult::invalid_state);
    cLunaNet::cTxReservation armed_reservation;
    assert(network->reserveApplicationTx(armed_reservation) == ecLunaNetResult::ok);
    armed_reservation.cancel();
    assert(container.enterOnline() == ecLunaNetResult::ok);
    assert(network->state() == ecLunaNetState::online);
}
} // namespace

int main()
{
    testCrcAndPacketWire();
    testSpscRingWrapAndExhaustion();
    testNetworkPoolTransactionsAndReceive();
    testRetryLimitAndFinalDeliveryError();
    testAggregatedPeerUnavailabilityPolicy();
    testNackRetryAndMalformedControls();
    testControlReserveAndServiceOverflow();
    testAdmissionDiagnosticsAndControlPriority();
    testUartTransportStateMachine();
    testNetworkNamespaceDelegation();
    return 0;
}
