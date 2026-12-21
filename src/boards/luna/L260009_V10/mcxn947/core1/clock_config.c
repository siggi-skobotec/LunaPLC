/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "clock_config.h"
#include "../core0/clock_config.h"
#include <stdint.h>
extern uint32_t SystemCoreClock;
void BOARD_InitCore1ClockInfo(void)
{
    /* N947 cores share the main system clock. Core0 is the sole clock owner. */
    SystemCoreClock = BOARD_BOOTCLOCKPLL150M_CORE_CLOCK;
}
