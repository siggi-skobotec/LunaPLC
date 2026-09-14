/*
 * Copyright 2024-2025 NXP
 * Copyright 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 *
 * L260007_V40 early initialization for the MCUboot image. The clock and
 * voltage transition follows Zephyr's NXP FRDM-MCXA156 board implementation.
 */

#include <zephyr/devicetree.h>
#include <zephyr/dt-bindings/clock/mcux_lpc_syscon_clock.h>

#include <fsl_clock.h>
#include <fsl_reset.h>
#include <fsl_spc.h>
#include <soc.h>

#define BOOT_CORE_CLOCK_HZ 96000000U

extern uint32_t SystemCoreClock;

void board_early_init_hook(void)
{
	const uint32_t previous_core_hz = CLOCK_GetCoreSysClkFreq();
	spc_active_mode_core_ldo_option_t ldo = {
		.CoreLDOVoltage = kSPC_CoreLDO_NormalVoltage,
		.CoreLDODriveStrength = kSPC_CoreLDO_NormalDriveStrength,
	};
	spc_sram_voltage_config_t sram = {
		.operateVoltage = kSPC_sramOperateAt1P1V,
		.requestVoltageUpdate = true,
	};

	if (previous_core_hz <= BOOT_CORE_CLOCK_HZ) {
		(void)SPC_SetActiveModeCoreLDORegulatorConfig(SPC0, &ldo);
		FMU0->FCTRL = (FMU0->FCTRL & ~(uint32_t)FMU_FCTRL_RWSC_MASK) |
			FMU_FCTRL_RWSC(2U);
		(void)SPC_SetSRAMOperateVoltage(SPC0, &sram);
	}

	CLOCK_SetupFROHFClocking(BOOT_CORE_CLOCK_HZ);
	CLOCK_SetupFRO12MClocking();
	CLOCK_AttachClk(kFRO_HF_to_MAIN_CLK);

	if (previous_core_hz > BOOT_CORE_CLOCK_HZ) {
		FMU0->FCTRL = (FMU0->FCTRL & ~(uint32_t)FMU_FCTRL_RWSC_MASK) |
			FMU_FCTRL_RWSC(2U);
		(void)SPC_SetSRAMOperateVoltage(SPC0, &sram);
		(void)SPC_SetActiveModeCoreLDORegulatorConfig(SPC0, &ldo);
	}

	CLOCK_SetClockDiv(kCLOCK_DivAHBCLK, 1U);
	CLOCK_SetClockDiv(kCLOCK_DivFRO_HF_DIV, 1U);

	/* UART0 pinctrl uses PORT0. */
	RESET_ReleasePeripheralReset(kPORT0_RST_SHIFT_RSTn);
	CLOCK_EnableClock(kCLOCK_GatePORT0);

	/* The MCUboot action hook drives the status output on GPIO3 / PORT3. */
	RESET_ReleasePeripheralReset(kPORT3_RST_SHIFT_RSTn);
	RESET_ReleasePeripheralReset(kGPIO3_RST_SHIFT_RSTn);
	CLOCK_EnableClock(kCLOCK_GatePORT3);
	CLOCK_EnableClock(kCLOCK_GateGPIO3);

	CLOCK_SetClockDiv(kCLOCK_DivLPUART0, 1U);
	CLOCK_AttachClk(kFRO12M_to_LPUART0);
	RESET_ReleasePeripheralReset(kLPUART0_RST_SHIFT_RSTn);

#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(lptmr0)) && \
	DT_PROP(DT_NODELABEL(lptmr0), clk_source) == 0x1
	CLOCK_SetupFRO16KClocking(kCLKE_16K_SYSTEM | kCLKE_16K_COREMAIN);
#elif DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(lptmr0)) && \
	DT_PROP(DT_NODELABEL(lptmr0), clk_source) == 0x3
	CLOCK_SetClockDiv(kCLOCK_DivLPTMR0, 1U);
	CLOCK_AttachClk(kFRO12M_to_LPTMR0);
#endif

#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(ostimer0))
	CLOCK_AttachClk(kCLK_1M_to_OSTIMER);
#endif

	SystemCoreClock = BOOT_CORE_CLOCK_HZ;
}
