/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cLunaDeviceRegistry.hpp
 * Iteration:   2
 * Created:     2026-08-27
 *
 * Description:
 *   Generic ownership and namespace-publication foundation for heterogeneous
 *   LunaPLC device representations.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#pragma once

#include "cLunaNamespace.hpp"

#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>


namespace nsLunaPLC
{

/** Registry-level result; namespace_result retains precise publication cause. */
enum class ecLunaDeviceRegistryResult : uint8_t
{
    ok = 0,
    invalid_argument,
    registry_sealed,
    allocation_failed,
    namespace_rejected,
};


/**
 * @brief Result of one transactional device creation/publication request.
 *
 * namespace_result is meaningful when result is namespace_rejected. Keeping
 * both layers avoids flattening a precise path/collision error into a generic
 * registry failure while preserving their separate responsibilities.
 */
struct sLunaDeviceRegistrationResult
{
    ecLunaDeviceRegistryResult result =
        ecLunaDeviceRegistryResult::invalid_argument;
    ecLunaNamespaceResult namespace_result =
        ecLunaNamespaceResult::ok;

    [[nodiscard]]
    constexpr bool succeeded() const noexcept
    {
        return result == ecLunaDeviceRegistryResult::ok;
    }
};


/**
 * @class cLunaDeviceRegistry
 * @brief Owner of heterogeneous LunaPLC device representations.
 *
 * The Registry supplies ownership and stable lifetime only. It deliberately
 * defines no universal read/write/configure interface, booking policy, Zephyr
 * handle shape or hardware semantics. A future concrete device type uses
 * composition for its appropriate Zephyr reference/specification and opts in
 * to namespace type safety through sLunaNamespaceObjectTraits.
 *
 * createDevice() is transactional setup work: it constructs the concrete
 * representation, reserves one type-erased ownership record, then publishes a
 * non-owning typed leaf. Publication failure destroys the still-unpublished
 * object and does not add a Registry record. Successful objects are never
 * individually removed and remain stable until complete Registry destruction.
 *
 * The Namespace must be destroyed before this Registry so every leaf target
 * outlives the node referencing it. cLuna enforces that through member order.
 */
class cLunaDeviceRegistry final
{
public:
    cLunaDeviceRegistry() noexcept = default;
    ~cLunaDeviceRegistry();

    cLunaDeviceRegistry(const cLunaDeviceRegistry&) = delete;
    cLunaDeviceRegistry& operator=(const cLunaDeviceRegistry&) = delete;
    cLunaDeviceRegistry(cLunaDeviceRegistry&&) = delete;
    cLunaDeviceRegistry& operator=(cLunaDeviceRegistry&&) = delete;

