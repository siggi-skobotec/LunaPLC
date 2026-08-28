// SPDX-License-Identifier: Apache-2.0

/** @file cDeSABPeerRecord.cpp */

#include "cDeSABPeerRecord.hpp"

#include "cDeSABRouter.hpp"

#include <cstring>


namespace nsDeSAB
{

void cDeSABPeerRecord::initialize(
    const char* const name,
    cDeSABRouter& router,
    const uint32_t address) noexcept
{
    /* Stack validation guarantees that this bounded copy cannot truncate. */
    std::strcpy(name_, name);
    router_ = &router;
    current_address_ = address;
}


const char* cDeSABPeerRecord::domainName() const noexcept
{
    return (router_ != nullptr) ? router_->domainName() : "";
}

} // namespace nsDeSAB
