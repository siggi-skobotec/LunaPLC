/*
 * app.cpp
 *
 *  Created on: 12.05.2026
 *      Author: skoda
 */

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <new>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/init.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/eeprom.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/dfu/mcuboot.h>

#include "luna_os/app/cINA351.hpp"
#include "luna_os/core/cTaskManager.hpp"

#include "luna_os/SPS/Device/Input/cADC.h"
#include "luna_os/SPS/Device/Input/cI2C_TMP117.h"

#include "common/tools.h"

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaOS_app, LOG_LEVEL_DBG);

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
#define FIRMWARE_VER 006

class cSPS: public cvCycleCallback
{
	cINA351 messverstaerker;
	
	cLuna *luna;

	uint32_t cycels = 0U;
	bool boot_image_confirmed = false;
	
	nsSPS::cADC_MCU_Channel *adc_thermocouple = nullptr;
	nsSPS::cADC_MCU_Channel *adc_system_voltage = nullptr;
	
	nsSPS::cI2C_TMP117 		*tmp117 = nullptr;

	static constexpr uint32_t debug_uart_rx_buffer_size = 64U;
	uint8_t debug_uart_rx_buffer[debug_uart_rx_buffer_size] = {};
	struct ring_buf debug_uart_rx_ring = {};
	std::atomic<uint32_t> debug_uart_rx_dropped{0U};

	static constexpr uint32_t data_uart_tx_buffer_size = 1024U;
	uint8_t data_uart_tx_buffer[data_uart_tx_buffer_size] = {};
	struct ring_buf data_uart_tx_ring = {};
	bool data_uart_ready = false;
	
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
	
	const struct gpio_dt_spec thermo_shdn    	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_shdn), gpios);
	const struct gpio_dt_spec thermo_cal     	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_cal),  gpios);
	const struct gpio_dt_spec thermo_gs      	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_gs),   gpios);
	const struct adc_dt_spec  adc_system     	= ADC_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, 0);
	const struct adc_dt_spec  adc_thermo     	= ADC_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, 1);
