/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "image_set.h"
static uint16_t get16(const uint8_t *p) { return (uint16_t)p[0] | (uint16_t)p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }
int luna_image_field(int (*read)(void *, uint32_t, void *, size_t), void *ctx,
                     uint32_t capacity, uint16_t tag, void *output, size_t output_capacity)
{
    uint8_t h[32], entry[4];
    if (!read || !output || capacity < sizeof(h) || read(ctx, 0, h, sizeof(h)) ||
        get32(h) != 0x96f3b83dU || get16(h + 8) < 32 || get32(h + 12) == 0) return -1;
    const uint32_t header = get16(h + 8), body = get32(h + 12), protected = get16(h + 10);
    if (header > capacity || body > capacity - header || protected < 4 ||
        protected > 4096 || protected > capacity - header - body) return -1;
    uint32_t pos = header + body;
    const uint32_t end = pos + protected;
    if (read(ctx, pos, entry, sizeof(entry)) || get16(entry) != 0x6908 ||
        get16(entry + 2) != protected) return -1;
    pos += 4;
    unsigned found = 0, count = 0, field_length = 0;
    while (pos < end) {
        if (++count > 64 || end - pos < 4 || read(ctx, pos, entry, sizeof(entry))) return -1;
        pos += 4;
        const uint32_t len = get16(entry + 2);
        if (len > end - pos) return -1;
        if (get16(entry) == tag) {
            if (found++ || len == 0 || len > output_capacity || read(ctx, pos, output, len)) return -1;
            field_length = len;
        }
        pos += len;
    }
    return found == 1 ? (int)field_length : -1;
}
int luna_image_cohort(int (*read)(void *, uint32_t, void *, size_t), void *ctx,
                      uint32_t capacity, uint8_t cohort[32])
{
    if (luna_image_field(read, ctx, capacity, 0xa1, cohort, 32) != 32) return -1;
    for (unsigned i = 0; i < 32; ++i)
        if (!((cohort[i] >= '0' && cohort[i] <= '9') ||
              (cohort[i] >= 'a' && cohort[i] <= 'f'))) return -1;
    return 0;
}
