/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#ifndef LUNA_FIRMWARE_JOURNAL_H
#define LUNA_FIRMWARE_JOURNAL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define LUNA_UPDATE_MAX_IMAGES 8
#define LUNA_JOURNAL_RECORD_BYTES 1024U
enum luna_update_state {
    LUNA_UPDATE_PREPARED = 1,
    LUNA_UPDATE_SWAPPING,
    LUNA_UPDATE_TESTING,
    LUNA_UPDATE_ACCEPTED,
    LUNA_UPDATE_ROLLING_BACK,
    LUNA_UPDATE_FAILED
};
struct luna_update_image {
    uint32_t old_size, new_size;
    uint8_t old_hash[32], new_hash[32];
};
struct luna_update_record {
    uint32_t sequence;
    enum luna_update_state state;
    uint32_t count;
    struct luna_update_image images[LUNA_UPDATE_MAX_IMAGES];
};
/* Two equally sized erase banks. Each bank is an integral number of records
 * and independently erasable. Writes must support aligned 16-byte units;
 * erased bytes are 0xff. Callbacks return zero on success. No allocation.
 * The owner serializes all calls, exclusively outside ISR/realtime callbacks.
 * After any write error, re-read before deciding whether a commit succeeded. */
struct luna_journal_io {
    void *context;
    uint32_t bank_bytes;
    int (*read)(void *, uint32_t, void *, size_t);
    int (*write)(void *, uint32_t, const void *, size_t);
    int (*erase)(void *, uint32_t, size_t);
};
/* 0: valid record, 1: completely erased journal, -1: I/O/corruption/config.
 * Torn uncommitted records are ignored if a previous valid record exists.
 * An empty-but-dirty journal fails closed: factory initialization is explicit. */
int luna_journal_read(const struct luna_journal_io *, struct luna_update_record *);
/* Append a record, assigning its sequence. Never erases the newest valid bank.
 * 0 means a committed record was read back and verified; -1 means failure. */
int luna_journal_append(const struct luna_journal_io *, struct luna_update_record *);
#ifdef __cplusplus
}
#endif
#endif
