/* SPDX-License-Identifier: Apache-2.0 */
#include <bootutil/mcuboot_uuid.h>
#include <zephyr/logging/log.h>
#include "mcuboot_identity.h"
LOG_MODULE_REGISTER(luna_boot_identity, LOG_LEVEL_INF);

fih_ret boot_uuid_init(void)
{
    LOG_INF("LUNA BOOTLOADER 0.1.3 target=%s mcu=%s core=%s",
            LUNA_BOOT_HARDWARE_ID, LUNA_BOOT_MCU, LUNA_BOOT_CORE);
    FIH_RET(FIH_SUCCESS);
}

fih_ret boot_uuid_cid_match(uint32_t image_id, const struct image_uuid *uuid)
{
    static const uint8_t expected[16] = { LUNA_BOOT_CLASS_UUID_BYTES };
    if (image_id != 0 || uuid == NULL) { FIH_RET(FIH_FAILURE); }
    uint8_t difference = 0;
    for (unsigned i = 0; i < sizeof(expected); ++i) difference |= expected[i] ^ uuid->raw[i];
    if (difference != 0) {
        LOG_ERR("Luna firmware hardware/layout mismatch");
        FIH_RET(FIH_FAILURE);
    }
    FIH_RET(FIH_SUCCESS);
}
