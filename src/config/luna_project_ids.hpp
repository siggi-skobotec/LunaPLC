// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>

/**
 * Shared static identities for the current two-node LunaPLC bring-up project.
 * Both participating firmware images include this file through their sole
 * target-local mcu_parameter.h configuration authority.
 */
namespace nsLunaProjectIdentity
{
inline constexpr uint32_t l260007_sensor = 0x26000740U;
inline constexpr uint32_t l260009_controller = 0x26000910U;
inline constexpr uint32_t l260009_e31b = 0x26000911U;
}
