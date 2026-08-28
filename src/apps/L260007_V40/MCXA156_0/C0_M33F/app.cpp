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
#include "luna_os/SPS/Device/Input/cI2C_TMP117.h"

#include "common/tools.h"

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaRTOS_app, LOG_LEVEL_DBG); 

/* Core clock frequency: 96MHz */
#define CLOCK_INIT_CORE_CLOCK               96000000U
#define BOARD_BOOTCLOCKFROHF180M_CORE_CLOCK 96000000U

#include "luna_os/cLuna.hpp"


#define ZEPHYR_USER_NODE DT_NODELABEL(zephyr_user)

/* Optional: compile-time check */
BUILD_ASSERT(DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, io_channels),  
         "zephyr,user node must define io-channels");

using namespace nsLunaPLC;
#define LUNA_ID "L260007_V40"
#define FIRMWARE_VER 003

class cSPS: public cvCycleCallback
{
	cINA351 messverstaerker;
	
	cLuna *luna;

	uint32_t cycels;
	
	nsSPS::cADC_MCU_Channel *adc_thermocouple = nullptr;
	nsSPS::cADC_MCU_Channel *adc_system_voltage = nullptr;
	
	nsSPS::cI2C_TMP117 		*tmp117 = nullptr;
	
	nsLunaPLC::nsCommunicationBuffer::cUART  uart_debug;
	nsLunaPLC::nsCommunicationBuffer::cUART  uart_desab;
	
	const device* eeprom = DEVICE_DT_GET(DT_ALIAS(eeprom_0));


	const struct device* const mcu_temp_dev  = DEVICE_DT_GET(DT_ALIAS(mcu_temp));

	float typJ_uV_to_TempDiff_Fast(float v_mV)
	{
	    // Neu optimierte Koeffizienten für ein Polynom 2. Grades (0-500°C)
	    // Erwartet die Eingabe direkt in Millivolt (mV)
	    const float a1 = 19.542f;
	    const float a2 = -0.1652f;
	    
	    // t = a1*v + a2*v^2 -> Berechnet über einfache Multiplikationen
	    float temp_diff = v_mV * (a1 + a2 * v_mV);
	    
	    return temp_diff;
	}	
		
	float readMcuTemperature()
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
	}	
	
	static const uint16_t uart_buffer_size_debug_rx = 64;
	static const uint16_t uart_buffer_size_debug_tx = 1024;
	
	uint8_t		uart_debug_rx_buffer[cSPS::uart_buffer_size_debug_rx];
	uint8_t		uart_debug_tx_buffer[cSPS::uart_buffer_size_debug_tx];
	uint8_t		uart_desab_rx_buffer[cSPS::uart_buffer_size_debug_rx];
	uint8_t		uart_desab_tx_buffer[cSPS::uart_buffer_size_debug_tx];

	const struct gpio_dt_spec thermo_shdn    	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_shdn), gpios);
	const struct gpio_dt_spec thermo_cal     	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_cal),  gpios);
	const struct gpio_dt_spec thermo_gs      	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_gs),   gpios);
	const struct adc_dt_spec  adc_system     	= ADC_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, 0);
	const struct adc_dt_spec  adc_thermo     	= ADC_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, 1);
//	const struct adc_dt_spec  adc_temp       	= ADC_DT_SPEC_GET_BY_NAME(DT_PATH(zephyr_user), adc0_ch_temp);

	const struct device *i2c				 	= DEVICE_DT_GET(DT_NODELABEL(lpi2c2));

	const struct device *luna_uart0_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_uart0));
	const struct device *luna_uart2_DeSAB_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_desab_uart2));
	
