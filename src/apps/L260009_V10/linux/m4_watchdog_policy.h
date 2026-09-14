/* SPDX-License-Identifier: Apache-2.0 */
#ifndef M4_WATCHDOG_POLICY_H
#define M4_WATCHDOG_POLICY_H
#include <stdbool.h>
#include <stdint.h>
#include "luna_os/driver/mcu/supervision_mailbox.h"
enum action { HEALTHY, RESTART_M4, REBOOT_BOARD };
struct policy {
    uint64_t start, main_at, comm_at, healthy_since;
    uint32_t main_count, comm_count;
    bool seen_main, seen_comm, attempted;
};
static inline void policy_start(struct policy *p, uint64_t now, bool attempted) {
    *p = (struct policy){.start=now, .main_at=now, .comm_at=now,
        .attempted=attempted};
}
static inline enum action policy_step(struct policy *p, uint64_t now,
                                      const struct luna_supervision_mailbox *m) {
    bool valid = m->magic == LUNA_SUPERVISION_MAGIC && m->version == 1;
    if (valid && m->fatal == LUNA_SUPERVISION_FATAL)
        return p->attempted ? REBOOT_BOARD : RESTART_M4;
    if (valid && m->main_count != p->main_count) {
        p->main_count=m->main_count; p->main_at=now; p->seen_main=true;
    }
    if (valid && m->communication_count != p->comm_count) {
        p->comm_count=m->communication_count; p->comm_at=now; p->seen_comm=true;
    }
    bool fresh = valid && p->seen_main && p->seen_comm &&
        now-p->main_at < 15 && now-p->comm_at < 15;
    if (fresh) {
        if (!p->healthy_since) p->healthy_since=now;
        if (now-p->healthy_since >= 120) p->attempted=false;
    } else {
        p->healthy_since=0;
        if (now-p->start >= 120 || (p->seen_main && p->seen_comm))
            return p->attempted ? REBOOT_BOARD : RESTART_M4;
    }
    return HEALTHY;
}
#endif
