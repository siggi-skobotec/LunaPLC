/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include "apps/L260009_V10/linux/m4_watchdog_policy.h"
int main(void) {
    struct policy p;
    struct luna_supervision_mailbox m={0};
    policy_start(&p,100,false);
    assert(policy_step(&p,219,&m)==HEALTHY);
    assert(policy_step(&p,220,&m)==RESTART_M4);
    policy_start(&p,300,true);
    assert(policy_step(&p,420,&m)==REBOOT_BOARD);
    policy_start(&p,500,false);
    m.magic=LUNA_SUPERVISION_MAGIC; m.version=1;
    m.main_count=1; m.communication_count=1;
    assert(policy_step(&p,501,&m)==HEALTHY);
    m.communication_count++;
    assert(policy_step(&p,516,&m)==RESTART_M4); // timer/worker alone not enough
    m.fatal=LUNA_SUPERVISION_FATAL;
    assert(policy_step(&p,517,&m)==RESTART_M4);
    policy_start(&p,518,true);
    assert(policy_step(&p,519,&m)==REBOOT_BOARD);
    m.fatal=0;
    for (uint64_t t=520;t<=641;++t) {
        m.main_count++; m.communication_count++;
        assert(policy_step(&p,t,&m)==HEALTHY);
    }
    m.fatal=LUNA_SUPERVISION_FATAL;
    assert(policy_step(&p,642,&m)==RESTART_M4); // clean interval re-arms one retry
    m.fatal=0; m.main_count=UINT32_MAX; m.communication_count=UINT32_MAX;
    policy_start(&p,700,false);
    assert(policy_step(&p,701,&m)==HEALTHY);
    m.main_count=0; m.communication_count=0;
    assert(policy_step(&p,702,&m)==HEALTHY); // wrap is progress
    m.main_count++;
    assert(policy_step(&p,717,&m)==RESTART_M4); // worker stall despite Main progress
    policy_start(&p,800,false);
    m.version=99;
    assert(policy_step(&p,920,&m)==RESTART_M4); // unknown ABI cannot prove liveness
    return 0;
}
