/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cLunaNamespaceNode.hpp
 * Iteration:   1
 * Created:     2026-08-27
 *
 * Description:
 *   Read-only public view and internal tree representation of one LunaPLC
 *   namespace directory or object leaf.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#pragma once

#include "cLunaNamespaceTypes.hpp"

#include <cstddef>


namespace nsLunaPLC
{

class cLunaNamespace;


/**
 * @class cLunaNamespaceNode
 * @brief One uniform non-virtual entry in the global namespace tree.
 *
 * Directory nodes carry only hierarchy. Object leaves carry one typed,
 * non-owning object reference and never have global children. Nodes and their
 * copied names are owned by cLunaNamespace and remain at stable addresses
 * until complete namespace destruction at shutdown/test teardown.
 *
 * Public access is intentionally read-only. Structural mutation is confined
 * to cLunaNamespace so setup sealing cannot be bypassed through node pointers.
 */
class cLunaNamespaceNode final
{
public:
    class cConstIterator final
    {
    public:
        using value_type = cLunaNamespaceNode;
        using reference = const cLunaNamespaceNode&;
        using pointer = const cLunaNamespaceNode*;

        constexpr cConstIterator() noexcept = default;

        explicit constexpr cConstIterator(
            const cLunaNamespaceNode* const node) noexcept
            : node_(node)
        {
        }

        [[nodiscard]]
        reference operator*() const noexcept
        {
            return *node_;
        }

        [[nodiscard]]
        pointer operator->() const noexcept
        {
            return node_;
        }

        cConstIterator& operator++() noexcept
        {
            if (node_ != nullptr)
            {
                node_ = node_->next_sibling_;
            }
            return *this;
        }

        [[nodiscard]]
        friend constexpr bool operator==(
            const cConstIterator lhs,
            const cConstIterator rhs) noexcept
        {
            return lhs.node_ == rhs.node_;
        }

        [[nodiscard]]
        friend constexpr bool operator!=(
            const cConstIterator lhs,
            const cConstIterator rhs) noexcept
        {
            return !(lhs == rhs);
        }

    private:
        const cLunaNamespaceNode* node_ = nullptr;
    };


    /** Lightweight non-owning child range; constructing it never allocates. */
    class cChildrenView final
    {
    public:
        explicit constexpr cChildrenView(
            const cLunaNamespaceNode* const first) noexcept
            : first_(first)
        {
        }

        [[nodiscard]]
        constexpr cConstIterator begin() const noexcept
        {
            return cConstIterator(first_);
        }

        [[nodiscard]]
        constexpr cConstIterator end() const noexcept
        {
            return cConstIterator(nullptr);
        }

    private:
        const cLunaNamespaceNode* first_ = nullptr;
    };


    cLunaNamespaceNode(const cLunaNamespaceNode&) = delete;
    cLunaNamespaceNode& operator=(const cLunaNamespaceNode&) = delete;
    cLunaNamespaceNode(cLunaNamespaceNode&&) = delete;
    cLunaNamespaceNode& operator=(cLunaNamespaceNode&&) = delete;

    [[nodiscard]]
    ecLunaNamespaceEntryType entryType() const noexcept
    {
        return entry_type_;
    }

    [[nodiscard]]
    bool isDirectory() const noexcept
    {
        return entry_type_ == ecLunaNamespaceEntryType::directory;
    }

    [[nodiscard]]
    bool isLeaf() const noexcept
    {
        return entry_type_ == ecLunaNamespaceEntryType::object_leaf;
    }

    /** Root returns an empty name; other names are stable namespace storage. */
    [[nodiscard]]
    cLunaStringView name() const noexcept
    {
        return cLunaStringView(name_, name_length_);
    }

    [[nodiscard]]
    const cLunaNamespaceNode* parent() const noexcept
    {
        return parent_;
    }

    /** Leaves always return an empty range by structural invariant. */
    [[nodiscard]]
    cChildrenView children() const noexcept
    {
        return cChildrenView(first_child_);
    }

    /** Static diagnostic type name for leaves, nullptr for directories. */
    [[nodiscard]]
    const char* objectTypeName() const noexcept
    {
        return (object_type_ != nullptr)
            ? object_type_->diagnostic_name
            : nullptr;
    }

private:
    friend class cLunaNamespace;

    /** Root constructor: no heap work is performed during static startup. */
    cLunaNamespaceNode() noexcept = default;

    /**
     * Construct an unpublished setup node around an already copied name.
     * Ownership of name is transferred to the containing namespace.
     */
    cLunaNamespaceNode(
        char* name,
        std::size_t name_length,
        ecLunaNamespaceEntryType entry_type,
        cLunaNamespaceNode* parent,
        void* object,
        const sLunaNamespaceObjectTypeInfo* object_type) noexcept
        : name_(name),
          name_length_(name_length),
          parent_(parent),
          entry_type_(entry_type),
          object_(object),
          object_type_(object_type)
    {
    }

    /** Namespace-owned copied component; nullptr only for the root. */
    char* name_ = nullptr;
    std::size_t name_length_ = 0U;

    /** Stable tree links; leaves keep first_child_ permanently null. */
    cLunaNamespaceNode* parent_ = nullptr;
    cLunaNamespaceNode* first_child_ = nullptr;
    cLunaNamespaceNode* next_sibling_ = nullptr;

    ecLunaNamespaceEntryType entry_type_ =
        ecLunaNamespaceEntryType::directory;

    /** Borrowed target and its mandatory static-lifetime type proof. */
    void* object_ = nullptr;
    const sLunaNamespaceObjectTypeInfo* object_type_ = nullptr;
};

} // namespace nsLunaPLC
