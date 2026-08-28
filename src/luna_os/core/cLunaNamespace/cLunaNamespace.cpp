/*
 * LunaPLC 0.1.1 - cLunaNamespace.cpp - Iteration 1
 * Created: 2026-08-27
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cLunaNamespace.hpp"

#include <cstring>
#include <new>


namespace nsLunaPLC
{

namespace
{

/** Return the next component and advance position past its separator. */
cLunaStringView nextComponent(
    const cLunaStringView path,
    std::size_t& position) noexcept
{
    const std::size_t begin = position;

    while ((position < path.size()) && (path.data()[position] != '/'))
    {
        ++position;
    }

    const cLunaStringView component(
        path.data() + begin,
        position - begin);

    if (position < path.size())
    {
        ++position;
    }

    return component;
}


bool isReservedNameByte(const unsigned char value) noexcept
{
    return
        (value <= 0x1FU) ||
        (value == 0x7FU) ||
        (value == 0xFFU) ||
        (value == static_cast<unsigned char>('/')) ||
        (value == static_cast<unsigned char>('\\')) ||
        (value == static_cast<unsigned char>('*')) ||
        (value == static_cast<unsigned char>('?'));
}


bool isReservedNavigationName(const cLunaStringView component) noexcept
{
    return
        ((component.size() == 1U) && (component.data()[0] == '.')) ||
        ((component.size() == 2U) &&
         (component.data()[0] == '.') &&
         (component.data()[1] == '.'));
}

} // anonymous namespace


cLunaNamespace::~cLunaNamespace()
{
    destroySubtree(root_.first_child_);
    root_.first_child_ = nullptr;
    node_count_ = 1U;
}


ecLunaNamespaceResult cLunaNamespace::validatePath(
    const char* const path,
    sValidatedPath& validated) noexcept
{
    validated = {};

    if (path == nullptr)
    {
        return ecLunaNamespaceResult::invalid_argument;
    }

    std::size_t length = 0U;
    while ((length <= luna_namespace_max_path_length) &&
           (path[length] != '\0'))
    {
        ++length;
    }

    if (length > luna_namespace_max_path_length)
    {
        return ecLunaNamespaceResult::path_too_long;
    }

    if ((length == 0U) || (path[0] != '/'))
    {
        return ecLunaNamespaceResult::invalid_path;
    }

    validated.view = cLunaStringView(path, length);

    if (length == 1U)
    {
        return ecLunaNamespaceResult::ok;
    }

    validated.has_trailing_separator = path[length - 1U] == '/';

    std::size_t position = 1U;
    while (position < length)
    {
        const std::size_t component_begin = position;
        while ((position < length) && (path[position] != '/'))
        {
            const unsigned char value =
                static_cast<unsigned char>(path[position]);
            if (isReservedNameByte(value))
            {
                return ecLunaNamespaceResult::invalid_name;
            }
            ++position;
        }

        const std::size_t component_length = position - component_begin;
        if (component_length == 0U)
        {
            return ecLunaNamespaceResult::invalid_path;
        }

        const cLunaStringView component(
            path + component_begin,
            component_length);
        if (isReservedNavigationName(component))
        {
            return ecLunaNamespaceResult::invalid_path;
        }

        if (position < length)
        {
            ++position;
            if ((position == length) && validated.has_trailing_separator)
            {
                break;
            }
        }
    }

    return ecLunaNamespaceResult::ok;
}


bool cLunaNamespace::componentEquals(
    const cLunaNamespaceNode& node,
    const cLunaStringView component) noexcept
{
    return
        (node.name_length_ == component.size()) &&
        (std::memcmp(node.name_, component.data(), component.size()) == 0);
}


cLunaNamespaceNode* cLunaNamespace::findChild(
    cLunaNamespaceNode& directory,
    const cLunaStringView component) noexcept
{
    cLunaNamespaceNode* current = directory.first_child_;
    while (current != nullptr)
    {
        if (componentEquals(*current, component))
        {
            return current;
        }
        current = current->next_sibling_;
    }
    return nullptr;
}


const cLunaNamespaceNode* cLunaNamespace::findChild(
    const cLunaNamespaceNode& directory,
    const cLunaStringView component) noexcept
{
    return findChild(
        const_cast<cLunaNamespaceNode&>(directory),
        component);
}