public:
	void setup(cLuna* _luna)
	{
		this->luna = _luna;
		
//		const struct device *luna_uart3_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
		
		this->adc_thermocouple 		= new nsSPS::cADC_MCU_Channel(0, adc_thermo, 1000); 
		this->adc_system_voltage 	= new nsSPS::cADC_MCU_Channel(0, adc_system, 1000); 
//		this->adc_temp 				= new nsSPS::cADC_MCU_Channel(0, adc_temp, 1000); 
		this->adc_thermocouple->setup();
		
		this->tmp117  				= new nsSPS::cI2C_TMP117(i2c, 0x48, 1000);
		
		this->uart_debug.setup(luna_uart0_debug_dev, this->uart_debug_rx_buffer, uart_buffer_size_debug_rx, this->uart_debug_tx_buffer, cSPS::uart_buffer_size_debug_tx);
		this->uart_desab.setup(luna_uart2_DeSAB_dev, this->uart_desab_rx_buffer, uart_buffer_size_debug_rx, this->uart_desab_tx_buffer, cSPS::uart_buffer_size_debug_tx);

		if (!gpio_is_ready_dt(&this->thermo_shdn))
		{
		    LOG_ERR("GPIO Treiber ist nicht bereit");
		}
		gpio_pin_configure_dt(&this->thermo_shdn, GPIO_OUTPUT_ACTIVE);
		gpio_pin_configure_dt(&this->thermo_cal, GPIO_OUTPUT_INACTIVE);
		gpio_pin_configure_dt(&this->thermo_gs, GPIO_OUTPUT_INACTIVE);
		
		this->messverstaerker.setup(&this->thermo_shdn, &this->thermo_cal, &this->thermo_gs, this->adc_thermocouple);
		this->messverstaerker.set_calibration(false);
		this->messverstaerker.set_amplification(false);
		
		if (!device_is_ready(this->eeprom))
		{
			LOG_ERR("FATAl: EEPROM not ready");
			while(true);
		}
		
		eeprom_read(eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal)); 
		if(std::isnan(this->messverstaerker.cal) || (this->messverstaerker.cal < 0.0f) || (this->messverstaerker.cal > 2000.0f))
		{
			this->messverstaerker.cal = 274.0f;
			eeprom_write(this->eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal));			
			LOG_INF("Calibration Data not valid. Store default calibration Data");
		}
	}
	
	void onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override
	{
		if(cycle_slot == ecTaskQueue::processing)
		{
			this->messverstaerker.tick();
			
			this->cycels++;
			if(!(this->cycels % 100))
			{
				const uint16_t buffer_size = 128;
				char buffer[buffer_size];

				//Timer				
				this->uart_debug.printf(buffer, buffer_size," --------------------------------------- \n\r");
				this->uart_debug.printf(buffer, buffer_size,"%s-%i-", LUNA_ID, FIRMWARE_VER);
				this->uart_debug.printf(buffer, buffer_size,"Time: %is\n\r", static_cast<int>(this->luna->ms()/1000));
				//this->uart_debug.printf(buffer, uart_buffer_size_debug_tx,"Activtime us/s: %i\n\r", this->luna->us_activ_per_second);
				
				const uint16_t smbs = 16;
				char buffer1[smbs] = {};
//				char buffer2[smbs] = {};
				
				//this->adc_system_voltage->getAverageString(buffer1, smbs, 1u);
				//this->adc_system_voltage->getStringError(buffer2, smbs, 1u);
				writeFloatDecimal(buffer1, smbs, this->adc_system_voltage->getAveragedFloatValue()*16.0f/1000.0f, 1);
				this->uart_debug.printf(buffer, buffer_size,"System Voltage: %s V\n\r", buffer1);
/*				this->uart_debug.printf(buffer, buffer_size,"Send: >>");
				this->uart_debug.printf(buffer, buffer_size,"XA");
				this->uart_debug.sendHex(adc_system_voltage->getAveragedFloatValue());
				this->uart_debug.printf(buffer, buffer_size,"XB");
				this->uart_debug.sendHex(adc_system_voltage->getFloatError());
				this->uart_debug.printf(buffer, buffer_size,"<< \n\r"); //*/
//				this->uart_desab.printf(buffer, buffer_size,"XB");
//				this->uart_desab.sendHex(adc_system_voltage->getFloatError()); //*/
				
				float result = this->typJ_uV_to_TempDiff_Fast(messverstaerker.get_value());
				float board = this->tmp117->get_temp();
				writeFloatDecimal(buffer1, smbs, this->messverstaerker.signal.value, 1);
				this->uart_debug.printf(buffer, buffer_size,"Spannung %smV \n\r", buffer1);
				writeFloatDecimal(buffer1, smbs, this->messverstaerker.get_value()*1000.0f, 1);
				this->uart_debug.printf(buffer, buffer_size,"Kor. Thermospannung %suV \n\r", buffer1);
				writeFloatDecimal(buffer1, smbs, board, 1);
				this->uart_debug.printf(buffer, buffer_size,"Board Temperatur: %s °C\n\r", buffer1);
				writeFloatDecimal(buffer1, smbs, board+result, 1);
				this->uart_debug.printf(buffer, buffer_size,"Messpunkt Temperatur %s °C\n\r", buffer1);
//				this->uart_debug.printf(buffer, buffer_size,"Multiplikator: %i\n\r", this->messverstaerker.gain);
//				this->uart_debug.printf(buffer, buffer_size,"Send: >>");
//				this->uart_debug.printf(buffer, buffer_size,"XC");
//				this->uart_debug.sendHex(board);
//				this->uart_debug.printf(buffer, buffer_size,"XD");
//				this->uart_debug.sendHex(board+result);
//				this->uart_debug.printf(buffer, buffer_size,"<< \n\r"); //*/

//				this->uart_desab.printf(buffer, buffer_size,"System Voltage: %s V ± %s mV \n\r", buffer1, buffer2);

//				this->adc_thermal->getAverageString(buffer1, smbs, 1u);
//				this->adc_thermal->getStringError(buffer2, smbs, 1u);
//				this->uart_debug.printf(buffer, buffer_size,"Thermo ADC: %s mV ± %s mV \n\r", buffer1, buffer2);
//				this->uart_desab.printf(buffer, buffer_size,"Thermo ADC: %s mV ± %s mV \n\r", buffer1, buffer2);

  			  //this->uart_debug.printf(buffer, buffer_size,"Temperatur: %.1f °C\n\r", this->tmp117->get_temp());
//				this->uart_debug.printf(buffer, buffer_size,"Hilfs Temperatur: %.1f °C\n\r", this->readMcuTemperature());
//				this->uart_debug.printf(buffer, buffer_size,"\n\r");  //*/
//				this->uart_desab.printf(buffer, buffer_size,"System Voltage: %.1f V ± %.1f mV \n\r", this->adc_system_voltage->getAveragedFloatValue()*0.016f, this->adc_system_voltage->getFloatError()*16);
//				this->uart_desab.printf(buffer, buffer_size,"Hilfs Temperatur: %.1f °C\n\r", this->readMcuTemperature()); //*/

				/**
				 * SEND DeSAB
				 */
				this->uart_desab.printf(buffer, buffer_size,"%s-%i-", LUNA_ID, FIRMWARE_VER);
				
				// XT == Systemspannung
				this->uart_desab.printf(buffer, buffer_size,"XT");
				this->uart_desab.sendHex(this->luna->ms());

				// XA == Systemspannung
				this->uart_desab.printf(buffer, buffer_size,"XA");
				this->uart_desab.sendHex(adc_system_voltage->getAveragedFloatValue());
				
				// XB == Board_Temp
				this->uart_desab.printf(buffer, buffer_size,"XB");
				this->uart_desab.sendHex(board);
				
				// XC == Thermospannung in uV
				this->uart_desab.printf(buffer, buffer_size,"XC");
				this->uart_desab.sendHex(this->messverstaerker.get_value()*1000.0f);
				
				// XD == Temperatur am Messpunkt
				this->uart_desab.printf(buffer, buffer_size,"XD");
				this->uart_desab.sendHex(result);
				
				
				this->cycels = 0;
				
				char c;
				if(this->uart_debug.rx_resived_bytes() > 0)
				{
					this->uart_debug.printf(buffer, buffer_size,"UART_Incomming\n\r");
					while (this->uart_debug.pop_char(&c))  // solange noch Daten im Puffer sind
					{
						if(c == 'x')
						{
							this->messverstaerker.cal += 0.5f;
						}
						if(c == 'y')
						{
							this->messverstaerker.cal -= 0.5f;
						}
						if(c == 's')
						{
							int err = eeprom_write(this->eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal));							
							this->uart_debug.printf(buffer, buffer_size,"-+*+- Store: %i -+*+-\n\r", err);
						}
						if(c == 'l')
						{
							int err = eeprom_read(eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal));							
							this->uart_debug.printf(buffer, buffer_size,"----- Load: %i -----\n\r", err);
						}
					}
					this->uart_debug.printf(buffer, buffer_size,"Calibration: %.2f\n\r", this->messverstaerker.cal);
				}
			}//if
		}//if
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
/*
uint32_t thermo_buffer;

void LunaRTOS_board_system_loop(uint32_t ms)
{
	thermo.measure();
	thermo_buffer += thermo.adc_raw;


	if(!(ms%1000))
	{
		printk("internel Time: %i \n", ms);

		printk("Thermobuffer: %i \n", thermo_buffer);

		float raw = thermo_buffer / 1000.0f;

		float u_mv_ad = (raw*2048/65536.0f);
		printk("Adwandler: %.1f mV\n", static_cast<double>(u_mv_ad));

		float e_mv = (u_mv_ad - 255.0f)/20.0f;
		printk("Thermospannung: %.3f mV\n", static_cast<double>(e_mv));

		float delta_t_c = (18.898973f * e_mv) - (0.0253502f * e_mv * e_mv);
		
		printk("DeltaT = %.1f °C\n", delta_t_c);
		printk("---------------------------\n\n");

		thermo_buffer = 0;
	}
}

*/
