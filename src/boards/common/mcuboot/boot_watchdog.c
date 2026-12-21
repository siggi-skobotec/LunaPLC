/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <bootutil/fault_injection_hardening.h>

/* Override MCUboot's weak Zephyr adapter so a setup/feed failure cannot silently
 * release an application without the required boot supervision. Native MCUboot
 * still chooses the bounded swap-progress feed points. No independent feeder. */
static const struct device *const watchdog = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static int channel = -1;
void mcuboot_watchdog_setup(void)
{
    const struct wdt_timeout_cfg config = {
        .window = {.min = 0, .max = CONFIG_BOOT_WATCHDOG_TIMEOUT_MS},
        .flags = WDT_FLAG_RESET_SOC,
    };
    if (!device_is_ready(watchdog)) FIH_PANIC;
    channel = wdt_install_timeout(watchdog, &config);
    if (channel < 0 || wdt_setup(watchdog, 0)) FIH_PANIC;
}
void mcuboot_watchdog_feed(void)
{
    if (channel < 0 || wdt_feed(watchdog, channel)) FIH_PANIC;
}
