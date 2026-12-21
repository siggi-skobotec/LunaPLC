/* Luna-PLC 0.1.3; Iteration: 1; Created: 2026-09-14
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/autoconf.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <fsl_clock.h>
#include <fsl_port.h>
#include "clock_config.h"
extern uint32_t SystemCoreClock;
void board_early_init_hook(void)
{
#if defined(CONFIG_SOC_MCXN947_CPU0)
    BOARD_BootClockPLL150M();
    /* Zephyr's MCXN flash driver asserts both cache-clear controls after
     * program/erase. The application may inherit them from MCUboot without
     * a hardware reset. Release the completed clear before cyclic execution.
     * MCXNX4XRM rev.6, 5.5.2: LPCAC clear is an active-high pulse; SYSCON
     * NVM_CTRL/ LPCAC_CTRL define zero as no-clear/unclear. Core0 owns this
     * shared state; Core1 must never change it while Core0 is running. */
    __DSB();
    SYSCON->NVM_CTRL &= ~SYSCON_NVM_CTRL_CLR_FLASH_CACHE_MASK;
    SYSCON->LPCAC_CTRL &= ~SYSCON_LPCAC_CTRL_CLR_LPCAC_MASK;
    __DSB();
    __ISB();
#if defined(CONFIG_FLASH)
    /* FMU program/erase needs this independent FRO12M gate even when the
     * system clock is PLL0. Matches the NXP FRDM-MCXN947 reference setup. */
    CLOCK_SetupClockCtrl(SYSCON_CLOCK_CTRL_FRO12MHZ_ENA_MASK);
#endif
    CLOCK_EnableClock(kCLOCK_Gpio0);
    CLOCK_EnableClock(kCLOCK_Gpio3);
    CLOCK_EnableClock(kCLOCK_Port0);
    CLOCK_EnableClock(kCLOCK_Port3);
    PORT_SetPinMux(PORT3, 19U, kPORT_MuxAlt0);
    CLOCK_AttachClk(kFRO12M_to_FLEXCOMM0);
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(lpadc0))
    CLOCK_SetClkDiv(kCLOCK_DivAdc0Clk, 4U);
    CLOCK_AttachClk(kFRO_HF_to_ADC0);
#endif
#if defined(CONFIG_UDC_NXP_EHCI)
    /* SOSC and regulator setup precede this in the common clock setup.
     * USB1 is the physically connected HS controller on this board. */
    SYSCON->CLOCK_CTRL |= SYSCON_CLOCK_CTRL_CLKIN_ENA_MASK |
                          SYSCON_CLOCK_CTRL_CLKIN_ENA_FM_USBH_LPT_MASK;
    CLOCK_EnableClock(kCLOCK_UsbHs);
    CLOCK_EnableClock(kCLOCK_UsbHsPhy);
    CLOCK_EnableUsbhsPhyPllClock(kCLOCK_Usbphy480M, BOARD_XTAL0_CLK_HZ);
    CLOCK_EnableUsbhsClock();
#endif
#else
    /* Core0 owns common clocks, power and Flash setup. No global re-init. */
    BOARD_InitCore1ClockInfo();
    CLOCK_EnableClock(kCLOCK_Gpio0);
    CLOCK_EnableClock(kCLOCK_Port0);
    CLOCK_EnableClock(kCLOCK_Gpio1);
    CLOCK_EnableClock(kCLOCK_Port1);
    /* Core1 UART must not depend on Core0 enabling this peripheral gate. */
    CLOCK_EnableClock(kCLOCK_LPFlexComm0);
    CLOCK_EnableClock(kCLOCK_Gpio4);
    CLOCK_EnableClock(kCLOCK_Port4);
    PORT_SetPinMux(PORT4, 2U, kPORT_MuxAlt0);
    CLOCK_AttachClk(kFRO12M_to_FLEXCOMM0);
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(enet))
    /* Y3 supplies the same external 50 MHz to PHY CLKIN and P1_4. */
    CLOCK_AttachClk(kNONE_to_ENETRMII);
    CLOCK_EnableClock(kCLOCK_Enet);
    SYSCON->PRESETCTRL2 |= SYSCON_PRESETCTRL2_ENET_RST_MASK;
    SYSCON->PRESETCTRL2 &= ~SYSCON_PRESETCTRL2_ENET_RST_MASK;
    SYSCON->ENET_PHY_INTF_SEL = SYSCON_ENET_PHY_INTF_SEL_PHY_SEL(1);
#endif
#endif
}

/* The early hook runs before initialized data is copied. Its SystemCoreClock
 * assignment is consequently overwritten by the SDK default. Restore the
 * measured hardware frequency after C runtime initialization, before drivers. */
static int luna_clock_info_init(void)
{
    SystemCoreClock = CLOCK_GetCoreSysClkFreq();
    return 0;
}
SYS_INIT(luna_clock_info_init, PRE_KERNEL_1, 0);
