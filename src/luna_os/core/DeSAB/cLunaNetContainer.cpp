// SPDX-License-Identifier: Apache-2.0

#include "cLunaNetContainer.hpp"

#include <cstring>
#include <new>

namespace nsDeSAB
{
cLunaNetContainer::~cLunaNetContainer()
{
    for (std::size_t index = count_; index > 0U; --index)
    { delete entries_[index - 1U].network; }
    delete[] entries_;
}

bool cLunaNetContainer::validName(const char* name) noexcept
{
    if (name == nullptr || name[0] == '\0') { return false; }
    for (std::size_t index = 0U; name[index] != '\0'; ++index)
    {
        if (index >= cLunaNet::name_capacity) { return false; }
        const char value = name[index];
        if (!((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9') ||
              value == '_' || value == '-')) { return false; }
    }
    return true;
}

ecLunaNetResult cLunaNetContainer::configure(
    std::size_t network_capacity,
    vDeSABErrorSink* error_sink) noexcept
{
    if (configured_ || network_capacity == 0U) { return ecLunaNetResult::invalid_state; }
    entries_ = new (std::nothrow) sEntry[network_capacity];
    if (entries_ == nullptr) { return ecLunaNetResult::allocation_failed; }
    capacity_ = network_capacity;
    error_sink_ = error_sink;
    configured_ = true;
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNetContainer::createNetwork(
    const char* name,
    const sLunaNetSetup& setup,
    cLunaNet*& network) noexcept
{
    network = nullptr;
    if (!configured_ || sealed_) { return ecLunaNetResult::invalid_state; }
    if (!validName(name)) { return ecLunaNetResult::invalid_argument; }
    if (find(name) != nullptr) { return ecLunaNetResult::duplicate; }
    if (count_ >= capacity_) { return ecLunaNetResult::capacity_exceeded; }
    cLunaNet* created = new (std::nothrow) cLunaNet;
    if (created == nullptr) { return ecLunaNetResult::allocation_failed; }
    const ecLunaNetResult result = created->configure(setup, error_sink_);
    if (result != ecLunaNetResult::ok) { delete created; return result; }
    std::strncpy(entries_[count_].name, name, cLunaNet::name_capacity);
    entries_[count_].name[cLunaNet::name_capacity] = '\0';
    entries_[count_].network = created;
    if (count_ == 0U) { default_index_ = 0U; }
    ++count_;
    network = created;
    return ecLunaNetResult::ok;
}

ecLunaNetResult cLunaNetContainer::setDefault(const char* name) noexcept
{
    if (name == nullptr) { return ecLunaNetResult::invalid_argument; }
    if (sealed_) { return ecLunaNetResult::invalid_state; }
    for (std::size_t index = 0U; index < count_; ++index)
    {
        if (std::strcmp(entries_[index].name, name) == 0)
        { default_index_ = index; return ecLunaNetResult::ok; }
    }
    return ecLunaNetResult::not_found;
}
cLunaNet* cLunaNetContainer::find(const char* name) noexcept
{
    if (name == nullptr) { return nullptr; }
    for (std::size_t index = 0U; index < count_; ++index)
    { if (std::strcmp(entries_[index].name, name) == 0) { return entries_[index].network; } }
    return nullptr;
}
const cLunaNet* cLunaNetContainer::find(const char* name) const noexcept
{ return const_cast<cLunaNetContainer*>(this)->find(name); }
cLunaNet* cLunaNetContainer::defaultNetwork() noexcept
{ return count_ == 0U ? nullptr : entries_[default_index_].network; }

ecLunaNetResult cLunaNetContainer::seal() noexcept
{
    if (!configured_) { return ecLunaNetResult::invalid_state; }
    if (sealed_) { return ecLunaNetResult::ok; }
    for (std::size_t index = 0U; index < count_; ++index)
    {
        if (entries_[index].network->state() == ecLunaNetState::configuring)
        {
            const ecLunaNetResult result = entries_[index].network->up();
            if (result != ecLunaNetResult::ok) { return result; }
        }
        if (entries_[index].network->state() != ecLunaNetState::armed)
        { return ecLunaNetResult::invalid_state; }
    }
    sealed_ = true;
    return ecLunaNetResult::ok;
}
ecLunaNetResult cLunaNetContainer::enterOnline() noexcept
{
    if (!sealed_) { return ecLunaNetResult::invalid_state; }
    for (std::size_t index = 0U; index < count_; ++index)
    {
        const ecLunaNetResult result = entries_[index].network->enterOnline();
        if (result != ecLunaNetResult::ok) { return result; }
    }
    return ecLunaNetResult::ok;
}
void cLunaNetContainer::process1kHz(uint32_t now_ms) noexcept
{
    if (!sealed_) { return; }
    for (std::size_t index = 0U; index < count_; ++index)
    { entries_[index].network->process1kHz(now_ms); }
}

nsLunaPLC::ecLunaNamespaceResult cLunaNetContainer::resolveSubpath(
    nsLunaPLC::cLunaStringView subpath,
    nsLunaPLC::sLunaNamespaceResolvedObject& resolved) noexcept
{
    resolved = {};
    if (subpath.size() < 2U || subpath.data()[0] != '/')
    { return nsLunaPLC::ecLunaNamespaceResult::unsupported_subpath; }
    const char* const name = subpath.data() + 1U;
    const std::size_t length = subpath.size() - 1U;
    if (length > cLunaNet::name_capacity) { return nsLunaPLC::ecLunaNamespaceResult::not_found; }
    char copied[cLunaNet::name_capacity + 1U]{};
    std::memcpy(copied, name, length);
    if (std::memchr(copied, '/', length) != nullptr)
    { return nsLunaPLC::ecLunaNamespaceResult::unsupported_subpath; }
    cLunaNet* target = std::strcmp(copied, "default") == 0 ? defaultNetwork() : find(copied);
    if (target == nullptr) { return nsLunaPLC::ecLunaNamespaceResult::not_found; }
    resolved.object = target;
    resolved.type = &nsLunaPLC::lunaNamespaceObjectTypeInfo<cLunaNet>();
    return nsLunaPLC::ecLunaNamespaceResult::ok;
}
} // namespace nsDeSAB

namespace nsLunaPLC
{
namespace
{
ecLunaNamespaceResult resolveNetworkSubpath(
    void* object,
    cLunaStringView,
    cLunaStringView subpath,
    sLunaNamespaceResolvedObject& resolved) noexcept
{
    return static_cast<nsDeSAB::cLunaNetContainer*>(object)->resolveSubpath(subpath, resolved);
}
ecLunaNamespaceResult rejectNetworkSubpath(
    void*, cLunaStringView, cLunaStringView,
    sLunaNamespaceResolvedObject&) noexcept
{ return ecLunaNamespaceResult::unsupported_subpath; }
}
const sLunaNamespaceObjectTypeInfo&
sLunaNamespaceObjectTraits<nsDeSAB::cLunaNetContainer>::typeInfo() noexcept
{
    static const sLunaNamespaceObjectTypeInfo info{"cLunaNetContainer", &resolveNetworkSubpath};
    return info;
}
const sLunaNamespaceObjectTypeInfo&
sLunaNamespaceObjectTraits<nsDeSAB::cLunaNet>::typeInfo() noexcept
{
    static const sLunaNamespaceObjectTypeInfo info{"cLunaNet", &rejectNetworkSubpath};
    return info;
}
} // namespace nsLunaPLC
