/*
 * LunaPLC 0.1.1 - cLunaNamespaceTest.cpp - Iteration 6
 * Created: 2026-08-27
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "luna_os/core/cLunaNamespace/cLunaDeviceRegistry.hpp"
#include "luna_os/core/cLunaNamespace/cLunaNamespace.hpp"

#include <cassert>
#include <cstdlib>
#include <cstring>
#include <new>


namespace
{

std::size_t allocation_count = 0U;
int fail_nothrow_after = -1;


bool shouldFailNothrowAllocation() noexcept
{
    if (fail_nothrow_after < 0)
    {
        return false;
    }

    if (fail_nothrow_after == 0)
    {
        fail_nothrow_after = -1;
        return true;
    }

    --fail_nothrow_after;
    return false;
}

}


void* operator new(const std::size_t size)
{
    ++allocation_count;
    if (void* const memory = std::malloc(size))
    {
        return memory;
    }
    throw std::bad_alloc();
}


void* operator new[](const std::size_t size)
{
    ++allocation_count;
    if (void* const memory = std::malloc(size))
    {
        return memory;
    }
    throw std::bad_alloc();
}


void* operator new(
    const std::size_t size,
    const std::nothrow_t&) noexcept
{
    ++allocation_count;
    if (shouldFailNothrowAllocation())
    {
        return nullptr;
    }
    return std::malloc(size);
}


void* operator new[](
    const std::size_t size,
    const std::nothrow_t&) noexcept
{
    ++allocation_count;
    if (shouldFailNothrowAllocation())
    {
        return nullptr;
    }
    return std::malloc(size);
}


void operator delete(void* const memory) noexcept
{
    std::free(memory);
}


void operator delete[](void* const memory) noexcept
{
    std::free(memory);
}


void operator delete(void* const memory, std::size_t) noexcept
{
    std::free(memory);
}


void operator delete[](void* const memory, std::size_t) noexcept
{
    std::free(memory);
}


void operator delete(
    void* const memory,
    const std::nothrow_t&) noexcept
{
    std::free(memory);
}


void operator delete[](
    void* const memory,
    const std::nothrow_t&) noexcept
{
    std::free(memory);
}


namespace nsLunaNamespaceTest
{

struct sDummyDeviceA
{
    explicit sDummyDeviceA(const int initial_value = 0) noexcept
        : value(initial_value)
    {
        ++live_count;
    }

    ~sDummyDeviceA() noexcept
    {
        --live_count;
        ++destruction_count;
    }

    int value = 0;

    static int live_count;
    static int destruction_count;
};

int sDummyDeviceA::live_count = 0;
int sDummyDeviceA::destruction_count = 0;


struct sDummyDeviceB
{
    explicit sDummyDeviceB(const int initial_value = 0) noexcept
        : value(initial_value)
    {
    }

    int value = 0;
};


struct sDelegatingObject
{
    explicit sDelegatingObject(sDummyDeviceB& child) noexcept
        : child(&child)
    {
    }

    sDummyDeviceB* child = nullptr;
    char received_full_path[64]{};
    char received_subpath[64]{};
};


struct sUnsupportedType
{
};

} // namespace nsLunaNamespaceTest


namespace nsLunaPLC
{

template<>
struct sLunaNamespaceObjectTraits<nsLunaNamespaceTest::sDummyDeviceA>
{
    static constexpr bool supported = true;

    [[nodiscard]]
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept
    {
        return type_info;
    }

    inline static constexpr sLunaNamespaceObjectTypeInfo type_info{
        "test.device-a",
        nullptr,
    };
};


template<>
struct sLunaNamespaceObjectTraits<nsLunaNamespaceTest::sDummyDeviceB>
{
    static constexpr bool supported = true;

    [[nodiscard]]
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept
    {
        return type_info;
    }

    inline static constexpr sLunaNamespaceObjectTypeInfo type_info{
        "test.device-b",
        nullptr,
    };
};


template<>
struct sLunaNamespaceObjectTraits<nsLunaNamespaceTest::sDelegatingObject>
{
    static constexpr bool supported = true;

    [[nodiscard]]
    static ecLunaNamespaceResult resolveSubpath(
        void* const erased_object,
        const cLunaStringView full_path,
        const cLunaStringView subpath,
        sLunaNamespaceResolvedObject& resolved) noexcept
    {
        auto* const object =
            static_cast<nsLunaNamespaceTest::sDelegatingObject*>(
                erased_object);

        const auto copy_view = [](
            const cLunaStringView source,
            char* const destination,
            const std::size_t capacity) noexcept
        {
            if (source.size() >= capacity)
            {
                return false;
            }
            std::memcpy(destination, source.data(), source.size());
            destination[source.size()] = '\0';
            return true;
        };

        if (!copy_view(
                full_path,
                object->received_full_path,
                sizeof(object->received_full_path)) ||
            !copy_view(
                subpath,
                object->received_subpath,
                sizeof(object->received_subpath)))
        {
            return ecLunaNamespaceResult::invalid_path;
        }

        if ((subpath.size() != 6U) ||
            (std::memcmp(subpath.data(), "/child", 6U) != 0))
        {
            return ecLunaNamespaceResult::not_found;
        }

        resolved.object = object->child;
        resolved.type = &lunaNamespaceObjectTypeInfo<
            nsLunaNamespaceTest::sDummyDeviceB>();
        return ecLunaNamespaceResult::ok;
    }

    [[nodiscard]]
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept
    {
        return type_info;
    }

    inline static constexpr sLunaNamespaceObjectTypeInfo type_info{
        "test.delegating-object",
        &resolveSubpath,
    };
};

} // namespace nsLunaPLC


namespace
{

using namespace nsLunaPLC;
using namespace nsLunaNamespaceTest;


bool viewEquals(
    const cLunaStringView view,
    const char* const expected) noexcept
{
    const std::size_t expected_size = std::strlen(expected);
    return
        (view.size() == expected_size) &&
        (std::memcmp(view.data(), expected, expected_size) == 0);
}


void testTreeConstructionAndTraversal()
{
    sDummyDeviceA uart7(7);
    sDummyDeviceA gpio13(13);
    sDummyDeviceB service(21);
    cLunaNamespace luna_namespace;

    assert(luna_namespace.root().isDirectory());
    assert(luna_namespace.root().parent() == nullptr);
    assert(luna_namespace.root().name().empty());
    assert(luna_namespace.nodeCount() == 1U);

    char copied_path[] = "/dev/uart/7";
    assert(luna_namespace.appendPath(copied_path, uart7) ==
           ecLunaNamespaceResult::ok);
    copied_path[1] = 'X';

    assert(luna_namespace.appendPath("/dev/gpio/e/13", gpio13) ==
           ecLunaNamespaceResult::ok);
    assert(luna_namespace.appendPath("/service/control", service) ==
           ecLunaNamespaceResult::ok);

    const cLunaNamespaceNode* dev_node = nullptr;
    assert(luna_namespace.findNode("/dev", dev_node) ==
           ecLunaNamespaceResult::ok);
    assert(dev_node != nullptr);
    assert(dev_node->isDirectory());

    /* Existing /dev is reused rather than duplicated by the second branch. */
    std::size_t dev_child_count = 0U;
    bool saw_uart = false;
    bool saw_gpio = false;
    for (const cLunaNamespaceNode& child : dev_node->children())
    {
        ++dev_child_count;
        saw_uart = saw_uart || viewEquals(child.name(), "uart");
        saw_gpio = saw_gpio || viewEquals(child.name(), "gpio");
    }
    assert(dev_child_count == 2U);
    assert(saw_uart);
    assert(saw_gpio);

    const cLunaNamespaceNode* uart_node = nullptr;
    assert(luna_namespace.findNode("/dev/uart/7", uart_node) ==
           ecLunaNamespaceResult::ok);
    assert(uart_node->isLeaf());
    assert(std::strcmp(uart_node->objectTypeName(), "test.device-a") == 0);

    const cLunaNamespaceNode* directory_with_slash = nullptr;
    assert(luna_namespace.findNode("/dev/", directory_with_slash) ==
           ecLunaNamespaceResult::ok);
    assert(directory_with_slash == dev_node);
    assert(luna_namespace.findNode("/dev/uart/7/", uart_node) ==
           ecLunaNamespaceResult::not_a_directory);

    sDummyDeviceA* resolved = nullptr;
    assert(luna_namespace.getPath("/dev/uart/7", resolved) ==
           ecLunaNamespaceResult::ok);
    assert(resolved == &uart7);
    assert(resolved->value == 7);
}


