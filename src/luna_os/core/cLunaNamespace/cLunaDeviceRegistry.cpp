/*
 * LunaPLC 0.1.1 - cLunaDeviceRegistry.cpp - Iteration 1
 * Created: 2026-08-27
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cLunaDeviceRegistry.hpp"


namespace nsLunaPLC
{

cLunaDeviceRegistry::~cLunaDeviceRegistry()
{
    /* Complete shutdown/test teardown; successful entries are never removed. */
    while (first_device_ != nullptr)
    {
        sOwnedDevice* const current = first_device_;
        first_device_ = current->next;

        current->destroy(current->object);
        delete current;
    }

    device_count_ = 0U;
}

} // namespace nsLunaPLC
