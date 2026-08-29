// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cPackage.hpp"

#include <cstddef>
#include <cstdint>

namespace nsDeSAB
{
class cLunaNet;

class cDeSABReplyToken final
{
public:
    constexpr cDeSABReplyToken() noexcept = default;
    [[nodiscard]] constexpr bool valid() const noexcept { return network_ != nullptr; }
    [[nodiscard]] constexpr uint16_t receivedPackageId() const noexcept { return package_id_; }
    [[nodiscard]] constexpr uint16_t destinationPort() const noexcept { return remote_port_; }
    [[nodiscard]] constexpr uint16_t sourcePort() const noexcept { return local_port_; }
    [[nodiscard]] constexpr tLunaNetID peerNetId() const noexcept { return peer_net_id_; }
private:
    friend class cLunaNet;
    cLunaNet* network_ = nullptr;
    tLunaNetID peer_net_id_ = desab_unassigned_id;
    uint16_t remote_port_ = 0U;
    uint16_t local_port_ = 0U;
    uint16_t package_id_ = 0U;
};

enum class ecDeSABReceiveResult : uint8_t
{
    accepted = 0,
    buffer_overflow,
    payload_or_config_incompatible,
    firewall_rejected,
};

/**
 * Synchronous receive boundary. Returning accepted asserts that packet content
 * was copied into service-owned bounded storage. The reference must never be
 * retained because it is the network's reusable RX working packet.
 */
class vDeSABReceiveService
{
public:
    virtual ~vDeSABReceiveService() = default;
    virtual ecDeSABReceiveResult receive(
        const cPackage& packet,
        cDeSABReplyToken reply_token) noexcept = 0;
};
} // namespace nsDeSAB