void testInvalidPathsAndCollisions()
{
    sDummyDeviceA first;
    sDummyDeviceA second;
    cLunaNamespace luna_namespace;

    assert(luna_namespace.appendPath(nullptr, first) ==
           ecLunaNamespaceResult::invalid_argument);
    assert(luna_namespace.appendPath("", first) ==
           ecLunaNamespaceResult::invalid_path);
    assert(luna_namespace.appendPath("dev/a", first) ==
           ecLunaNamespaceResult::invalid_path);
    assert(luna_namespace.appendPath("/dev//a", first) ==
           ecLunaNamespaceResult::invalid_path);
    assert(luna_namespace.appendPath("/dev/./a", first) ==
           ecLunaNamespaceResult::invalid_path);
    assert(luna_namespace.appendPath("/dev/../a", first) ==
           ecLunaNamespaceResult::invalid_path);
    assert(luna_namespace.appendPath("/dev/a?", first) ==
           ecLunaNamespaceResult::invalid_name);
    assert(luna_namespace.appendPath("/dev/a\\b", first) ==
           ecLunaNamespaceResult::invalid_name);
    assert(luna_namespace.appendPath("/", first) ==
           ecLunaNamespaceResult::invalid_path);
    assert(luna_namespace.appendPath("/dev/a/", first) ==
           ecLunaNamespaceResult::invalid_path);

    char overlong[luna_namespace_max_path_length + 2U]{};
    overlong[0] = '/';
    for (std::size_t index = 1U; index < sizeof(overlong) - 1U; ++index)
    {
        overlong[index] = 'a';
    }
    assert(luna_namespace.appendPath(overlong, first) ==
           ecLunaNamespaceResult::path_too_long);

    assert(luna_namespace.appendPath("/dev/uart/7", first) ==
           ecLunaNamespaceResult::ok);
    const std::size_t node_count = luna_namespace.nodeCount();

    assert(luna_namespace.appendPath("/dev/uart/7", second) ==
           ecLunaNamespaceResult::name_already_exists);
    assert(luna_namespace.appendPath("/dev/uart", second) ==
           ecLunaNamespaceResult::node_leaf_collision);
    assert(luna_namespace.appendPath("/dev/uart/7/child", second) ==
           ecLunaNamespaceResult::not_a_directory);
    assert(luna_namespace.nodeCount() == node_count);

    const cLunaNamespaceNode* missing = nullptr;
    assert(luna_namespace.findNode("/missing", missing) ==
           ecLunaNamespaceResult::not_found);
    assert(missing == nullptr);
}