//	const struct adc_dt_spec  adc_temp       	= ADC_DT_SPEC_GET_BY_NAME(DT_PATH(zephyr_user), adc0_ch_temp);

	const struct device *i2c				 	= DEVICE_DT_GET(DT_NODELABEL(lpi2c2));

	const struct device *luna_uart0_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_uart0));
	const struct device *luna_uart2_data_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_desab_uart2));
	const struct device *luna_1khz_timer = DEVICE_DT_GET(DT_ALIAS(lunaplc_1khztimer));

	static void debugUartIrqCallback(const struct device *dev, void *user_data)
	{
		cSPS *self = static_cast<cSPS *>(user_data);
		if (self != nullptr)
		{
			self->handleDebugUartIrq(dev);
		}
	}

	void handleDebugUartIrq(const struct device *dev)
	{
		(void)uart_err_check(dev);
		(void)uart_irq_update(dev);

		while (uart_irq_is_pending(dev) && uart_irq_rx_ready(dev))
		{
			uint8_t received[16] = {};
			const int count = uart_fifo_read(dev, received, sizeof(received));
			if (count <= 0)
			{
				break;
			}

			const uint32_t stored = ring_buf_put(
			    &this->debug_uart_rx_ring,
			    received,
			    static_cast<uint32_t>(count));
			if (stored < static_cast<uint32_t>(count))
			{
				this->debug_uart_rx_dropped.fetch_add(
				    static_cast<uint32_t>(count) - stored,
				    std::memory_order_relaxed);
			}
		}
	}

	bool setupDebugUart()
	{
		if (!device_is_ready(this->luna_uart0_debug_dev))
		{
			return false;
		}

		ring_buf_init(&this->debug_uart_rx_ring,
		              debug_uart_rx_buffer_size,
		              this->debug_uart_rx_buffer);

		if (uart_irq_callback_user_data_set(
		        this->luna_uart0_debug_dev, &cSPS::debugUartIrqCallback, this) != 0)
		{
			return false;
		}

		uart_irq_rx_enable(this->luna_uart0_debug_dev);
		return true;
	}

	void processDebugUartInput()
	{
		uint8_t received[16] = {};
		bool received_any = false;
		uint32_t count = 0U;

		while ((count = ring_buf_get(
		            &this->debug_uart_rx_ring, received, sizeof(received))) > 0U)
		{
			if (!received_any)
			{
				printk("UART_Incoming\n\r");
				received_any = true;
			}

			for (uint32_t index = 0U; index < count; ++index)
			{
				switch (static_cast<char>(received[index]))
				{
					case 'x':
						this->messverstaerker.cal += 0.5f;
						break;
					case 'y':
						this->messverstaerker.cal -= 0.5f;
						break;
					case 's':
					{
						const int err = eeprom_write(
						    this->eeprom, 0, &this->messverstaerker.cal,
						    sizeof(this->messverstaerker.cal));
						printk("-+*+- Store: %i -+*+-\n\r", err);
						break;
					}
					case 'l':
					{
						const int err = eeprom_read(
						    this->eeprom, 0, &this->messverstaerker.cal,
						    sizeof(this->messverstaerker.cal));
						printk("----- Load: %i -----\n\r", err);
						break;
					}
					default:
						break;
				}
			}
		}

		const uint32_t dropped = this->debug_uart_rx_dropped.exchange(
		    0U, std::memory_order_relaxed);
		if (dropped > 0U)
		{
			printk("Debug UART RX overflow: %u byte(s) lost\n\r", dropped);
		}

		if (received_any)
		{
			char calibration[16] = {};
			writeFloatDecimal(calibration, sizeof(calibration),
			                  this->messverstaerker.cal, 2);
			printk("Calibration: %s\n\r", calibration);
		}
	}

	static void dataUartIrqCallback(const struct device *dev, void *user_data)
	{
		cSPS *self = static_cast<cSPS *>(user_data);
		if (self != nullptr)
		{
			self->handleDataUartIrq(dev);
		}
	}

	void handleDataUartIrq(const struct device *dev)
	{
		(void)uart_irq_update(dev);

		while (uart_irq_is_pending(dev) && uart_irq_tx_ready(dev))
		{
			uint8_t *data = nullptr;
			const uint32_t claimed = ring_buf_get_claim(
			    &this->data_uart_tx_ring, &data, data_uart_tx_buffer_size);

			if (claimed == 0U)
			{
				uart_irq_tx_disable(dev);
				break;
			}

			const int sent = uart_fifo_fill(dev, data, claimed);
			if (sent <= 0)
			{
				(void)ring_buf_get_finish(&this->data_uart_tx_ring, 0U);
				break;
			}

			(void)ring_buf_get_finish(
			    &this->data_uart_tx_ring, static_cast<uint32_t>(sent));
		}

		if (ring_buf_is_empty(&this->data_uart_tx_ring))
		{
			uart_irq_tx_disable(dev);
		}
	}

	bool setupDataUart()
	{
		if (!device_is_ready(this->luna_uart2_data_dev))
		{
			return false;
		}

		ring_buf_init(&this->data_uart_tx_ring,
		              data_uart_tx_buffer_size,
		              this->data_uart_tx_buffer);

		if (uart_irq_callback_user_data_set(
		        this->luna_uart2_data_dev, &cSPS::dataUartIrqCallback, this) != 0)
		{
			return false;
		}

		uart_irq_rx_disable(this->luna_uart2_data_dev);
		uart_irq_tx_disable(this->luna_uart2_data_dev);
		this->data_uart_ready = true;
		return true;
	}

	bool dataUartWrite(const uint8_t *data, uint32_t size)
	{
		if (!this->data_uart_ready || data == nullptr ||
		    ring_buf_space_get(&this->data_uart_tx_ring) < size)
		{
			return false;
		}

		if (ring_buf_put(&this->data_uart_tx_ring, data, size) != size)
		{
			return false;
		}

		uart_irq_tx_enable(this->luna_uart2_data_dev);
		return true;
	}

	bool dataUartPrintf(const char *format, ...)
	{
		char buffer[128] = {};
		va_list args;
		va_start(args, format);
		const int length = std::vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);

		if (length < 0 || static_cast<size_t>(length) >= sizeof(buffer))
		{
			return false;
		}

		return this->dataUartWrite(
		    reinterpret_cast<const uint8_t *>(buffer),
		    static_cast<uint32_t>(length));
	}

	template<typename T>
	bool dataUartSendHex(const T &value)
	{
		static constexpr char hex[] = "0123456789ABCDEF";
		char buffer[sizeof(T) * 2U] = {};
		const uint8_t *raw = reinterpret_cast<const uint8_t *>(&value);

		for (size_t index = 0U; index < sizeof(T); ++index)
		{
			buffer[index * 2U] = hex[(raw[index] >> 4U) & 0x0FU];
			buffer[index * 2U + 1U] = hex[raw[index] & 0x0FU];
		}

		return this->dataUartWrite(
		    reinterpret_cast<const uint8_t *>(buffer), sizeof(buffer));
	}
	
