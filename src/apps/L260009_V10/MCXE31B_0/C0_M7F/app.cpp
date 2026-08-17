/*
 * app.cpp
 *
 *  Created on: 12.05.2026
 *      Author: skoda
 */

#include <cmath>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/init.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/eeprom.h>

#include "luna_os/app/cINA351.hpp"
#include "luna_os/core/cTaskManager.hpp"
#include "luna_os/driver/zephyr/cUart.hpp"

#include "luna_os/SPS/Device/Input/cADC.h"

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaPLC_app, LOG_LEVEL_DBG); 

/* Core clock frequency: 96MHz */
#define CLOCK_INIT_CORE_CLOCK               96000000U
#define BOARD_BOOTCLOCKFROHF180M_CORE_CLOCK 96000000U

#include "luna_os/cLuna.hpp"


#define ZEPHYR_USER_NODE DT_NODELABEL(zephyr_user)
#define LUNAPLC_TIMER_NODE DT_ALIAS(lunaplc_1khztimer)



/* Optional: compile-time check */
//BUILD_ASSERT(DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, io_channels),  
//         "zephyr,user node must define io-channels");

using namespace nsLunaPLC;
#define LUNA_ID "L260007_V40"
#define FIRMWARE_VER 003

class cSPS: public cvCycleCallback
{
	cINA351 messverstaerker;
	
	cLuna *luna;

	uint32_t cycels;
	
//	nsSPS::cADC_MCU_Channel *adc_thermocouple = nullptr;
	nsSPS::cADC_MCU_Channel *adc_system_voltage = nullptr;
	
//	nsSPS::cI2C_TMP117 		*tmp117 = nullptr;
	
	nsLunaPLC::nsCommunicationBuffer::cUART  uart_debug;
	nsLunaPLC::nsCommunicationBuffer::cUART  uart_desab;
	
//	const device* eeprom = DEVICE_DT_GET(DT_ALIAS(eeprom_0));


//	const struct device* const mcu_temp_dev  = DEVICE_DT_GET(DT_ALIAS(mcu_temp));

/*	float readMcuTemperature()
	{
	    if (!device_is_ready(mcu_temp_dev)) {
	        printk("MCU temperature sensor not ready\n");
	        return false;
	    }

	    int ret = sensor_sample_fetch(mcu_temp_dev);
	    if (ret != 0) {
	        printk("sensor_sample_fetch failed: %d\n", ret);
	        return false;
	    }

	    struct sensor_value value;

	    ret = sensor_channel_get(
	        mcu_temp_dev,
	        SENSOR_CHAN_DIE_TEMP,
	        &value
	    );

	    if (ret != 0) {
	        printk("sensor_channel_get failed: %d\n", ret);
	        return false;
	    }

	    float fret = static_cast<float>(value.val1) +
			         static_cast<float>(value.val2) / 1000000.0f;

	    return fret;
    }	//*/
	
	static const uint16_t uart_buffer_size_debug_rx = 64;
	static const uint16_t uart_buffer_size_debug_tx = 1024;
	
	uint8_t		uart_debug_rx_buffer[cSPS::uart_buffer_size_debug_rx];
	uint8_t		uart_debug_tx_buffer[cSPS::uart_buffer_size_debug_tx];
	uint8_t		uart_desab_rx_buffer[cSPS::uart_buffer_size_debug_rx];
	uint8_t		uart_desab_tx_buffer[cSPS::uart_buffer_size_debug_tx];

//	const struct gpio_dt_spec thermo_shdn    	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_shdn), gpios);
//	const struct gpio_dt_spec thermo_cal     	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_cal),  gpios);
//	const struct gpio_dt_spec thermo_gs      	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_gs),   gpios);
//	const struct adc_dt_spec  adc_thermo     	= ADC_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, 1);
//	const struct adc_dt_spec  adc_temp       	= ADC_DT_SPEC_GET_BY_NAME(DT_PATH(zephyr_user), adc0_ch_temp);

//	const struct device *i2c				 	= DEVICE_DT_GET(DT_NODELABEL(lpi2c2));

	const struct device 			*luna_uart0_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_uart0));
//	const struct device 			*luna_uart2_DeSAB_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_desab_uart2));

	const struct gpio_dt_spec 		 led_status 			= GPIO_DT_SPEC_GET(DT_ALIAS(led_status), gpios);		
	const struct gpio_dt_spec 		 led_info   		   	= GPIO_DT_SPEC_GET(DT_ALIAS(led_info), gpios);
	const struct gpio_dt_spec 		 led_error 				= GPIO_DT_SPEC_GET(DT_ALIAS(led_error), gpios);		
	const struct gpio_dt_spec 		 led_power   		   	= GPIO_DT_SPEC_GET(DT_ALIAS(led_power), gpios);
	const struct device				*LunaPLC_1kHz_timer 	= DEVICE_DT_GET(LUNAPLC_TIMER_NODE);
	
	
