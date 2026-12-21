/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "transaction_storage.h"
#include <zephyr/storage/flash_map.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>
#include <psa/crypto.h>
#include <string.h>

BUILD_ASSERT(CONFIG_UPDATEABLE_IMAGE_NUMBER >= 1 && CONFIG_UPDATEABLE_IMAGE_NUMBER <= LUNA_UPDATE_MAX_IMAGES);
static const int slots[][2] = {
    {PARTITION_ID(slot0_partition), PARTITION_ID(slot1_partition)},
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 1
    {PARTITION_ID(slot2_partition), PARTITION_ID(slot3_partition)},
#endif
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 2
    {PARTITION_ID(slot4_partition), PARTITION_ID(slot5_partition)},
#endif
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 3
    {PARTITION_ID(slot6_partition), PARTITION_ID(slot7_partition)},
#endif
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 4
    {PARTITION_ID(slot8_partition), PARTITION_ID(slot9_partition)},
#endif
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 5
    {PARTITION_ID(slot10_partition), PARTITION_ID(slot11_partition)},
#endif
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 6
    {PARTITION_ID(slot12_partition), PARTITION_ID(slot13_partition)},
#endif
#if CONFIG_UPDATEABLE_IMAGE_NUMBER > 7
    {PARTITION_ID(slot14_partition), PARTITION_ID(slot15_partition)},
#endif
};
int luna_tx_area_id(unsigned image, int secondary)
{
    return image < ARRAY_SIZE(slots) && (secondary == 0 || secondary == 1) ? slots[image][secondary] : -1;
}
static int read_area(void *ctx, uint32_t off, void *data, size_t n) { return flash_area_read(ctx, off, data, n); }
static int write_area(void *ctx, uint32_t off, const void *data, size_t n) { return flash_area_write(ctx, off, data, n); }
static int erase_area(void *ctx, uint32_t off, size_t n) { return flash_area_erase(ctx, off, n); }
static int open_journal(const struct flash_area **area, struct luna_journal_io *io)
{
    if (flash_area_open(PARTITION_ID(boot_transaction), area)) return -1;
    const uint32_t bank = (*area)->fa_size / 2;
    const size_t align = flash_area_align(*area);
    struct flash_pages_info page;
    int valid = align && align <= 16 && 16 % align == 0 &&
        bank >= LUNA_JOURNAL_RECORD_BYTES && bank <= 65536 &&
        (*area)->fa_size == 2 * bank && bank % LUNA_JOURNAL_RECORD_BYTES == 0;
    // Both bank boundaries and the end must coincide with erase boundaries.
    for (unsigned i = 0; valid && i < 2; ++i) {
        const off_t start = (*area)->fa_off + i * bank;
        if (flash_get_page_info_by_offs((*area)->fa_dev, start, &page) ||
            page.start_offset != start) valid = 0;
        if (valid && (flash_get_page_info_by_offs((*area)->fa_dev, start + bank - 1, &page) ||
            page.start_offset + page.size != start + bank)) valid = 0;
    }
    if (!valid) { flash_area_close(*area); return -1; }
    *io = (struct luna_journal_io){(void *)*area, bank, read_area, write_area, erase_area};
    return 0;
}
int luna_tx_read(struct luna_update_record *r)
{
    const struct flash_area *area; struct luna_journal_io io;
    if (open_journal(&area, &io)) return -1;
    const int result = luna_journal_read(&io, r);
    flash_area_close(area); return result;
}
int luna_tx_append(struct luna_update_record *r)
{
    const struct flash_area *area; struct luna_journal_io io;
    if (open_journal(&area, &io)) return -1;
    const int result = luna_journal_append(&io, r);
    flash_area_close(area); return result;
}
int luna_tx_initialize(struct luna_update_record *r)
{
    const struct flash_area *area; struct luna_journal_io io;
    if (!r || r->state != LUNA_UPDATE_ACCEPTED || r->count != ARRAY_SIZE(slots) ||
        open_journal(&area, &io)) return -1;
    int result = flash_area_erase(area, 0, area->fa_size);
    if (!result) result = luna_journal_append(&io, r);
    flash_area_close(area); return result;
}
static int open_image(unsigned image, int secondary, const struct flash_area **area)
{
    const int id = luna_tx_area_id(image, secondary);
    return id < 0 ? -1 : flash_area_open(id, area);
}
int luna_tx_image_size(unsigned image, int secondary, uint32_t offset, uint32_t *size)
{
    const struct flash_area *area;
    uint8_t h[32], tlv[4];
    if (!size || open_image(image, secondary, &area)) return -1;
    int result = -1;
    if (offset > area->fa_size || area->fa_size - offset < sizeof(h) ||
        flash_area_read(area, offset, h, sizeof(h)) || sys_get_le32(h) != 0x96f3b83dU) goto out;
    const uint32_t header = sys_get_le16(h + 8), protected = sys_get_le16(h + 10), body = sys_get_le32(h + 12);
    const uint32_t capacity = area->fa_size - offset;
    if (header < 32 || header > capacity || body > capacity - header ||
        protected > capacity - header - body) goto out;
    const uint32_t position = header + body + protected;
    if (capacity - position < 4 || flash_area_read(area, offset + position, tlv, 4) ||
        sys_get_le16(tlv) != 0x6907 || sys_get_le16(tlv + 2) < 4 ||
        sys_get_le16(tlv + 2) > capacity - position) goto out;
    *size = position + sys_get_le16(tlv + 2); result = 0;
out:
    flash_area_close(area); return result;
}
int luna_tx_image_hash(unsigned image, int secondary, uint32_t offset, uint32_t size, uint8_t hash[32])
{
    const struct flash_area *area;
    if (!hash || !size || open_image(image, secondary, &area)) return -1;
    psa_hash_operation_t operation = PSA_HASH_OPERATION_INIT;
    uint8_t buffer[512]; size_t length;
    int result = -1;
    if (offset > area->fa_size || size > area->fa_size - offset ||
        psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&operation, PSA_ALG_SHA_256) != PSA_SUCCESS) goto out;
    for (uint32_t pos = 0; pos < size;) {
        const size_t n = MIN(sizeof(buffer), size - pos);
        if (flash_area_read(area, offset + pos, buffer, n) ||
            psa_hash_update(&operation, buffer, n) != PSA_SUCCESS) goto out;
        pos += n;
    }
    if (psa_hash_finish(&operation, hash, 32, &length) == PSA_SUCCESS && length == 32) result = 0;
out:
    psa_hash_abort(&operation); flash_area_close(area); return result;
}
int luna_tx_matches(const struct luna_update_record *r, int new_images)
{
    uint8_t digest[32];
    if (!r || r->count != ARRAY_SIZE(slots)) return 0;
    for (unsigned i = 0; i < r->count; ++i) {
        uint32_t actual;
        const struct luna_update_image *image = &r->images[i];
        const uint32_t expected = new_images ? image->new_size : image->old_size;
        if (luna_tx_image_size(i, 0, 0, &actual) || actual != expected ||
            luna_tx_image_hash(i, 0, 0, actual, digest) ||
            memcmp(digest, new_images ? image->new_hash : image->old_hash, 32)) return 0;
    }
    return 1;
}
