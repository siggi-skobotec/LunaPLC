/* SPDX-License-Identifier: Apache-2.0 */
#ifndef LUNA_SUPERVISION_MAILBOX_H
#define LUNA_SUPERVISION_MAILBOX_H
#include <stdint.h>
#define LUNA_SUPERVISION_MAGIC UINT32_C(0x4c535631)
#define LUNA_SUPERVISION_FATAL UINT32_C(0xfa170001)
/* LE, 48 bytes, naturally aligned words. Physical location comes from the exact
 * ELF, not a guessed address. Each progress counter has one writer. Fatal
 * fields are committed once by writing fatal last with a hardware barrier.
 * Linux only reads; firmware is sole writer. No pointers or kernel objects. */
struct luna_supervision_mailbox {
    uint32_t magic, version, main_count, communication_count;
    uint32_t fatal, reason, code, param1, param2, uptime_low, uptime_high, reserved;
};
#endif
