/*
 * cUSBService.h
 *
 *  Created on: 24.06.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CORE_USBSERVICE_HPP_
#define LUNA_OS_CORE_USBSERVICE_HPP_

#include <zephyr/kernel.h>

//bool setupUSBService();
bool waitForTerminalDTR(k_timeout_t timeout);
bool confirmRunningFirmwareImage();


#endif /* LUNA_OS_CORE_USBSERVICE_HPP_ */
