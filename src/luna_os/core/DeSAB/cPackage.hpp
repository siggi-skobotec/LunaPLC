// SPDX-License-Identifier: Apache-2.0
#pragma once

/** @file cPackage.hpp Canonical transport-independent DeSAB V1 packet. */

#include "cDeSABConfig.hpp"
#include "common/hash.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace nsDeSAB
{
using tLunaNetID = uint32_t;
inline constexpr tLunaNetID desab_unassigned_id = 0x00000000U;
inline constexpr tLunaNetID desab_broadcast_id = 0xFFFFFFFFU;
inline constexpr uint16_t desab_system_port = 0U;
inline constexpr uint8_t desab_v1_protocol = 0x01U;

enum class ecPackageFlag : uint8_t
{
    none = 0x00U,
    request_ack = 1U << 0U,
    multiframe = 1U << 1U,
    broadcast = 1U << 2U,
    acknowledge = 1U << 3U,
    negative_acknowledge = 1U << 4U,
    system_message = 1U << 5U,
    bus_message = 1U << 6U,
    reserved = 1U << 7U,
};

[[nodiscard]] constexpr ecPackageFlag operator|(
    ecPackageFlag left, ecPackageFlag right) noexcept
{
    return static_cast<ecPackageFlag>(static_cast<uint8_t>(left) |
                                      static_cast<uint8_t>(right));
}

enum class ecNackReason : uint8_t
{
    undefined_invalid = 0x00U,
    protocol_not_supported = 0x01U,
    payload_or_config_incompatible = 0x02U,
    firewall_rejected = 0x03U,
    buffer_overflow = 0x04U,
};

struct sEndpoint
{
    tLunaNetID net_id = desab_unassigned_id;
    uint16_t port = 0U;
    [[nodiscard]] constexpr bool operator==(const sEndpoint& other) const noexcept
    { return net_id == other.net_id && port == other.port; }
    [[nodiscard]] constexpr bool operator!=(const sEndpoint& other) const noexcept
    { return !(*this == other); }
};

struct sPackageHeader
{
    uint8_t protocol = desab_v1_protocol;
    ecPackageFlag flags = ecPackageFlag::none;
    sEndpoint destination{};
    sEndpoint source{};
    uint16_t package_id = 0U;
    uint8_t hop_count = 0U;
    uint16_t payload_length = 0U;
};

enum class ecPackageResult : uint8_t
{
    ok = 0,
    invalid_argument,
    frame_too_short,
    frame_size_mismatch,
    payload_overflow,
    crc_error,
    output_buffer_too_small,
};

enum class ecPackageProfile : uint8_t
{
    normal = 0,
    acknowledge,
    negative_acknowledge,
    unsupported,
};

class cPackage final
{
public:
    static constexpr std::size_t wire_header_size = 19U;
    static constexpr std::size_t wire_crc_size = 4U;
    static constexpr std::size_t payload_capacity = config::max_payload;
    static constexpr std::size_t max_serialized_size =
        wire_header_size + payload_capacity + wire_crc_size;

    class cSerializeCursor final
    {
    public:
        cSerializeCursor() noexcept = default;
        explicit cSerializeCursor(const cPackage& packet) noexcept { reset(packet); }
        void reset(const cPackage& packet) noexcept;
        [[nodiscard]] bool next(uint8_t& byte) noexcept;
        [[nodiscard]] bool done() const noexcept;
        [[nodiscard]] std::size_t position() const noexcept { return position_; }
    private:
        [[nodiscard]] uint8_t contentByte(std::size_t position) const noexcept;
        const cPackage* packet_ = nullptr;
        std::size_t position_ = 0U;
        nsCommon::cCrc32c crc_state_{};
        uint32_t crc_ = 0U;
    };

    cPackage() noexcept = default;
    cPackage(const cPackage&) = delete;
    cPackage& operator=(const cPackage&) = delete;

    void reset() noexcept;
    [[nodiscard]] ecPackageResult copyContentFrom(const cPackage& source) noexcept;
    [[nodiscard]] ecPackageResult deserialize(
        const uint8_t* raw_data, std::size_t raw_size) noexcept;
    [[nodiscard]] ecPackageResult serialize(
        uint8_t* output, std::size_t capacity, std::size_t& written) const noexcept;
    [[nodiscard]] ecPackageResult assignPayload(
        const void* data, std::size_t size) noexcept;
    [[nodiscard]] ecPackageResult appendPayload(
        const void* data, std::size_t size) noexcept;

    [[nodiscard]] const sPackageHeader& header() const noexcept { return header_; }
    [[nodiscard]] sPackageHeader& headerForConstruction() noexcept { return header_; }
    [[nodiscard]] const uint8_t* payloadData() const noexcept { return payload_.data(); }
    [[nodiscard]] uint16_t payloadSize() const noexcept { return header_.payload_length; }
    [[nodiscard]] bool isStructurallySerializable() const noexcept
    { return header_.payload_length <= payload_capacity; }
    [[nodiscard]] std::size_t serializedSize() const noexcept
    { return wire_header_size + header_.payload_length + wire_crc_size; }

    [[nodiscard]] bool hasFlag(ecPackageFlag flag) const noexcept;
    void setFlag(ecPackageFlag flag) noexcept;
    void clearFlags() noexcept { header_.flags = ecPackageFlag::none; }
    [[nodiscard]] ecPackageProfile profile() const noexcept;
    [[nodiscard]] bool hopCountAccepted(
        uint8_t limit = config::hop_count_limit) const noexcept
    { return header_.hop_count < limit; }

    void makeAcknowledgeFor(const cPackage& received) noexcept;
    [[nodiscard]] bool makeNegativeAcknowledgeFor(
        const cPackage& received, ecNackReason reason) noexcept;

private:
    sPackageHeader header_{};
    std::array<uint8_t, payload_capacity> payload_{};
};
} // namespace nsDeSAB
