// SPDX-License-Identifier: Apache-2.0
#include "USBService.hpp"
#include "USBTrace.hpp"
#if defined(CONFIG_LUNA_USB_SERVICE)
#include <zephyr/device.h>
#include <zephyr/usb/usbd.h>
USBD_DEVICE_DEFINE(luna_usb, DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
                   CONFIG_LUNA_USB_VID, CONFIG_LUNA_USB_PID);
USBD_DESC_LANG_DEFINE(luna_lang);
USBD_DESC_MANUFACTURER_DEFINE(luna_mfr, "SkoBoTec UG");
USBD_DESC_PRODUCT_DEFINE(luna_product, "Luna service (development)");
USBD_DESC_SERIAL_NUMBER_DEFINE(luna_serial);
#if defined(CONFIG_LUNA_USB_DEBUG)
USBD_DESC_CONFIG_DEFINE(luna_config_desc, "Debug + SMP update");
#else
USBD_DESC_CONFIG_DEFINE(luna_config_desc, "SMP update only");
#endif
USBD_CONFIGURATION_DEFINE(luna_config, USB_SCD_SELF_POWERED, 100, &luna_config_desc);
USBD_DESC_CONFIG_DEFINE(luna_hs_config_desc, "Luna service HS");
USBD_CONFIGURATION_DEFINE(luna_hs_config, USB_SCD_SELF_POWERED, 100, &luna_hs_config_desc);
bool setupUSBService() noexcept
{
    static const char* const blocklist[] = {nullptr};
    if (usbd_add_descriptor(&luna_usb, &luna_lang) ||
        usbd_add_descriptor(&luna_usb, &luna_mfr) ||
        usbd_add_descriptor(&luna_usb, &luna_product) ||
        usbd_add_descriptor(&luna_usb, &luna_serial) ||
        usbd_add_configuration(&luna_usb, USBD_SPEED_FS, &luna_config) ||
        usbd_register_all_classes(&luna_usb, USBD_SPEED_FS, 1, blocklist)) return false;
    usbd_device_set_code_triple(&luna_usb, USBD_SPEED_FS, USB_BCC_MISCELLANEOUS, 2, 1);
    if (USBD_SUPPORTS_HIGH_SPEED && usbd_caps_speed(&luna_usb) == USBD_SPEED_HS) {
        if (usbd_add_configuration(&luna_usb, USBD_SPEED_HS, &luna_hs_config) ||
            usbd_register_all_classes(&luna_usb, USBD_SPEED_HS, 1, blocklist)) return false;
        usbd_device_set_code_triple(&luna_usb, USBD_SPEED_HS, USB_BCC_MISCELLANEOUS, 2, 1);
    }
    usbd_self_powered(&luna_usb, true);
    const bool ok = usbd_init(&luna_usb) == 0 && usbd_enable(&luna_usb) == 0;
#if defined(CONFIG_LUNA_USB_TRACE)
    if (ok) setupUSBTrace();
#endif
    return ok;
}
#endif