void testTypeSafetyAndAllocationFreeLookup()
{
    static_assert(
        sLunaNamespaceObjectTraits<sDummyDeviceA>::supported,
        "Dummy A must be registered");
    static_assert(
        !sLunaNamespaceObjectTraits<sUnsupportedType>::supported,
        "Unknown types must remain compile-time unsupported");

    sDummyDeviceA first(42);
    cLunaNamespace luna_namespace;
    assert(luna_namespace.appendPath("/objects/first", first) ==
           ecLunaNamespaceResult::ok);

    sDummyDeviceB* wrong_type = nullptr;
    assert(luna_namespace.getPath("/objects/first", wrong_type) ==
           ecLunaNamespaceResult::type_mismatch);
    assert(wrong_type == nullptr);

    const std::size_t allocations_before = allocation_count;
    for (int repeat = 0; repeat < 20; ++repeat)
    {
        sDummyDeviceA* resolved = nullptr;
        assert(luna_namespace.getPath("/objects/first", resolved) ==
               ecLunaNamespaceResult::ok);
        assert(resolved == &first);
    }
    assert(allocation_count == allocations_before);
}


void testSubpathDelegation()
{
    sDummyDeviceB child(99);
    sDelegatingObject network(child);
    sDummyDeviceA ordinary;
    cLunaNamespace luna_namespace;

    assert(luna_namespace.appendPath("/net", network) ==
           ecLunaNamespaceResult::ok);
    assert(luna_namespace.appendPath("/ordinary", ordinary) ==
           ecLunaNamespaceResult::ok);

    sDelegatingObject* exact = nullptr;
    assert(luna_namespace.getPath("/net", exact) ==
           ecLunaNamespaceResult::ok);
    assert(exact == &network);

    sDummyDeviceB* delegated = nullptr;
    assert(luna_namespace.getPath("/net/child", delegated) ==
           ecLunaNamespaceResult::ok);
    assert(delegated == &child);
    assert(std::strcmp(network.received_full_path, "/net/child") == 0);
    assert(std::strcmp(network.received_subpath, "/child") == 0);

    sDummyDeviceA* unsupported = nullptr;
    assert(luna_namespace.getPath("/ordinary/child", unsupported) ==
           ecLunaNamespaceResult::unsupported_subpath);
    assert(unsupported == nullptr);

    assert(luna_namespace.getPath("/net/missing", delegated) ==
           ecLunaNamespaceResult::not_found);
    assert(delegated == nullptr);
}