cLunaNamespaceNode* cLunaNamespace::createNode(
    const cLunaStringView name,
    const ecLunaNamespaceEntryType entry_type,
    cLunaNamespaceNode* const parent,
    void* const object,
    const sLunaNamespaceObjectTypeInfo* const object_type) noexcept
{
    char* const copied_name = new (std::nothrow) char[name.size() + 1U];
    if (copied_name == nullptr)
    {
        return nullptr;
    }

    std::memcpy(copied_name, name.data(), name.size());
    copied_name[name.size()] = '\0';

    cLunaNamespaceNode* const node = new (std::nothrow) cLunaNamespaceNode(
        copied_name,
        name.size(),
        entry_type,
        parent,
        object,
        object_type);

    if (node == nullptr)
    {
        delete[] copied_name;
        return nullptr;
    }

    return node;
}


void cLunaNamespace::destroySubtree(cLunaNamespaceNode* current) noexcept
{
    cLunaNamespaceNode* const boundary_parent =
        (current != nullptr) ? current->parent_ : nullptr;

    /*
     * Destruction is iterative and allocation-free. first_child_ is cleared
     * when descending so the parent becomes the natural return marker after
     * its last child/sibling has been released.
     */
    while (current != nullptr)
    {
        if (current->first_child_ != nullptr)
        {
            cLunaNamespaceNode* const child = current->first_child_;
            current->first_child_ = nullptr;
            current = child;
            continue;
        }

        cLunaNamespaceNode* const parent = current->parent_;
        cLunaNamespaceNode* const sibling = current->next_sibling_;
        delete[] current->name_;
        delete current;

        current = (sibling != nullptr)
            ? sibling
            : ((parent == boundary_parent) ? nullptr : parent);
    }
}


ecLunaNamespaceResult cLunaNamespace::appendObject(
    const char* const path,
    void* const object,
    const sLunaNamespaceObjectTypeInfo& object_type) noexcept
{
    if (state_ == ecLunaNamespaceState::sealed)
    {
        return ecLunaNamespaceResult::namespace_sealed;
    }

    if ((object == nullptr) ||
        (object_type.diagnostic_name == nullptr) ||
        (object_type.diagnostic_name[0] == '\0'))
    {
        return ecLunaNamespaceResult::invalid_argument;
    }

    sValidatedPath validated{};
    const ecLunaNamespaceResult validation_result =
        validatePath(path, validated);
    if (validation_result != ecLunaNamespaceResult::ok)
    {
        return validation_result;
    }

    if ((validated.view.size() == 1U) ||
        validated.has_trailing_separator)
    {
        return ecLunaNamespaceResult::invalid_path;
    }

    cLunaNamespaceNode* current = &root_;
    std::size_t position = 1U;

    while (position < validated.view.size())
    {
        const cLunaStringView component =
            nextComponent(validated.view, position);
        const bool is_final = position >= validated.view.size();
        cLunaNamespaceNode* const existing = findChild(*current, component);

        if (existing != nullptr)
        {
            if (is_final)
            {
                return existing->isLeaf()
                    ? ecLunaNamespaceResult::name_already_exists
                    : ecLunaNamespaceResult::node_leaf_collision;
            }

            if (existing->isLeaf())
            {
                return ecLunaNamespaceResult::not_a_directory;
            }

            current = existing;
            continue;
        }

        /*
         * Build the complete missing suffix while detached. Allocation failure
         * can then roll back private setup work without exposing a partial path.
         */
        cLunaNamespaceNode* first_new = nullptr;
        cLunaNamespaceNode* new_parent = current;
        std::size_t created_count = 0U;
        cLunaStringView pending_component = component;
        bool pending_final = is_final;

        while (true)
        {
            cLunaNamespaceNode* const created = createNode(
                pending_component,
                pending_final
                    ? ecLunaNamespaceEntryType::object_leaf
                    : ecLunaNamespaceEntryType::directory,
                new_parent,
                pending_final ? object : nullptr,
                pending_final ? &object_type : nullptr);

            if (created == nullptr)
            {
                if (first_new != nullptr)
                {
                    first_new->parent_ = nullptr;
                    destroySubtree(first_new);
                }
                return ecLunaNamespaceResult::allocation_failed;
            }

            if (first_new == nullptr)
            {
                first_new = created;
            }
            else
            {
                new_parent->first_child_ = created;
            }

            new_parent = created;
            ++created_count;

            if (pending_final)
            {
                break;
            }

            pending_component = nextComponent(validated.view, position);
            pending_final = position >= validated.view.size();
        }

        first_new->parent_ = current;
        first_new->next_sibling_ = current->first_child_;
        current->first_child_ = first_new;
        node_count_ += created_count;
        return ecLunaNamespaceResult::ok;
    }

    return ecLunaNamespaceResult::invalid_path;
}


