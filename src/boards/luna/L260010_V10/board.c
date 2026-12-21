/* SPDX-License-Identifier: Apache-2.0 */

#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <fsl_clock.h>
#include <fsl_reset.h>
#include <fsl_spc.h>

#define XTAL_HZ 8000000U
#define CORE_HZ DT_PROP(DT_NODELABEL(cpu0), clock_frequency)

void board_early_init_hook(void)
{
	const spc_active_mode_core_ldo_option_t core_ldo = {
		.CoreLDOVoltage = kSPC_CoreLDO_OverDriveVoltage,
		.CoreLDODriveStrength = kSPC_CoreLDO_NormalDriveStrength,
	};
	spc_sram_voltage_config_t sram = {
		.operateVoltage = kSPC_sramOperateAt1P2V,
		.requestVoltageUpdate = true,
	};
	/* MCXA346_clock.mex: 8 MHz × 45 / (1 × 2) = 180 MHz. */
	const pll_setup_t pll = {
		.pllctrl = SCG_SPLLCTRL_SOURCE(0U) | SCG_SPLLCTRL_BYPASSPOSTDIV2_MASK |
			   SCG_SPLLCTRL_SELP(12U) | SCG_SPLLCTRL_SELI(25U),
		.pllndiv = SCG_SPLLNDIV_NDIV(1U),
		.pllpdiv = SCG_SPLLPDIV_PDIV(2U),
		.pllmdiv = SCG_SPLLMDIV_MDIV(45U),
		.pllRate = CORE_HZ,
	};

	/* Apply the voltage and memory timings before raising the core clock. */
	if (SPC_SetActiveModeCoreLDORegulatorConfig(SPC0, &core_ldo) != kStatus_Success) {
		k_panic();
	}
	FMU0->FCTRL = (FMU0->FCTRL & ~FMU_FCTRL_RWSC_MASK) | FMU_FCTRL_RWSC(4U);
	SPC_SetSRAMOperateVoltage(SPC0, &sram);

	/* Start on FRO12M so that reinitializing PLL1 is safe after a debugger reset. */
	CLOCK_SetupFRO12MClocking();
	CLOCK_AttachClk(kFRO12M_to_MAIN_CLK);
	CLOCK_SetClockDiv(kCLOCK_DivAHBCLK, 1U);
	if (CLOCK_SetupFROHFClocking(45000000U) != kStatus_Success) {
		k_panic();
	}

	RESET_ReleasePeripheralReset(kPORT0_RST_SHIFT_RSTn);
	RESET_ReleasePeripheralReset(kPORT1_RST_SHIFT_RSTn);
	CLOCK_EnableClock(kCLOCK_GatePORT0);
	CLOCK_EnableClock(kCLOCK_GatePORT1);
	/* P1_30/31 are analog oscillator pins at mux 0 with digital input disabled. */
	PORT1->PCR[30] &= ~(PORT_PCR_MUX_MASK | PORT_PCR_IBE_MASK);
	PORT1->PCR[31] &= ~(PORT_PCR_MUX_MASK | PORT_PCR_IBE_MASK);

	if (CLOCK_SetupExtClocking(XTAL_HZ) != kStatus_Success ||
	    CLOCK_SetPLL1Freq(&pll) != kStatus_PLL_Success) {
		k_panic();
	}
	SCG0->SOSCCSR |= SCG_SOSCCSR_SOSCSTEN_MASK;
	/* LPSPI0 needs 90 MHz for the finer WS2812 timing steps. */
	CLOCK_SetClockDiv(kCLOCK_DivPLL1CLK, 2U);
	CLOCK_AttachClk(kPll1Clk_to_MAIN_CLK);
	SystemCoreClock = CLOCK_GetCoreSysClkFreq();

	RESET_ReleasePeripheralReset(kGPIO1_RST_SHIFT_RSTn);
	CLOCK_EnableClock(kCLOCK_GateGPIO1);
	/* Keep CTIMER0 and both UARTs at 18 MHz. */
	CLOCK_SetClockDiv(kCLOCK_DivCTIMER0, 5U);
	CLOCK_AttachClk(kPll1ClkDiv_to_CTIMER0);
	RESET_ReleasePeripheralReset(kCTIMER0_RST_SHIFT_RSTn);

	CLOCK_SetClockDiv(kCLOCK_DivLPUART0, 5U);
	CLOCK_AttachClk(kPll1ClkDiv_to_LPUART0);
	RESET_ReleasePeripheralReset(kLPUART0_RST_SHIFT_RSTn);
	CLOCK_SetClockDiv(kCLOCK_DivLPUART1, 5U);
	CLOCK_AttachClk(kPll1ClkDiv_to_LPUART1);
	RESET_ReleasePeripheralReset(kLPUART1_RST_SHIFT_RSTn);

	CLOCK_SetClockDiv(kCLOCK_DivLPI2C0, 1U);
	CLOCK_AttachClk(kCLK_IN_to_LPI2C0);
	RESET_ReleasePeripheralReset(kLPI2C0_RST_SHIFT_RSTn);
	CLOCK_SetClockDiv(kCLOCK_DivLPSPI0, 1U);
	CLOCK_AttachClk(kPll1ClkDiv_to_LPSPI0);
	RESET_ReleasePeripheralReset(kLPSPI0_RST_SHIFT_RSTn);
	RESET_ReleasePeripheralReset(kDMA0_RST_SHIFT_RSTn);
}