void testSealing()
{
    sDummyDeviceA first;
    sDummyDeviceA second;
    cLunaNamespace luna_namespace;

    assert(luna_namespace.appendPath("/before/seal", first) ==
           ecLunaNamespaceResult::ok);
    assert(luna_namespace.seal() == ecLunaNamespaceResult::ok);
    assert(luna_namespace.seal() == ecLunaNamespaceResult::ok);
    assert(luna_namespace.isSealed());

    sDummyDeviceA* resolved = nullptr;
    assert(luna_namespace.getPath("/before/seal", resolved) ==
           ecLunaNamespaceResult::ok);
    assert(resolved == &first);
    assert(luna_namespace.appendPath("/after/seal", second) ==
           ecLunaNamespaceResult::namespace_sealed);
}


void testNamespaceDoesNotOwnTargets()
{
    const int destruction_before = sDummyDeviceA::destruction_count;
    sDummyDeviceA external(31);

    {
        cLunaNamespace luna_namespace;
        assert(luna_namespace.appendPath("/external/object", external) ==
               ecLunaNamespaceResult::ok);
    }

    assert(external.value == 31);
    assert(sDummyDeviceA::destruction_count == destruction_before);
}


void testCheckedAllocationFailureAndRollback()
{
    sDummyDeviceA first;
    cLunaDeviceRegistry registry;
    cLunaNamespace luna_namespace;

    /* Fail after one complete node plus the second node name were allocated. */
    fail_nothrow_after = 3;
    assert(luna_namespace.appendPath("/partial/path/leaf", first) ==
           ecLunaNamespaceResult::allocation_failed);
    assert(luna_namespace.nodeCount() == 1U);

    const cLunaNamespaceNode* partial = nullptr;
    assert(luna_namespace.findNode("/partial", partial) ==
           ecLunaNamespaceResult::not_found);
    assert(partial == nullptr);

    sDummyDeviceA* failed_device = nullptr;
    fail_nothrow_after = 0;
    const sLunaDeviceRegistrationResult device_allocation_failure =
        registry.createDevice(
            luna_namespace,
            "/dev/fail/object",
            failed_device,
            1);
    assert(device_allocation_failure.result ==
           ecLunaDeviceRegistryResult::allocation_failed);
    assert(failed_device == nullptr);
    assert(registry.deviceCount() == 0U);

    /* Device construction succeeds; ownership-record allocation then fails. */
    const int destruction_before = sDummyDeviceA::destruction_count;
    fail_nothrow_after = 1;
    const sLunaDeviceRegistrationResult record_allocation_failure =
        registry.createDevice(
            luna_namespace,
            "/dev/fail/record",
            failed_device,
            2);
    assert(record_allocation_failure.result ==
           ecLunaDeviceRegistryResult::allocation_failed);
    assert(failed_device == nullptr);
    assert(registry.deviceCount() == 0U);
    assert(sDummyDeviceA::destruction_count == destruction_before + 1);
}