ecLunaNamespaceResult cLunaNamespace::findNode(
    const char* const path,
    const cLunaNamespaceNode*& node) const noexcept
{
    node = nullptr;

    sValidatedPath validated{};
    const ecLunaNamespaceResult validation_result =
        validatePath(path, validated);
    if (validation_result != ecLunaNamespaceResult::ok)
    {
        return validation_result;
    }

    const cLunaNamespaceNode* current = &root_;
    if (validated.view.size() == 1U)
    {
        node = current;
        return ecLunaNamespaceResult::ok;
    }

    std::size_t position = 1U;
    const std::size_t traversal_end = validated.has_trailing_separator
        ? validated.view.size() - 1U
        : validated.view.size();

    while (position < traversal_end)
    {
        if (current->isLeaf())
        {
            return ecLunaNamespaceResult::not_a_directory;
        }

        const cLunaStringView component =
            nextComponent(cLunaStringView(
                validated.view.data(), traversal_end), position);
        current = findChild(*current, component);
        if (current == nullptr)
        {
            return ecLunaNamespaceResult::not_found;
        }
    }

    if (validated.has_trailing_separator && current->isLeaf())
    {
        return ecLunaNamespaceResult::not_a_directory;
    }

    node = current;
    return ecLunaNamespaceResult::ok;
}


ecLunaNamespaceResult cLunaNamespace::resolveObject(
    const char* const path,
    sLunaNamespaceResolvedObject& resolved) const noexcept
{
    resolved = {};

    sValidatedPath validated{};
    const ecLunaNamespaceResult validation_result =
        validatePath(path, validated);
    if (validation_result != ecLunaNamespaceResult::ok)
    {
        return validation_result;
    }

    const cLunaNamespaceNode* current = &root_;
    if (validated.view.size() == 1U)
    {
        return ecLunaNamespaceResult::not_an_object;
    }

    std::size_t position = 1U;
    const std::size_t traversal_end = validated.has_trailing_separator
        ? validated.view.size() - 1U
        : validated.view.size();

    while (position < traversal_end)
    {
        if (current->isLeaf())
        {
            if (current->object_type_->resolve_subpath == nullptr)
            {
                return ecLunaNamespaceResult::unsupported_subpath;
            }

            const std::size_t subpath_begin = position - 1U;
            const cLunaStringView subpath(
                validated.view.data() + subpath_begin,
                validated.view.size() - subpath_begin);

            const ecLunaNamespaceResult delegate_result =
                current->object_type_->resolve_subpath(
                    current->object_,
                    validated.view,
                    subpath,
                    resolved);

            if (delegate_result != ecLunaNamespaceResult::ok)
            {
                resolved = {};
                return delegate_result;
            }

            if ((resolved.object == nullptr) || (resolved.type == nullptr))
            {
                resolved = {};
                return ecLunaNamespaceResult::invalid_delegate_result;
            }

            return ecLunaNamespaceResult::ok;
        }

        const cLunaStringView component =
            nextComponent(cLunaStringView(
                validated.view.data(), traversal_end), position);
        current = findChild(*current, component);
        if (current == nullptr)
        {
            return ecLunaNamespaceResult::not_found;
        }
    }

    if (validated.has_trailing_separator)
    {
        return current->isLeaf()
            ? ecLunaNamespaceResult::not_a_directory
            : ecLunaNamespaceResult::not_an_object;
    }

    if (current->isDirectory())
    {
        return ecLunaNamespaceResult::not_an_object;
    }

    resolved.object = current->object_;
    resolved.type = current->object_type_;
    return ecLunaNamespaceResult::ok;
}


ecLunaNamespaceResult cLunaNamespace::seal() noexcept
{
    state_ = ecLunaNamespaceState::sealed;
    return ecLunaNamespaceResult::ok;
}

} // namespace nsLunaPLC
