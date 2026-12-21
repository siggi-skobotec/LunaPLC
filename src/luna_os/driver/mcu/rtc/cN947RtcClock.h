// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <fsl_clock.h>
#include <fsl_vbat.h>

/* RTC register access needs FRO16K in both VBAT and MAIN, independently of
 * the calendar clock mux. Never use CLOCK_SetupClk16KClocking: this SDK helper
 * locks the battery-domain FRO configuration until VBAT POR. No clock gating
 * or VBAT/OSC locks are permitted by the current bring-up contract. */
static inline bool N947_RtcAccessClockReady(void)
{
    const uint32_t mask = VBAT_FROCLKE_CLKE(kCLOCK_Clk16KToVbat | kCLOCK_Clk16KToMain);
    return VBAT_CheckFRO16kEnabled(VBAT0) && (VBAT0->FROCLKE & mask) == mask;
}

/* Setup only. Readback precedes any RTC access; do not touch RTC if it fails.
 * Existing outputs are preserved. No software wait can time out a stalled AHB
 * register transaction, so this prerequisite must also be checked by callers. */
static inline bool N947_EnableRtcAccessClock(void)
{
    VBAT_EnableFRO16k(VBAT0, true);
    VBAT_UngateFRO16k(VBAT0, kVBAT_EnableClockToVddBat | kVBAT_EnableClockToVddMain);
    __DSB();
    if (!N947_RtcAccessClockReady()) return false;
    CLOCK_EnableClock(kCLOCK_Rtc0);
    __DSB();
    return true;
}
