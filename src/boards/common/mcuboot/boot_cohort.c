/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include <bootutil/bootutil.h>
#include <bootutil/boot_hooks.h>
#include <sysflash/sysflash.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/reboot.h>
#include <string.h>
#include "image_set.h"
#include "transaction_storage.h"
#include <bootutil/bootutil_public.h>

static int area_read(void *context, uint32_t offset, void *data, size_t size)
{
    return flash_area_read(context, offset, data, size);
}

static int coherent_primary_set(void)
{
    uint8_t expected[32], actual[32];
    for (unsigned i = 0; i < CONFIG_UPDATEABLE_IMAGE_NUMBER; ++i) {
        const struct flash_area *area;
        if (flash_area_open(FLASH_AREA_IMAGE_PRIMARY(i), &area)) return 0;
        const int parsed = luna_image_cohort(area_read, (void *)area, area->fa_size, actual);
        flash_area_close(area);
        if (parsed || (i && memcmp(expected, actual, sizeof(actual)))) return 0;
        memcpy(expected, actual, sizeof(expected));
    }
    return 1;
}

static int all_swap_states_clear(void)
{
    for (unsigned i = 0; i < CONFIG_UPDATEABLE_IMAGE_NUMBER; ++i)
        if (boot_swap_type_multi(i) != BOOT_SWAP_TYPE_NONE) return 0;
    return 1;
}
static int baseline(struct luna_update_record *r)
{
    memset(r, 0, sizeof(*r));
    r->state = LUNA_UPDATE_ACCEPTED; r->count = CONFIG_UPDATEABLE_IMAGE_NUMBER;
    for (unsigned i = 0; i < r->count; ++i) {
        struct luna_update_image *image = &r->images[i];
        if (luna_tx_image_size(i, 0, 0, &image->old_size) ||
            luna_tx_image_hash(i, 0, 0, image->old_size, image->old_hash)) return -1;
        image->new_size = image->old_size;
        memcpy(image->new_hash, image->old_hash, 32);
    }
    return luna_tx_initialize(r);
}
static void rollback(struct luna_update_record *r)
{
    if (r && r->state != LUNA_UPDATE_ROLLING_BACK) {
        r->state = LUNA_UPDATE_ROLLING_BACK;
        (void)luna_tx_append(r);
    }
    /* No retry of the failed staged set: pending is written only in PREPARED.
     * Native unconfirmed slots revert on the next MCUboot pass. */
    sys_reboot(SYS_REBOOT_COLD);
}

/* The journal decides the set transaction; native MCUboot exclusively owns
 * per-image swapping, signature/CID checks, trailers and vector-table handoff.
 * No primary bytes are copied by this adapter. */
fih_ret boot_go_hook(struct boot_rsp *rsp)
{
    struct luna_update_record record;
    const int loaded = luna_tx_read(&record);
    if (loaded != 0) {
        /* A torn first baseline is recoverable only with no pending swap.
         * Authenticate all primaries below before recreating the baseline. */
        if (!all_swap_states_clear()) { FIH_RET(FIH_FAILURE); }
    } else {
        if (record.count != CONFIG_UPDATEABLE_IMAGE_NUMBER) { FIH_RET(FIH_FAILURE); }
        switch (record.state) {
        case LUNA_UPDATE_PREPARED:
            if (!luna_tx_matches(&record, 0)) { FIH_RET(FIH_FAILURE); }
            for (unsigned i = 0; i < record.count; ++i)
                if (boot_set_pending_multi(i, 0)) { FIH_RET(FIH_FAILURE); }
            record.state = LUNA_UPDATE_SWAPPING;
            if (luna_tx_append(&record)) { FIH_RET(FIH_FAILURE); }
            break;
        case LUNA_UPDATE_ACCEPTED:
            /* Durable joint acceptance precedes EVERY individual confirmation.
             * Complete interrupted confirmations before native revert decisions. */
            if (!luna_tx_matches(&record, 1)) { FIH_RET(FIH_FAILURE); }
            for (unsigned i = 0; i < record.count; ++i)
                if (boot_set_confirmed_multi(i)) { FIH_RET(FIH_FAILURE); }
            break;
        case LUNA_UPDATE_FAILED:
            if (!luna_tx_matches(&record, 0)) { FIH_RET(FIH_FAILURE); }
            break;
        case LUNA_UPDATE_SWAPPING:
        case LUNA_UPDATE_TESTING:
        case LUNA_UPDATE_ROLLING_BACK:
            break;
        default:
            FIH_RET(FIH_FAILURE);
        }
    }
    FIH_DECLARE(result, FIH_FAILURE);
    FIH_CALL(boot_go, result, rsp);
    if (FIH_NOT_EQ(result, FIH_SUCCESS)) {
        if (loaded == 0 && record.state != LUNA_UPDATE_ACCEPTED && record.state != LUNA_UPDATE_FAILED)
            rollback(&record);
        FIH_RET(result);
    }
    if (!coherent_primary_set()) {
        rollback(loaded == 0 ? &record : NULL);
        FIH_RET(FIH_FAILURE);
    }
    if (loaded != 0) {
        if (baseline(&record)) { FIH_RET(FIH_FAILURE); }
    } else if (record.state == LUNA_UPDATE_SWAPPING && luna_tx_matches(&record, 1)) {
        record.state = LUNA_UPDATE_TESTING;
        if (luna_tx_append(&record)) { FIH_RET(FIH_FAILURE); }
    } else if (record.state == LUNA_UPDATE_SWAPPING || record.state == LUNA_UPDATE_TESTING ||
               record.state == LUNA_UPDATE_ROLLING_BACK) {
        if (!luna_tx_matches(&record, 0)) {
            rollback(&record); FIH_RET(FIH_FAILURE);
        }
        record.state = LUNA_UPDATE_FAILED;
        if (luna_tx_append(&record)) { FIH_RET(FIH_FAILURE); }
    } else if (!luna_tx_matches(&record, record.state == LUNA_UPDATE_ACCEPTED)) {
        FIH_RET(FIH_FAILURE);
    }
    FIH_RET(FIH_SUCCESS);
}
