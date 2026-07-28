/*
 * cUSBService.cpp
 *
 *  Created on: 24.06.2026
 *      Author: skoda
 */



 #include <zephyr/device.h>
 #include <zephyr/kernel.h>
 #include <zephyr/drivers/uart.h>

 #include <zephyr/usb/usbd.h>

 #include <zephyr/logging/log.h>
 
 #include <zephyr/dfu/mcuboot.h>
 
/*
 LOG_MODULE_REGISTER(luna_usb_service, LOG_LEVEL_INF);

 namespace
 {
 	/ *
 	 * Achtung:
 	 * VID/PID hier erstmal nur für Labor/Bring-up.
 	 * Für echte Produkte brauchst du eine saubere VID/PID-Strategie.
 	 * /
// 	constexpr uint16_t luna_usb_vid = 0x1209;  // Platzhalter / pid.codes-Bereich
// 	constexpr uint16_t luna_usb_pid = 0x0001;  // Platzhalter
	
	/ *****
	 * Wird später durch ein eigenes Produktmarket ersetzt.
	 * Ist ideal für Firmwareudates mit NXP kompatiblen Updatern.
	 * /
	constexpr uint16_t luna_usb_vid = 0x1FC9;   // Hier NXP
	constexpr uint16_t luna_usb_pid = 0x0021;   // USB Composite Device 

 	USBD_DEVICE_DEFINE(
 		luna_usbd,
 		DEVICE_DT_GET(DT_NODELABEL(usb)),
 		luna_usb_vid,
 		luna_usb_pid
 	);

 	USBD_DESC_LANG_DEFINE(luna_usb_lang);
 	USBD_DESC_MANUFACTURER_DEFINE(luna_usb_mfr, "SkoBoTec UG");
 	USBD_DESC_PRODUCT_DEFINE(luna_usb_product, "Luna Service USB");

 	USBD_DESC_CONFIG_DEFINE(luna_usb_fs_cfg_desc, "Luna FS Configuration");

 	constexpr uint8_t luna_usb_attributes = 0u;
 	constexpr uint16_t luna_usb_max_power_ma = 100u;

 	USBD_CONFIGURATION_DEFINE(
 		luna_usb_fs_config,
 		luna_usb_attributes,
 		luna_usb_max_power_ma,
 		&luna_usb_fs_cfg_desc
 	);

 	const char* const luna_usb_class_blocklist[] = {
 		nullptr
 	};

 	const struct device* const terminal_uart =
 		DEVICE_DT_GET(DT_NODELABEL(cdc_acm_uart0));

// 	const struct device* const dfu_uart =
// 		DEVICE_DT_GET(DT_NODELABEL(cdc_acm_uart1));
 }

bool setupUSBService()
 {
 	if(!device_is_ready(terminal_uart))
 	{
 		LOG_ERR("USB terminal CDC ACM device not ready");
 		return false;
 	}

/ * 	if(!device_is_ready(dfu_uart))
 	{
 		LOG_ERR("USB DFU CDC ACM device not ready");
 		return false;
 	} // * /

 	int ret = usbd_add_descriptor(&luna_usbd, &luna_usb_lang);
 	if(ret != 0)
 	{
 		LOG_ERR("usbd_add_descriptor(lang) failed: %d", ret);
 		return false;
 	}

 	ret = usbd_add_descriptor(&luna_usbd, &luna_usb_mfr);
 	if(ret != 0)
 	{
 		LOG_ERR("usbd_add_descriptor(manufacturer) failed: %d", ret);
 		return false;
 	}

 	ret = usbd_add_descriptor(&luna_usbd, &luna_usb_product);
 	if(ret != 0)
 	{
 		LOG_ERR("usbd_add_descriptor(product) failed: %d", ret);
 		return false;
 	}

 	ret = usbd_add_configuration(
 		&luna_usbd,
 		USBD_SPEED_FS,
 		&luna_usb_fs_config
 	);

 	if(ret != 0)
 	{
 		LOG_ERR("usbd_add_configuration(FS) failed: %d", ret);
 		return false;
 	}

 	ret = usbd_register_all_classes(
 		&luna_usbd,
 		USBD_SPEED_FS,
 		1,
 		luna_usb_class_blocklist
 	);

 	if(ret != 0)
 	{
 		LOG_ERR("usbd_register_all_classes(FS) failed: %d", ret);
 		return false;
 	}

 	ret = usbd_init(&luna_usbd);
 	if(ret != 0)
 	{
 		LOG_ERR("usbd_init() failed: %d", ret);
 		return false;
 	}

 	ret = usbd_enable(&luna_usbd);
 	if(ret != 0)
 	{
 		LOG_ERR("usbd_enable() failed: %d", ret);
 		return false;
 	}

 	return true;
 } //
 
 
 bool waitForTerminalDTR(k_timeout_t timeout)
 {
 	int64_t end_time = k_uptime_get() + k_ticks_to_ms_floor64(timeout.ticks);
 	uint32_t dtr = 0u;

 	while(k_uptime_get() < end_time)
 	{
 		const int ret = uart_line_ctrl_get(
 			terminal_uart,
 			UART_LINE_CTRL_DTR,
 			&dtr
 		);

 		if(ret == 0 && dtr != 0u)
 		{
 			return true;
 		}

 		k_msleep(10);
 	}

 	return false;
 } //*/
 
 
 
 #include <zephyr/dfu/mcuboot.h>

 bool confirmRunningFirmwareImage()
 {
 	if(boot_is_img_confirmed())
 	{
 		return true;
 	}

 	const int ret = boot_write_img_confirmed();
 	if(ret != 0)
 	{
 		printk("MCUboot image confirm failed: %d\n", ret);
 		return false;
 	}

 	printk("MCUboot image confirmed\n");
 	return true;
 }