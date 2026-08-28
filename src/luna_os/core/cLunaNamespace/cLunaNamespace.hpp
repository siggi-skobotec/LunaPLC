/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cLunaNamespace.hpp
 * Iteration:   1
 * Created:     2026-08-27
 *
 * Description:
 *   Public setup, lookup, traversal and sealing contract of the global
 *   structure-blind LunaPLC namespace.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#pragma once

#include "cLunaNamespaceNode.hpp"

#include <cstddef>
#include <type_traits>


namespace nsLunaPLC
{

/**
 * @class cLunaNamespace
 * @brief Owner of the global LunaPLC name tree and non-owning object index.
 *
 * The namespace understands paths and registered object type descriptors, but
 * no device, filesystem, network or application semantics. Missing directory
 * nodes are allocated while appending a leaf during setup. Names are copied;
 * leaf targets remain owned by their Device Registry or other subsystem.
 *
 * Lifecycle:
 *
 *     construction -> configuring -> seal() -> sealed
 *
 * Lookup and child traversal are allocation-free in both states. Structural
 * insertion is serialized setup work and fails after sealing. No API removes,
 * renames or reparents individual entries. Complete destruction exists only
 * for firmware shutdown and host tests.
 *
 * Threading/timing: methods provide no internal locking and are not ISR APIs.
 * Callers must serialize setup and occasional low-priority runtime lookup.
 * Deterministic high-frequency code should resolve once during setup and keep
 * the resulting direct reference.
 */
class cLunaNamespace final
{
public:
    cLunaNamespace() noexcept = default;
    ~cLunaNamespace();

    cLunaNamespace(const cLunaNamespace&) = delete;
    cLunaNamespace& operator=(const cLunaNamespace&) = delete;
    cLunaNamespace(cLunaNamespace&&) = delete;
    cLunaNamespace& operator=(cLunaNamespace&&) = delete;

    /**
     * @brief Publish one externally owned typed object at an absolute path.
     *
     * T must opt in through sLunaNamespaceObjectTraits. The path and every
     * missing intermediate component are copied into namespace-owned setup
     * storage. Success establishes only a non-owning leaf reference; object
     * must outlive the leaf. A failure publishes no partial path suffix.
     */
    template<typename T>
    [[nodiscard]]
    ecLunaNamespaceResult appendPath(
        const char* const path,
        T& object) noexcept
    {
        using tObject = std::remove_cv_t<std::remove_reference_t<T>>;

        static_assert(
            !std::is_const_v<std::remove_reference_t<T>>,
            "Namespace objects must be registered through their mutable owner");
        static_assert(
            sLunaNamespaceObjectTraits<tObject>::supported,
            "The object type is not registered for the LunaPLC namespace");

        return appendObject(
            path,
            static_cast<void*>(&object),
            lunaNamespaceObjectTypeInfo<tObject>());
    }

    /**
     * @brief Resolve a path to a type-erased object plus mandatory type proof.
     *
     * If traversal reaches a leaf before consuming the path, the validated
     * full path and slash-prefixed remainder are delegated through that leaf's
     * type descriptor. Ordinary leaves return unsupported_subpath. Lookup and
     * delegation infrastructure allocate no memory.
     */
    [[nodiscard]]
    ecLunaNamespaceResult resolveObject(
        const char* path,
        sLunaNamespaceResolvedObject& resolved) const noexcept;

    /**
     * @brief Type-safe convenience wrapper around resolveObject().
     *
     * A cast occurs only after exact descriptor-address equality. Failure
     * always clears object, including wrong-type requests and delegate errors.
     */
    template<typename T>
    [[nodiscard]]
    ecLunaNamespaceResult getPath(
        const char* const path,
        T*& object) const noexcept
    {
        using tObject = std::remove_cv_t<std::remove_reference_t<T>>;

        static_assert(
            sLunaNamespaceObjectTraits<tObject>::supported,
            "The object type is not registered for the LunaPLC namespace");

        object = nullptr;
        sLunaNamespaceResolvedObject resolved{};
        const ecLunaNamespaceResult result = resolveObject(path, resolved);

        if (result != ecLunaNamespaceResult::ok)
        {
            return result;
        }

        if (resolved.type != &lunaNamespaceObjectTypeInfo<tObject>())
        {
            return ecLunaNamespaceResult::type_mismatch;
        }

        /* Descriptor equality proves that this erased pointer was stored as T. */
        object = static_cast<tObject*>(resolved.object);
        return ecLunaNamespaceResult::ok;
    }

    /**
     * @brief Find an exact global tree entry without leaf delegation.
     *
     * A trailing slash requires a directory. A path continuing below a leaf
     * returns not_a_directory because this diagnostic API deliberately does
     * not enter an object's subordinate namespace.
     */
    [[nodiscard]]
    ecLunaNamespaceResult findNode(
        const char* path,
        const cLunaNamespaceNode*& node) const noexcept;

    /**
     * @brief Permanently close structural setup.
     *
     * Sealing is idempotent and allocation-free. Existing lookup, traversal
     * and leaf targets remain usable; all later appendPath() calls fail with
     * namespace_sealed.
     */
    ecLunaNamespaceResult seal() noexcept;

    [[nodiscard]]
    const cLunaNamespaceNode& root() const noexcept
    {
        return root_;
    }

    [[nodiscard]]
    ecLunaNamespaceState state() const noexcept
    {
        return state_;
    }

    [[nodiscard]]
    bool isSealed() const noexcept
    {
        return state_ == ecLunaNamespaceState::sealed;
    }

    /** Includes the permanently embedded root node. */
    [[nodiscard]]
    std::size_t nodeCount() const noexcept
    {
        return node_count_;
    }

private:
    struct sValidatedPath
    {
        cLunaStringView view{};
        bool has_trailing_separator = false;
    };

    /** Validate one bounded C string once before any tree traversal. */
    [[nodiscard]]
    static ecLunaNamespaceResult validatePath(
        const char* path,
        sValidatedPath& validated) noexcept;

    /** Compare a copied node name with one non-owning path component. */
    [[nodiscard]]
    static bool componentEquals(
        const cLunaNamespaceNode& node,
        cLunaStringView component) noexcept;

    /** Linear lookup in one directory's unsorted child list. */
    [[nodiscard]]
    static cLunaNamespaceNode* findChild(
        cLunaNamespaceNode& directory,
        cLunaStringView component) noexcept;

    [[nodiscard]]
    static const cLunaNamespaceNode* findChild(
        const cLunaNamespaceNode& directory,
        cLunaStringView component) noexcept;

    /** Allocate one unpublished node plus its stable copied component name. */
    [[nodiscard]]
    static cLunaNamespaceNode* createNode(
        cLunaStringView name,
        ecLunaNamespaceEntryType entry_type,
        cLunaNamespaceNode* parent,
        void* object,
        const sLunaNamespaceObjectTypeInfo* object_type) noexcept;

    /** Destroy a complete detached or shutdown subtree without allocation. */
    static void destroySubtree(cLunaNamespaceNode* first) noexcept;

    /** Shared non-template insertion path used by every registered type. */
    [[nodiscard]]
    ecLunaNamespaceResult appendObject(
        const char* path,
        void* object,
        const sLunaNamespaceObjectTypeInfo& object_type) noexcept;

    /** Root is embedded so global/static cLuna construction needs no heap. */
    cLunaNamespaceNode root_{};

    /** Number of stable entries, including root_; changed only in setup. */
    std::size_t node_count_ = 1U;

    ecLunaNamespaceState state_ = ecLunaNamespaceState::configuring;
};

} // namespace nsLunaPLC
