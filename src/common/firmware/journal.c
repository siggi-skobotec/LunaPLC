/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "journal.h"
#include <string.h>

#define RECORD_MAGIC 0x544a554cU /* LUJT, little endian */
#define COMMIT_MAGIC 0x434a554cU /* LUJC */
#define CRC_OFFSET 1004U
#define COMMIT_OFFSET 1008U
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (i * 8));
}
static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    while (n--) {
        crc ^= *p++;
        for (unsigned b = 0; b < 8; ++b)
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}
static int valid_io(const struct luna_journal_io *io)
{
    return io && io->read && io->write && io->erase &&
        io->bank_bytes >= LUNA_JOURNAL_RECORD_BYTES &&
        io->bank_bytes <= 65536U && io->bank_bytes % LUNA_JOURNAL_RECORD_BYTES == 0;
}
static int valid_record(const struct luna_update_record *r)
{
    if (!r || r->count == 0 || r->count > LUNA_UPDATE_MAX_IMAGES ||
        r->state < LUNA_UPDATE_PREPARED || r->state > LUNA_UPDATE_FAILED) return 0;
    for (unsigned i = 0; i < r->count; ++i)
        if (!r->images[i].old_size || !r->images[i].new_size) return 0;
    return 1;
}
static int blank(const uint8_t *p)
{
    for (unsigned i = 0; i < LUNA_JOURNAL_RECORD_BYTES; ++i)
        if (p[i] != 0xff) return 0;
    return 1;
}
static void encode(uint8_t *b, const struct luna_update_record *r)
{
    memset(b, 0, LUNA_JOURNAL_RECORD_BYTES);
    put32(b, RECORD_MAGIC); put32(b + 4, 1);
    put32(b + 8, r->sequence); put32(b + 12, (uint32_t)r->state); put32(b + 16, r->count);
    for (unsigned i = 0; i < r->count; ++i) {
        uint8_t *p = b + 32 + i * 72;
        put32(p, r->images[i].old_size); put32(p + 4, r->images[i].new_size);
        memcpy(p + 8, r->images[i].old_hash, 32); memcpy(p + 40, r->images[i].new_hash, 32);
    }
    put32(b + CRC_OFFSET, crc32(b, CRC_OFFSET));
    put32(b + COMMIT_OFFSET, COMMIT_MAGIC);
    put32(b + COMMIT_OFFSET + 4, r->sequence);
    put32(b + COMMIT_OFFSET + 8, ~r->sequence);
    put32(b + COMMIT_OFFSET + 12, get32(b + CRC_OFFSET));
}
static int decode(const uint8_t *b, struct luna_update_record *r)
{
    if (get32(b) != RECORD_MAGIC || get32(b + 4) != 1 ||
        get32(b + COMMIT_OFFSET) != COMMIT_MAGIC ||
        get32(b + 8) != get32(b + COMMIT_OFFSET + 4) ||
        get32(b + 8) != ~get32(b + COMMIT_OFFSET + 8) ||
        get32(b + CRC_OFFSET) != get32(b + COMMIT_OFFSET + 12) ||
        get32(b + CRC_OFFSET) != crc32(b, CRC_OFFSET)) return -1;
    memset(r, 0, sizeof(*r));
    r->sequence = get32(b + 8); r->state = (enum luna_update_state)get32(b + 12);
    r->count = get32(b + 16);
    if (r->count > LUNA_UPDATE_MAX_IMAGES) return -1;
    for (unsigned i = 0; i < r->count; ++i) {
        const uint8_t *p = b + 32 + i * 72;
        r->images[i].old_size = get32(p); r->images[i].new_size = get32(p + 4);
        memcpy(r->images[i].old_hash, p + 8, 32); memcpy(r->images[i].new_hash, p + 40, 32);
    }
    return valid_record(r) ? 0 : -1;
}
/* Sequence comparison is unambiguous: at most 128 records remain in storage. */
static int scan(const struct luna_journal_io *io, struct luna_update_record *out, uint32_t *at)
{
    uint8_t bytes[LUNA_JOURNAL_RECORD_BYTES];
    struct luna_update_record candidate;
    int found = 0, dirty = 0;
    if (!valid_io(io) || !out) return -1;
    for (uint32_t offset = 0; offset < 2 * io->bank_bytes; offset += sizeof(bytes)) {
        if (io->read(io->context, offset, bytes, sizeof(bytes))) return -1;
        if (blank(bytes)) continue;
        dirty = 1;
        if (decode(bytes, &candidate)) continue;
        if (!found || (int32_t)(candidate.sequence - out->sequence) > 0) {
            *out = candidate; *at = offset; found = 1;
        }
    }
    return found ? 0 : (dirty ? -1 : 1);
}
int luna_journal_read(const struct luna_journal_io *io, struct luna_update_record *out)
{
    uint32_t at = 0;
    return scan(io, out, &at);
}
int luna_journal_append(const struct luna_journal_io *io, struct luna_update_record *r)
{
    struct luna_update_record previous;
    uint8_t bytes[LUNA_JOURNAL_RECORD_BYTES];
    uint32_t at = 0, destination = 0;
    if (!valid_io(io) || !valid_record(r)) return -1;
    int status = scan(io, &previous, &at);
    if (status < 0) return -1;
    r->sequence = status == 1 ? 1 : previous.sequence + 1;
    if (status == 0) {
        const uint32_t bank = (at / io->bank_bytes) * io->bank_bytes;
        for (destination = at + sizeof(bytes); destination < bank + io->bank_bytes;
             destination += sizeof(bytes)) {
            if (io->read(io->context, destination, bytes, sizeof(bytes))) return -1;
            if (blank(bytes)) break;
        }
        if (destination == bank + io->bank_bytes) {
            destination = bank == 0 ? io->bank_bytes : 0;
            if (io->erase(io->context, destination, io->bank_bytes)) return -1;
        }
    }
    encode(bytes, r);
    /* The last aligned write commits; previous records survive every prefix. */
    if (io->write(io->context, destination, bytes, COMMIT_OFFSET) ||
        io->write(io->context, destination + COMMIT_OFFSET, bytes + COMMIT_OFFSET, 16)) return -1;
    if (io->read(io->context, destination, bytes, sizeof(bytes)) || decode(bytes, &previous)) return -1;
    return previous.sequence == r->sequence ? 0 : -1;
}
