/*
 * Copyright (c) 2026
 * SPDX-License-Identifier: Apache-2.0
 */

#include <fsl_clock.h>
#include <fsl_rdc.h>

/*
 * The generic i.MX8MM M4 SoC startup deliberately provides this function as
 * a weak board override.  Linux remoteproc starts the M4 after the A53 clock
 * tree is live, so reparenting the shared AHB roots and reprogramming the
 * audio PLLs (the standalone default) is neither required nor safe here.
 *
 * UART2 is Verdin UART1 (diagnostics), UART4 is the E31B DeSAB link.  U-Boot
 * leaves both peripherals accessible only to RDC domain 0.  Without an
 * explicit domain-1 policy, UART register writes by the M4 are discarded and
 * the MCUX UART driver waits forever for software reset completion.
 */
void SOC_ClockInit(void)
{
	rdc_periph_access_config_t peripheral_access = {0};

	CLOCK_EnableClock(kCLOCK_Rdc);
	RDC_GetDefaultPeriphAccessConfig(&peripheral_access);
	peripheral_access.policy = RDC_ACCESS_POLICY(1U, kRDC_ReadWrite);

	peripheral_access.periph = kRDC_Periph_UART2;
	RDC_SetPeriphAccessConfig(RDC, &peripheral_access);
	peripheral_access.periph = kRDC_Periph_UART4;
	RDC_SetPeriphAccessConfig(RDC, &peripheral_access);
	peripheral_access.periph = kRDC_Periph_MU_B;
	RDC_SetPeriphAccessConfig(RDC, &peripheral_access);
	peripheral_access.periph = kRDC_Periph_GPT1;
	RDC_SetPeriphAccessConfig(RDC, &peripheral_access);

	CLOCK_EnableClock(kCLOCK_Mu);

	/* OSC24M is stable before and throughout Linux remoteproc operation. */
	CLOCK_SetRootMux(kCLOCK_RootUart2, kCLOCK_UartRootmuxOsc24M);
	CLOCK_SetRootDivider(kCLOCK_RootUart2, 1U, 1U);
	CLOCK_SetRootMux(kCLOCK_RootUart4, kCLOCK_UartRootmuxOsc24M);
	CLOCK_SetRootDivider(kCLOCK_RootUart4, 1U, 1U);

	/* Keep the interconnects required by the M4 available in low-power modes. */
	CLOCK_EnableClock(kCLOCK_Sim_display);
	CLOCK_EnableClock(kCLOCK_Sim_m);
	CLOCK_EnableClock(kCLOCK_Sim_main);
	CLOCK_EnableClock(kCLOCK_Sim_s);
	CLOCK_EnableClock(kCLOCK_Sim_wakeup);
	CLOCK_EnableClock(kCLOCK_Debug);
	CLOCK_EnableClock(kCLOCK_Dram);
	CLOCK_EnableClock(kCLOCK_Sec_Debug);
}
