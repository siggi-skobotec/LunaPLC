/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cLunaNamespaceTypes.hpp
 * Iteration:   1
 * Created:     2026-08-27
 *
 * Description:
 *   Common result, view and RTTI-free object type contracts for the global
 *   LunaPLC namespace.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>


namespace nsLunaPLC
{

/** Maximum accepted namespace path length, excluding a terminating NUL. */
inline constexpr std::size_t luna_namespace_max_path_length = 1024U;


/** Structural lifecycle of the global namespace tree. */
enum class ecLunaNamespaceState : uint8_t
{
    configuring = 0,
    sealed,
};


/**
 * @brief Structural kind of one namespace entry.
 *
 * This classification deliberately contains no device or subsystem meaning.
 * Concrete object identity belongs to a leaf's sLunaNamespaceObjectTypeInfo.
 */
enum class ecLunaNamespaceEntryType : uint8_t
{
    directory = 0,
    object_leaf,
};


/**
 * @brief Explicit results for tree construction and object resolution.
 *
 * These values describe expected API failures. An impossible internal tree
 * state remains a Luna invariant violation and must not be disguised as one
 * of these ordinary input errors.
 */
enum class ecLunaNamespaceResult : uint8_t
{
    ok = 0,
    invalid_argument,
    invalid_path,
    path_too_long,
    invalid_name,
    not_found,
    not_a_directory,
    not_an_object,
    name_already_exists,
    node_leaf_collision,
    type_mismatch,
    unsupported_subpath,
    allocation_failed,
    namespace_sealed,
    invalid_delegate_result,
};


/**
 * @brief Bounded, non-owning byte view used during path traversal.
 *
 * The view never owns or terminates its bytes. Namespace calls only retain it
 * for the duration of the current operation. Bytes may include values above
 * ASCII; the namespace performs no Unicode interpretation.
 */
class cLunaStringView final
{
public:
    constexpr cLunaStringView() noexcept = default;

    constexpr cLunaStringView(
        const char* const data,
        const std::size_t size) noexcept
        : data_(data),
          size_(size)
    {
    }

    [[nodiscard]]
    constexpr const char* data() const noexcept
    {
        return data_;
    }

    [[nodiscard]]
    constexpr std::size_t size() const noexcept
    {
        return size_;
    }

    [[nodiscard]]
    constexpr bool empty() const noexcept
    {
        return size_ == 0U;
    }

private:
    const char* data_ = nullptr;
    std::size_t size_ = 0U;
};


struct sLunaNamespaceObjectTypeInfo;


/**
 * @brief Type-erased but never type-unknown namespace resolution result.
 *
 * object is borrowed from the owning subsystem. type has static lifetime and
 * is the mandatory proof required before a typed API casts object back to its
 * registered C++ type.
 */
struct sLunaNamespaceResolvedObject
{
    void* object = nullptr;
    const sLunaNamespaceObjectTypeInfo* type = nullptr;
};


/**
 * @brief Callback contract for a leaf-owned subordinate namespace.
 *
 * full_path is the complete validated caller path. subpath starts with '/'
 * and contains the portion beginning immediately after the global leaf.
 * Neither view may be retained. A successful callback must return both a
 * non-null object and matching static-lifetime type information.
 */
using fLunaNamespaceResolveSubpath = ecLunaNamespaceResult (*)(
    void* object,
    cLunaStringView full_path,
    cLunaStringView subpath,
    sLunaNamespaceResolvedObject& resolved) noexcept;


/**
 * @brief Immutable RTTI-free identity and optional delegation behavior.
 *
 * One descriptor instance represents exactly one supported C++ object type.
 * Typed lookup compares descriptor addresses before performing a cast. The
 * diagnostic name is readable metadata only and never establishes identity.
 */
struct sLunaNamespaceObjectTypeInfo
{
    const char* diagnostic_name = nullptr;
    fLunaNamespaceResolveSubpath resolve_subpath = nullptr;
};


/**
 * @brief Opt-in trait for object types publishable in the Luna namespace.
 *
 * A supported type specializes this template, sets supported to true and
 * supplies `static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept`.
 * The default deliberately has no typeInfo(), making accidental publication
 * of unknown types a compile-time error rather than an untyped void pointer.
 */
template<typename T>
struct sLunaNamespaceObjectTraits
{
    static constexpr bool supported = false;
};


/** Return the one immutable descriptor registered for T. */
template<typename T>
[[nodiscard]]
const sLunaNamespaceObjectTypeInfo& lunaNamespaceObjectTypeInfo() noexcept
{
    using tObject = std::remove_cv_t<std::remove_reference_t<T>>;

    static_assert(
        sLunaNamespaceObjectTraits<tObject>::supported,
        "The object type is not registered for the LunaPLC namespace");

    return sLunaNamespaceObjectTraits<tObject>::typeInfo();
}

} // namespace nsLunaPLC