public:
	void setup(cLuna* _luna)
	{
		this->luna = _luna;
		
//		const struct device *luna_uart3_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
		
		this->adc_thermocouple 		= new (std::nothrow) nsSPS::cADC_MCU_Channel(0, adc_thermo, 1000);
		this->adc_system_voltage 	= new (std::nothrow) nsSPS::cADC_MCU_Channel(0, adc_system, 1000);
//		this->adc_temp 				= new nsSPS::cADC_MCU_Channel(0, adc_temp, 1000); 
		if (this->adc_thermocouple == nullptr || this->adc_system_voltage == nullptr)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::memory_out_of_memory_fatal,
			    "Application device allocation failed", 0, 0);
			return;
		}
		this->adc_thermocouple->setup();
		
		this->tmp117  				= new (std::nothrow) nsSPS::cI2C_TMP117(i2c, 0x48, 1000);
		if (this->tmp117 == nullptr)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::memory_out_of_memory_fatal,
			    "Application device allocation failed", 0, 0);
			return;
		}

		if (!this->setupDebugUart())
		{
			LOG_ERR("Debug UART RX setup failed");
			k_oops();
			return;
		}

		if (!this->setupDataUart())
		{
			LOG_ERR("Data UART setup failed");
			k_oops();
			return;
		}

		this->luna->scheduleManager.config_mcu(
		    luna_1khz_timer, nsLunaPLC::ecTimerMode::DYNAMIC_TOP);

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
			/* Reaching the first cyclic processing pass proves that board setup,
			 * LunaOS setup and the 1-kHz scheduler have all started. Image
			 * acceptance is project policy and therefore stays out of LunaOS.
			 */
			if (!this->boot_image_confirmed)
			{
				if (!boot_is_img_confirmed() && boot_write_img_confirmed() != 0)
				{
					LOG_ERR("MCUboot image confirmation failed");
					k_oops();
					return;
				}
				this->boot_image_confirmed = true;
				LOG_INF("MCUboot image confirmed");
			}

			this->messverstaerker.tick();
			this->processDebugUartInput();
			
			this->cycels++;
			if(!(this->cycels % 100))
			{
				//Timer				
				printk(" --------------------------------------- \n\r");
				printk("%s-%i-", LUNA_ID, FIRMWARE_VER);
				printk("Time: %is\n\r", static_cast<int>(this->luna->ms()/1000));
				//this->uart_debug->printf(buffer, uart_buffer_size_debug_tx,"Activtime us/s: %i\n\r", this->luna->us_activ_per_second);
				
				const uint16_t smbs = 16;
				char buffer1[smbs] = {};
//				char buffer2[smbs] = {};
				
				//this->adc_system_voltage->getAverageString(buffer1, smbs, 1u);
				//this->adc_system_voltage->getStringError(buffer2, smbs, 1u);
				writeFloatDecimal(buffer1, smbs, this->adc_system_voltage->getAveragedFloatValue()*16.0f/1000.0f, 1);
				printk("System Voltage: %s V\n\r", buffer1);
/*				this->uart_debug->printf(buffer, buffer_size,"Send: >>");
				this->uart_debug->printf(buffer, buffer_size,"XA");
				this->uart_debug->sendHex(adc_system_voltage->getAveragedFloatValue());
				this->uart_debug->printf(buffer, buffer_size,"XB");
				this->uart_debug->sendHex(adc_system_voltage->getFloatError());
				this->uart_debug->printf(buffer, buffer_size,"<< \n\r"); //*/
//				this->uart_desab->printf(buffer, buffer_size,"XB");
//				this->uart_desab->sendHex(adc_system_voltage->getFloatError()); //*/
				
				float result = this->typJ_uV_to_TempDiff_Fast(messverstaerker.get_value());
				float board = this->tmp117->get_temp();
				writeFloatDecimal(buffer1, smbs, this->messverstaerker.signal.value, 1);
				printk("Spannung %smV \n\r", buffer1);
				writeFloatDecimal(buffer1, smbs, this->messverstaerker.get_value()*1000.0f, 1);
				printk("Kor. Thermospannung %suV \n\r", buffer1);
				writeFloatDecimal(buffer1, smbs, board, 1);
				printk("Board Temperatur: %s °C\n\r", buffer1);
				writeFloatDecimal(buffer1, smbs, board+result, 1);
				printk("Messpunkt Temperatur %s °C\n\r", buffer1);
//				this->uart_debug->printf(buffer, buffer_size,"Multiplikator: %i\n\r", this->messverstaerker.gain);
//				this->uart_debug->printf(buffer, buffer_size,"Send: >>");
//				this->uart_debug->printf(buffer, buffer_size,"XC");
//				this->uart_debug->sendHex(board);
//				this->uart_debug->printf(buffer, buffer_size,"XD");
//				this->uart_debug->sendHex(board+result);
//				this->uart_debug->printf(buffer, buffer_size,"<< \n\r"); //*/

//				this->uart_desab->printf(buffer, buffer_size,"System Voltage: %s V ± %s mV \n\r", buffer1, buffer2);

//				this->adc_thermal->getAverageString(buffer1, smbs, 1u);
//				this->adc_thermal->getStringError(buffer2, smbs, 1u);
//				this->uart_debug->printf(buffer, buffer_size,"Thermo ADC: %s mV ± %s mV \n\r", buffer1, buffer2);
//				this->uart_desab->printf(buffer, buffer_size,"Thermo ADC: %s mV ± %s mV \n\r", buffer1, buffer2);

				//this->uart_debug->printf(buffer, buffer_size,"Temperatur: %.1f °C\n\r", this->tmp117->get_temp());
//				this->uart_debug->printf(buffer, buffer_size,"Hilfs Temperatur: %.1f °C\n\r", this->readMcuTemperature());
//				this->uart_debug->printf(buffer, buffer_size,"\n\r");  //*/
//				this->uart_desab->printf(buffer, buffer_size,"System Voltage: %.1f V ± %.1f mV \n\r", this->adc_system_voltage->getAveragedFloatValue()*0.016f, this->adc_system_voltage->getFloatError()*16);
//				this->uart_desab->printf(buffer, buffer_size,"Hilfs Temperatur: %.1f °C\n\r", this->readMcuTemperature()); //*/

				/* Keep the established raw UART data format used by the receiver. */
				(void)this->dataUartPrintf("%s-%i-", LUNA_ID, FIRMWARE_VER);
				(void)this->dataUartPrintf("XT");
				(void)this->dataUartSendHex(this->luna->ms());
				(void)this->dataUartPrintf("XA");
				(void)this->dataUartSendHex(
				    this->adc_system_voltage->getAveragedFloatValue());
				(void)this->dataUartPrintf("XB");
				(void)this->dataUartSendHex(board);
				(void)this->dataUartPrintf("XC");
				(void)this->dataUartSendHex(
				    this->messverstaerker.get_value() * 1000.0f);
				(void)this->dataUartPrintf("XD");
				(void)this->dataUartSendHex(result);

				this->cycels = 0;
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

void LunaOS_board_system_loop(uint32_t ms)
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
