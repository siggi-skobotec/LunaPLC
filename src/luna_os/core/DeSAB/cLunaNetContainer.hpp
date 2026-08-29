// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cLunaNet.hpp"
#include "luna_os/core/cLunaNamespace/cLunaNamespaceTypes.hpp"

#include <cstddef>
#include <cstdint>

namespace nsDeSAB
{
/**
 * cLuna-owned setup container and sole scheduler fan-out for DeSAB domains.
 * It owns each created cLunaNet, publishes borrowed namespace views, freezes
 * topology at seal(), and calls every ONLINE network exactly once per 1-kHz
 * LunaOS tick.
 */
class cLunaNetContainer final
{
public:
    cLunaNetContainer() noexcept = default;
    ~cLunaNetContainer();
    cLunaNetContainer(const cLunaNetContainer&) = delete;
    cLunaNetContainer& operator=(const cLunaNetContainer&) = delete;

    [[nodiscard]] ecLunaNetResult configure(
        std::size_t network_capacity,
        vDeSABErrorSink* error_sink = nullptr) noexcept;
    [[nodiscard]] ecLunaNetResult createNetwork(
        const char* name,
        const sLunaNetSetup& setup,
        cLunaNet*& network) noexcept;
    [[nodiscard]] ecLunaNetResult setDefault(const char* name) noexcept;
    [[nodiscard]] cLunaNet* find(const char* name) noexcept;
    [[nodiscard]] const cLunaNet* find(const char* name) const noexcept;
    [[nodiscard]] cLunaNet* defaultNetwork() noexcept;
    [[nodiscard]] ecLunaNetResult seal() noexcept;
    [[nodiscard]] ecLunaNetResult enterOnline() noexcept;
    void process1kHz(uint32_t now_ms) noexcept;
    [[nodiscard]] bool isSealed() const noexcept { return sealed_; }
    [[nodiscard]] std::size_t size() const noexcept { return count_; }

    [[nodiscard]] nsLunaPLC::ecLunaNamespaceResult resolveSubpath(
        nsLunaPLC::cLunaStringView subpath,
        nsLunaPLC::sLunaNamespaceResolvedObject& resolved) noexcept;

private:
    struct sEntry { char name[cLunaNet::name_capacity + 1U]{}; cLunaNet* network = nullptr; };
    [[nodiscard]] static bool validName(const char* name) noexcept;
    sEntry* entries_ = nullptr;
    std::size_t capacity_ = 0U;
    std::size_t count_ = 0U;
    std::size_t default_index_ = 0U;
    vDeSABErrorSink* error_sink_ = nullptr;
    bool configured_ = false;
    bool sealed_ = false;
};
} // namespace nsDeSAB

namespace nsLunaPLC
{
template<> struct sLunaNamespaceObjectTraits<nsDeSAB::cLunaNetContainer>
{
    static constexpr bool supported = true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept;
};
template<> struct sLunaNamespaceObjectTraits<nsDeSAB::cLunaNet>
{
    static constexpr bool supported = true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept;
};
} // namespace nsLunaPLC
