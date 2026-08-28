// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file cDeSABPeerRecord.hpp
 * @brief Stack-owned persistent logical peer identity.
 */

#include "cDeSABStackTypes.hpp"

#include <cstdint>


namespace nsDeSAB
{

class cDeSABRouter;
class cDeSABStack;


/**
 * @class cDeSABPeerRecord
 * @brief Stable logical peer within one canonical network domain.
 *
 * The Stack owns every record and copies the peer name once. Address Tokens
 * for multiple ports reference this record instead of duplicating the name.
 * This retains readable runtime diagnostics while bounding memory use.
 *
 * Logical peer identity is stable. The numerical address is intentionally a
 * separate field because later commissioning/replacement may update it without
 * invalidating all Tokens. Such mutation is not exposed in this first static
 * routing implementation because route and address updates must eventually be
 * performed atomically by a dedicated commissioning path.
 */
class cDeSABPeerRecord final
{
public:
    cDeSABPeerRecord(const cDeSABPeerRecord&) = delete;
    cDeSABPeerRecord& operator=(const cDeSABPeerRecord&) = delete;
    cDeSABPeerRecord(cDeSABPeerRecord&&) = delete;
    cDeSABPeerRecord& operator=(cDeSABPeerRecord&&) = delete;

    [[nodiscard]]
    const char* name() const noexcept
    {
        return name_;
    }

    [[nodiscard]]
    const char* domainName() const noexcept;

    [[nodiscard]]
    uint32_t currentAddress() const noexcept
    {
        return current_address_;
    }

private:
    friend class cDeSABStack;

    /**
     * Unused records exist only in the Stack's preallocated inactive suffix.
     * No pointer to one may escape before initialize() succeeds.
     */
    cDeSABPeerRecord() noexcept = default;

    /**
     * @brief Bind an unused record exactly once during Stack configuration.
     *
     * name must already have passed byte-length and separator validation. The
     * Router pointer is non-owning but safe because both objects are Stack-
     * owned and Routers outlive all active PeerRecords.
     */
    void initialize(
        const char* name,
        cDeSABRouter& router,
        uint32_t address) noexcept;

    /** Single persistent peer-name copy, bounded to 20 bytes plus NUL. */
    char name_[desab_name_storage_size]{};

    /** Canonical domain identity and routing context; never cross-domain. */
    cDeSABRouter* router_ = nullptr;

    /** Mutable-by-design network identity, fixed by the current static setup. */
    uint32_t current_address_ = 0U;
};

} // namespace nsDeSAB
