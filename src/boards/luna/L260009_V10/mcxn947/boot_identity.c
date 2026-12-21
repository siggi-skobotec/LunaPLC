/* Luna-PLC 0.1.3; Iteration: 1; Created: 2026-09-14
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#include <bootutil/mcuboot_uuid.h>
#include "boot_identity.h"
fih_ret boot_uuid_init(void) { FIH_RET(FIH_SUCCESS); }
fih_ret boot_uuid_cid_match(uint32_t image_id, const struct image_uuid *uuid)
{
    if (image_id >= 2 || !uuid) { FIH_RET(FIH_FAILURE); }
    uint8_t difference = 0;
    for (unsigned i = 0; i < 16; ++i) difference |= luna_boot_cid[image_id][i] ^ uuid->raw[i];
    if (difference) { FIH_RET(FIH_FAILURE); }
    FIH_RET(FIH_SUCCESS);
}