    /**
     * @brief Create, own and publish one concrete future device representation.
     *
     * T is intentionally unconstrained by a Device base class. It must be an
     * explicitly registered namespace type with noexcept construction and
     * destruction, matching the exception-free LunaOS setup environment.
     * `device` is cleared on failure and receives the exact Registry-owned
     * address on success. Args may include a non-owning `const device*`, a
     * copied DT specification or no Zephyr resource for a virtual device.
     */
    template<typename T, typename... Args>
    [[nodiscard]]
    sLunaDeviceRegistrationResult createDevice(
        cLunaNamespace& luna_namespace,
        const char* const path,
        T*& device,
        Args&&... args) noexcept
    {
        using tDevice = std::remove_cv_t<T>;

        static_assert(!std::is_pointer_v<tDevice>, "T must be an object type");
        static_assert(
            sLunaNamespaceObjectTraits<tDevice>::supported,
            "The device representation is not registered as a Luna object type");
        static_assert(
            std::is_nothrow_constructible_v<tDevice, Args...>,
            "Luna device representations must be nothrow constructible");
        static_assert(
            std::is_nothrow_destructible_v<tDevice>,
            "Luna device representations must be nothrow destructible");

        device = nullptr;

        if (sealed_)
        {
            return {ecLunaDeviceRegistryResult::registry_sealed,
                    ecLunaNamespaceResult::ok};
        }

        /* A sealed publication target also closes this setup allocation path. */
        if (luna_namespace.isSealed())
        {
            return {ecLunaDeviceRegistryResult::namespace_rejected,
                    ecLunaNamespaceResult::namespace_sealed};
        }

        if (path == nullptr)
        {
            return {ecLunaDeviceRegistryResult::invalid_argument,
                    ecLunaNamespaceResult::invalid_argument};
        }

        tDevice* const created = new (std::nothrow) tDevice(
            std::forward<Args>(args)...);
        if (created == nullptr)
        {
            return {ecLunaDeviceRegistryResult::allocation_failed,
                    ecLunaNamespaceResult::ok};
        }

        sOwnedDevice* const ownership = new (std::nothrow) sOwnedDevice{
            created,
            &destroyDevice<tDevice>,
            nullptr,
        };

        if (ownership == nullptr)
        {
            delete created;
            return {ecLunaDeviceRegistryResult::allocation_failed,
                    ecLunaNamespaceResult::ok};
        }

        const ecLunaNamespaceResult publication_result =
            luna_namespace.appendPath(path, *created);
        if (publication_result != ecLunaNamespaceResult::ok)
        {
            delete ownership;
            delete created;
            return {ecLunaDeviceRegistryResult::namespace_rejected,
                    publication_result};
        }

        ownership->next = first_device_;
        first_device_ = ownership;
        ++device_count_;
        device = created;
        return {ecLunaDeviceRegistryResult::ok,
                ecLunaNamespaceResult::ok};
    }

    /** Adopt a placement-constructed representation in setup-reserved User-Memory.
     * Registry owns lifetime, arena owns backing. Failure destroys only the
     * object; its arena reservation remains consumed until reset. */
    template<typename T, typename... Args>
    [[nodiscard]] sLunaDeviceRegistrationResult createDeviceInStorage(
        cLunaNamespace& space,const char* path,void* storage,T*& device,Args&&... args) noexcept
    {
        static_assert(sLunaNamespaceObjectTraits<T>::supported);
        static_assert(std::is_nothrow_constructible_v<T,Args...>);
        device=nullptr;
        if(sealed_ || space.isSealed())return {ecLunaDeviceRegistryResult::registry_sealed};
        if(!storage || reinterpret_cast<uintptr_t>(storage)%alignof(T))return {ecLunaDeviceRegistryResult::allocation_failed};
        auto* object=new(storage) T(std::forward<Args>(args)...);
        auto* record=new(std::nothrow) sOwnedDevice{object,[](void* p) noexcept {static_cast<T*>(p)->~T();},nullptr};
        if(!record){object->~T();return {ecLunaDeviceRegistryResult::allocation_failed};}
        auto result=space.appendPath(path,*object);
        if(result!=ecLunaNamespaceResult::ok){delete record;object->~T();return {ecLunaDeviceRegistryResult::namespace_rejected,result};}
        record->next=first_device_;first_device_=record;++device_count_;device=object;
        return {ecLunaDeviceRegistryResult::ok};
    }

    /** Permanently reject further device creation; idempotent and nonallocating. */
    void seal() noexcept
    {
        sealed_ = true;
    }

    [[nodiscard]]
    bool isSealed() const noexcept
    {
        return sealed_;
    }

    [[nodiscard]]
    std::size_t deviceCount() const noexcept
    {
        return device_count_;
    }

private:
    /**
     * Type-erased ownership only; operational state remains inside the exact
     * concrete object and is never duplicated into this record or a Leaf.
     */
    struct sOwnedDevice
    {
        void* object = nullptr;
        void (*destroy)(void*) noexcept = nullptr;
        sOwnedDevice* next = nullptr;
    };

    /** Safe inverse of the createDevice<T>() allocation for shutdown/rollback. */
    template<typename T>
    static void destroyDevice(void* const object) noexcept
    {
        delete static_cast<T*>(object);
    }

    /** Intrusive Registry-owned chain; no container allocation or resizing. */
    sOwnedDevice* first_device_ = nullptr;
    std::size_t device_count_ = 0U;
    bool sealed_ = false;
};

} // namespace nsLunaPLC