void testRegistryOwnershipAndPublication()
{
    const int destruction_start = sDummyDeviceA::destruction_count;

    cLunaDeviceRegistry registry;
    sDummyDeviceA* owned_device = nullptr;

    {
        /* Namespace dies first; Registry targets remain alive until afterwards. */
        cLunaNamespace luna_namespace;
        const sLunaDeviceRegistrationResult result =
            registry.createDevice(
                luna_namespace,
                "/dev/test/7",
                owned_device,
                73);

        assert(result.succeeded());
        assert(registry.deviceCount() == 1U);
        assert(owned_device != nullptr);
        assert(owned_device->value == 73);

        sDummyDeviceA* resolved = nullptr;
        assert(luna_namespace.getPath("/dev/test/7", resolved) ==
               ecLunaNamespaceResult::ok);
        assert(resolved == owned_device);

        /* Failed publication is transactional and destroys its private object. */
        sDummyDeviceA* duplicate = nullptr;
        const sLunaDeviceRegistrationResult duplicate_result =
            registry.createDevice(
                luna_namespace,
                "/dev/test/7",
                duplicate,
                74);
        assert(duplicate_result.result ==
               ecLunaDeviceRegistryResult::namespace_rejected);
        assert(duplicate_result.namespace_result ==
               ecLunaNamespaceResult::name_already_exists);
        assert(duplicate == nullptr);
        assert(registry.deviceCount() == 1U);
        assert(sDummyDeviceA::destruction_count == destruction_start + 1);

        assert(luna_namespace.seal() == ecLunaNamespaceResult::ok);
        const std::size_t allocations_before_sealed_registration =
            allocation_count;
        sDummyDeviceA* after_namespace_seal = nullptr;
        const sLunaDeviceRegistrationResult sealed_namespace_result =
            registry.createDevice(
                luna_namespace,
                "/dev/test/8",
                after_namespace_seal,
                75);
        assert(sealed_namespace_result.result ==
               ecLunaDeviceRegistryResult::namespace_rejected);
        assert(sealed_namespace_result.namespace_result ==
               ecLunaNamespaceResult::namespace_sealed);
        assert(after_namespace_seal == nullptr);
        assert(allocation_count == allocations_before_sealed_registration);

        registry.seal();
        sDummyDeviceA* after_registry_seal = nullptr;
        const sLunaDeviceRegistrationResult sealed_registry_result =
            registry.createDevice(
                luna_namespace,
                "/dev/test/9",
                after_registry_seal,
                76);
        assert(sealed_registry_result.result ==
               ecLunaDeviceRegistryResult::registry_sealed);
        assert(after_registry_seal == nullptr);
    }

    assert(sDummyDeviceA::live_count >= 1);
    assert(owned_device->value == 73);
}

} // anonymous namespace


int main()
{
    testTreeConstructionAndTraversal();
    testInvalidPathsAndCollisions();
    testTypeSafetyAndAllocationFreeLookup();
    testSubpathDelegation();
    testSealing();
    testNamespaceDoesNotOwnTargets();
    testCheckedAllocationFailureAndRollback();
    testRegistryOwnershipAndPublication();

    /* Registry destruction released its one retained representation. */
    assert(nsLunaNamespaceTest::sDummyDeviceA::live_count == 0);
    return 0;
}