public:
	void setup(cLuna* _luna)
	{
		this->luna = _luna;
		
//		const struct device *luna_uart3_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
		
//		this->adc_thermocouple 		= new nsSPS::cADC_MCU_Channel(0, adc_thermo, 1000); 
//		this->adc_system_voltage 	= new nsSPS::cADC_MCU_Channel(0, adc_system, 1000); 
//		this->adc_temp 				= new nsSPS::cADC_MCU_Channel(0, adc_temp, 1000); 
//		this->adc_thermocouple->setup();
		
//		this->tmp117  				= new nsSPS::cI2C_TMP117(i2c, 0x48, 1000);
		
		this->uart_debug.setup(luna_uart0_debug_dev, this->uart_debug_rx_buffer, uart_buffer_size_debug_rx, this->uart_debug_tx_buffer, cSPS::uart_buffer_size_debug_tx);
//		this->uart_desab.setup(luna_uart2_DeSAB_dev, this->uart_desab_rx_buffer, uart_buffer_size_debug_rx, this->uart_desab_tx_buffer, cSPS::uart_buffer_size_debug_tx);

/*		if (!gpio_is_ready_dt(&this->thermo_shdn))
		{
		    LOG_ERR("GPIO Treiber ist nicht bereit");
		} //*/

		if (!gpio_is_ready_dt(&this->led_status))
		{
			printk("Status LED GPIO not ready\n");
			while(true);
			return;
		}//

		int ret = gpio_pin_configure_dt(&this->led_status, GPIO_OUTPUT_INACTIVE);
		if (ret != 0)
		{
			printk("Status LED configure failed: %d\n", ret);
			while(true);
			return;	
		} //

		gpio_pin_configure_dt(&this->led_info, GPIO_OUTPUT_ACTIVE);
		gpio_pin_configure_dt(&this->led_power, GPIO_OUTPUT_ACTIVE);
		gpio_pin_configure_dt(&this->led_error, GPIO_OUTPUT_ACTIVE);
//		gpio_pin_configure_dt(&this->thermo_cal, GPIO_OUTPUT_INACTIVE);
//		gpio_pin_configure_dt(&this->thermo_gs, GPIO_OUTPUT_INACTIVE);
		
//		this->messverstaerker.setup(&this->thermo_shdn, &this->thermo_cal, &this->thermo_gs, this->adc_thermocouple);
//		this->messverstaerker.set_calibration(false);
//		this->messverstaerker.set_amplification(false);
		
/*		if (!device_is_ready(this->eeprom))
		{
			LOG_ERR("FATAl: EEPROM not ready");
			while(true);
		} //*/
		
/*		eeprom_read(eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal)); 
		if(std::isnan(this->messverstaerker.cal) || (this->messverstaerker.cal < 0.0f) || (this->messverstaerker.cal > 2000.0f))
		{
			this->messverstaerker.cal = 274.0f;
			eeprom_write(this->eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal));			
			LOG_INF("Calibration Data not valid. Store default calibration Data");
		} //*/
		
		this->luna->scheduleManager.config_mcu(
			LunaPLC_1kHz_timer,
			nsLunaPLC::ecTimerMode::PERIODIC_RELOAD
		);
	}
	
	void onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override
	{
//		LOG_INF("Test: %i", this->luna->ms());
		if(cycle_slot == ecTaskQueue::processing)
		{
			if(!((this->luna->ms()-2)%1000))
			{
				gpio_pin_toggle_dt(&this->led_info);
				gpio_pin_toggle_dt(&this->led_status);
				LOG_INF("Luna ms=%llu Zephyr ms=%lld",
				        this->luna->ms(),
				        k_uptime_get());
			}
		}
	}//void
};//class		 
		 
class cLunaApp : public nsLunaPLC::cLuna
{
public: 
	cSPS			sps;

	void board_setup() override
	{
		this->sps.setup(this);
		this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::processing, &this->sps, 50, 0);
	}
};

cLunaApp LunaPLC_App;

int main()
{
	LunaPLC_App.start();
	
	__ASSERT(true, "main -> left SPS-Programm. Should never happen");
	while (true)
	{
	}
}


