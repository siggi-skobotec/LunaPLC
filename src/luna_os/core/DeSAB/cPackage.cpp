// SPDX-License-Identifier: Apache-2.0

#include "cPackage.hpp"
#include <cstring>

namespace nsDeSAB
{
namespace
{
uint16_t readLe16(const uint8_t* data) noexcept
{
    return static_cast<uint16_t>(data[0]) |
           static_cast<uint16_t>(static_cast<uint16_t>(data[1]) << 8U);
}
uint32_t readLe32(const uint8_t* data) noexcept
{
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8U) |
           (static_cast<uint32_t>(data[2]) << 16U) |
           (static_cast<uint32_t>(data[3]) << 24U);
}
uint8_t byteOf16(uint16_t value, std::size_t byte) noexcept
{ return static_cast<uint8_t>((value >> (byte * 8U)) & 0xFFU); }
uint8_t byteOf32(uint32_t value, std::size_t byte) noexcept
{ return static_cast<uint8_t>((value >> (byte * 8U)) & 0xFFU); }
} // namespace

void cPackage::reset() noexcept { header_ = {}; }

ecPackageResult cPackage::copyContentFrom(const cPackage& source) noexcept
{
    header_ = source.header_;
    if (header_.payload_length > payload_capacity)
    {
        reset();
        return ecPackageResult::payload_overflow;
    }
    std::memcpy(payload_.data(), source.payload_.data(), header_.payload_length);
    return ecPackageResult::ok;
}

ecPackageResult cPackage::deserialize(
    const uint8_t* raw_data, std::size_t raw_size) noexcept
{
    reset();
    if (raw_data == nullptr) { return ecPackageResult::invalid_argument; }
    if (raw_size < wire_header_size + wire_crc_size)
    { return ecPackageResult::frame_too_short; }

    const uint16_t payload_length = readLe16(raw_data + 17U);
    if (payload_length > payload_capacity)
    { return ecPackageResult::payload_overflow; }
    const std::size_t expected = wire_header_size + payload_length + wire_crc_size;
    if (raw_size != expected) { return ecPackageResult::frame_size_mismatch; }

    const uint32_t supplied = readLe32(raw_data + raw_size - wire_crc_size);
    if (supplied != nsCommon::crc32c(raw_data, raw_size - wire_crc_size))
    { return ecPackageResult::crc_error; }

    sPackageHeader trusted{};
    trusted.protocol = raw_data[0];
    trusted.flags = static_cast<ecPackageFlag>(raw_data[1]);
    trusted.destination.net_id = readLe32(raw_data + 2U);
    trusted.destination.port = readLe16(raw_data + 6U);
    trusted.source.net_id = readLe32(raw_data + 8U);
    trusted.source.port = readLe16(raw_data + 12U);
    trusted.package_id = readLe16(raw_data + 14U);
    trusted.hop_count = raw_data[16U];
    trusted.payload_length = payload_length;
    header_ = trusted;
    std::memcpy(payload_.data(), raw_data + wire_header_size, payload_length);
    return ecPackageResult::ok;
}

ecPackageResult cPackage::serialize(
    uint8_t* output, std::size_t capacity, std::size_t& written) const noexcept
{
    written = 0U;
    if (output == nullptr) { return ecPackageResult::invalid_argument; }
    if (header_.payload_length > payload_capacity)
    { return ecPackageResult::payload_overflow; }
    if (capacity < serializedSize())
    { return ecPackageResult::output_buffer_too_small; }
    cSerializeCursor cursor(*this);
    uint8_t byte = 0U;
    while (cursor.next(byte)) { output[written++] = byte; }
    return ecPackageResult::ok;
}

ecPackageResult cPackage::assignPayload(const void* data, std::size_t size) noexcept
{
    header_.payload_length = 0U;
    return appendPayload(data, size);
}

ecPackageResult cPackage::appendPayload(const void* data, std::size_t size) noexcept
{
    if (data == nullptr && size != 0U) { return ecPackageResult::invalid_argument; }
    if (size > payload_capacity - header_.payload_length)
    { return ecPackageResult::payload_overflow; }
    std::memcpy(payload_.data() + header_.payload_length, data, size);
    header_.payload_length = static_cast<uint16_t>(header_.payload_length + size);
    return ecPackageResult::ok;
}

