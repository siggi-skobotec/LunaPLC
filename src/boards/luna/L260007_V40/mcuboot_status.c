/*
 * Copyright 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

#include <bootutil/mcuboot_status.h>

LOG_MODULE_REGISTER(mcuboot_board_status, LOG_LEVEL_INF);

#define MCUBOOT_STATUS_LED_NODE DT_ALIAS(mcuboot_led0)

static const struct gpio_dt_spec status_output =
	GPIO_DT_SPEC_GET(MCUBOOT_STATUS_LED_NODE, gpios);
static bool status_output_ready;

static void status_output_set(int value)
{
	if (status_output_ready) {
		(void)gpio_pin_set_dt(&status_output, value);
	}
}

void mcuboot_status_change(mcuboot_status_type_t status)
{
	if (!status_output_ready) {
		if (!device_is_ready(status_output.port)) {
			LOG_ERR("MCUboot status GPIO is not ready");
			return;
		}

		if (gpio_pin_configure_dt(&status_output, GPIO_OUTPUT_INACTIVE) != 0) {
			LOG_ERR("MCUboot status GPIO configuration failed");
			return;
		}

		status_output_ready = true;
	}

	switch (status) {
	case MCUBOOT_STATUS_STARTUP:
	case MCUBOOT_STATUS_UPGRADING:
		status_output_set(1);
		break;

	case MCUBOOT_STATUS_BOOTABLE_IMAGE_FOUND:
		status_output_set(0);
		break;

	case MCUBOOT_STATUS_NO_BOOTABLE_IMAGE_FOUND:
	case MCUBOOT_STATUS_BOOT_FAILED:
		status_output_set(1);
		break;

	default:
		break;
	}
}
