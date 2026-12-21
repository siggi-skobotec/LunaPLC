/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#ifndef LUNA_N947_CORE1_CLOCK_CONFIG_H
#define LUNA_N947_CORE1_CLOCK_CONFIG_H
#ifdef __cplusplus
extern "C" {
#endif
/* Setup only, after Core0 initialized common clocks and released CPU1.
 * Updates CPU1's software clock value. Never touches shared clock registers. */
void BOARD_InitCore1ClockInfo(void);
#ifdef __cplusplus
}
#endif
#endif