bool cPackage::hasFlag(ecPackageFlag flag) const noexcept
{
    const auto current = static_cast<uint8_t>(header_.flags);
    const auto requested = static_cast<uint8_t>(flag);
    return (current & requested) == requested;
}
void cPackage::setFlag(ecPackageFlag flag) noexcept
{ header_.flags = header_.flags | flag; }

ecPackageProfile cPackage::profile() const noexcept
{
    if (header_.protocol != desab_v1_protocol) { return ecPackageProfile::unsupported; }
    const uint8_t flags = static_cast<uint8_t>(header_.flags);
    const uint8_t ack = static_cast<uint8_t>(ecPackageFlag::acknowledge);
    const uint8_t nack = static_cast<uint8_t>(ecPackageFlag::negative_acknowledge);
    const uint8_t request = static_cast<uint8_t>(ecPackageFlag::request_ack);
    if (flags == 0U || flags == request) { return ecPackageProfile::normal; }
    if (flags == ack && header_.hop_count == 0U && header_.payload_length == 0U)
    { return ecPackageProfile::acknowledge; }
    if (flags == nack && header_.hop_count == 0U && header_.payload_length == 1U)
    { return ecPackageProfile::negative_acknowledge; }
    return ecPackageProfile::unsupported;
}

void cPackage::makeAcknowledgeFor(const cPackage& received) noexcept
{
    reset();
    header_.source = received.header_.destination;
    header_.destination = received.header_.source;
    header_.package_id = received.header_.package_id;
    header_.flags = ecPackageFlag::acknowledge;
}

bool cPackage::makeNegativeAcknowledgeFor(
    const cPackage& received, ecNackReason reason) noexcept
{
    if (reason == ecNackReason::undefined_invalid) { return false; }
    reset();
    header_.source = received.header_.destination;
    header_.destination = received.header_.source;
    header_.package_id = received.header_.package_id;
    header_.flags = ecPackageFlag::negative_acknowledge;
    const uint8_t value = static_cast<uint8_t>(reason);
    return assignPayload(&value, 1U) == ecPackageResult::ok;
}

void cPackage::cSerializeCursor::reset(const cPackage& packet) noexcept
{
    packet_ = packet.isStructurallySerializable() ? &packet : nullptr;
    position_ = 0U;
    crc_state_.reset();
    crc_ = 0U;
}
bool cPackage::cSerializeCursor::done() const noexcept
{ return packet_ == nullptr || position_ >= packet_->serializedSize(); }

uint8_t cPackage::cSerializeCursor::contentByte(std::size_t position) const noexcept
{
    const sPackageHeader& h = packet_->header_;
    switch (position)
    {
        case 0U: return h.protocol;
        case 1U: return static_cast<uint8_t>(h.flags);
        case 2U: case 3U: case 4U: case 5U:
            return byteOf32(h.destination.net_id, position - 2U);
        case 6U: case 7U: return byteOf16(h.destination.port, position - 6U);
        case 8U: case 9U: case 10U: case 11U:
            return byteOf32(h.source.net_id, position - 8U);
        case 12U: case 13U: return byteOf16(h.source.port, position - 12U);
        case 14U: case 15U: return byteOf16(h.package_id, position - 14U);
        case 16U: return h.hop_count;
        case 17U: case 18U: return byteOf16(h.payload_length, position - 17U);
        default: return packet_->payload_[position - wire_header_size];
    }
}

bool cPackage::cSerializeCursor::next(uint8_t& byte) noexcept
{
    if (done()) { return false; }
    const std::size_t content_size = wire_header_size + packet_->header_.payload_length;
    if (position_ < content_size)
    {
        byte = contentByte(position_);
        crc_state_.update(byte);
        if (position_ + 1U == content_size) { crc_ = crc_state_.value(); }
    }
    else
    {
        byte = byteOf32(crc_, position_ - content_size);
    }
    ++position_;
    return true;
}
} // namespace nsDeSAB
