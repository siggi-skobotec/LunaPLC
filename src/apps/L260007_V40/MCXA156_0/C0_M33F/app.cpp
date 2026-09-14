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
#include "cThermocoupleMonitor.hpp"
#include "cFirmwareUpdate.hpp"
#include "luna_os/driver/zephyr/USBService.hpp"
#include "config/luna_project_ids.hpp"
#include "luna_os/driver/zephyr/cLunaLogBackend.hpp"
#include "luna_os/cLunaFatal.hpp"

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
#define FIRMWARE_VER 14
#define DATA_FORMAT_VER 6

class cSPS: public cvCycleCallback
{
	cINA351 messverstaerker;
	
	cLuna *luna;

	uint32_t cycels = 0U;
	bool boot_image_confirmed = false;
	
	nsSPS::cADC_MCU_Channel *adc_thermocouple = nullptr;
	nsSPS::cADC_MCU_Channel *adc_system_voltage = nullptr;
	
	nsSPS::cI2C_TMP117 		*tmp117 = nullptr;

	nsCommunicationBuffer::cUART* uart_debug = nullptr;
	nsThermocouple::Monitor monitor;
	uint32_t last_sample_second = 0;
	uint64_t last_adc_ms = 0, last_observed_adc_ms = 0;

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

	bool setupDebugUart()
	{
		using namespace nsMonitor;
		const auto registration = luna->registerDevice(
		    "/dev/uart/0", uart_debug, luna_uart0_debug_dev, 0U);
		if (!registration.succeeded() ||
		    uart_debug->book({115200U, 1024U, 4096U, true}, nullptr) !=
		        nsCommunicationBuffer::ecUARTResult::ok) return false;
		sLunaMonitorSystemSetup setup{};
		setup.identity = {nsLunaProjectIdentity::l260007_sensor, LUNA_ID,
                          __DATE__ " " __TIME__, "0.1.1+14"};
		setup.memory_provider = [](void*) noexcept -> sLunaMonitorMemorySnapshot {
			const auto ram = platformMcu().heapSnapshot();
			return {ram.valid, ram.free_bytes, ram.total_bytes};
		};
		setup.resource_provider = [](void*) noexcept -> sLunaMonitorResources { return {2, 1, 0}; };
		setup.target_session_id = k_cycle_get_32() ^
		    (retainedFatalSnapshot().boot_sequence * 0x9E3779B9U);
		if (!setup.target_session_id) setup.target_session_id = 1;
        if (!luna->configureMonitor(*uart_debug, {}, setup)) return false;
#if defined(CONFIG_LUNA_USB_SERVICE)
#if defined(CONFIG_LUNA_USB_DEBUG)
        static nsCommunicationBuffer::cUART usb_debug(DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0)), 3U);
        if (usb_debug.book({115200U, 1024U, 4096U, true}, nullptr) !=
                nsCommunicationBuffer::ecUARTResult::ok ||
            !luna->configureMonitorPeer(usb_debug, setup)) return false;
#endif
#if defined(CONFIG_LUNA_USB_UPDATE)
        if (!setupFirmwareUpdate(*luna)) return false;
#endif
        if (!setupUSBService()) return false;
#endif
		return
		    monitor.setup(luna->monitorManager(), eeprom, messverstaerker.cal) &&
		    luna->registerMonitorService(monitor) == ecLunaMonitorRegistrationResult::ok &&
		    nsLogging::attach(luna->monitorLoggingService(), *uart_debug);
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
	// Called only in Processing after setup. No new sensor telegrams or EEPROM
	// commands are produced outside MainLoop. Existing bounded UART TX may drain.
	bool maintainStopped() noexcept {
		return device_is_ready(thermo_cal.port) && gpio_pin_set_dt(&thermo_cal, 0) == 0;
	}
	cSPS() noexcept
		: cvCycleCallback(ecSchedulerTaskId::l260007_application)
	{
	}

	void setup(cLuna* _luna)
	{
		this->luna = _luna;
		// Arm before application device setup. Only completed Main cycles feed it.
		if (!luna->configureWatchdog(LUNA_WATCHDOG_TIMEOUT_MS))
		{
			luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			    "MCXA156 WWDT0 setup failed", 0, 0);
			return;
		}
		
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

		if (!this->setupDataUart())
		{
			LOG_ERR("Data UART setup failed");
			k_oops();
			return;
		}

		this->luna->scheduleManager.config_mcu(
		    luna_1khz_timer, nsLunaPLC::ecTimerMode::PERIODIC_RELOAD);

		if (!gpio_is_ready_dt(&this->thermo_shdn))
		{
		    LOG_ERR("GPIO Treiber ist nicht bereit");
		}
		gpio_pin_configure_dt(&this->thermo_shdn, GPIO_OUTPUT_ACTIVE);
		gpio_pin_configure_dt(&this->thermo_cal, GPIO_OUTPUT_INACTIVE);
		gpio_pin_configure_dt(&this->thermo_gs, GPIO_OUTPUT_INACTIVE);
		
		this->messverstaerker.setup(&this->thermo_shdn, &this->thermo_cal, &this->thermo_gs, this->adc_thermocouple);
		this->messverstaerker.set_amplification(false);
		monitor.cal_pin = &this->thermo_cal;
		
		if (!this->setupDebugUart())
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			    "Thermocouple monitor / EEPROM setup failed", 0, 0);
			return;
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

			const uint64_t now_ms = luna->ms();
			if (adc_thermocouple->hasNewValue()) last_adc_ms = now_ms;
			this->messverstaerker.tick();
			const uint32_t second = static_cast<uint32_t>(now_ms / 1000);
			if (second != last_sample_second)
			{
				last_sample_second = second;
				const float board = tmp117->get_temp();
				const bool valid = adc_thermocouple->hasAveragedValue() &&
				    last_adc_ms != 0 && now_ms - last_adc_ms < 1500 &&
				    tmp117->hasFreshValue(now_ms);
				monitor.observeVoltage(second, messverstaerker.signal.value,
				    adc_thermocouple->hasAveragedValue() && last_adc_ms > last_observed_adc_ms && now_ms - last_adc_ms < 1500);
				last_observed_adc_ms = last_adc_ms;
				monitor.history.sample(second, messverstaerker.signal.value, board, valid && monitor.measurementAllowed(second));
				if (valid && monitor.measurementAllowed(second))
				{
					const float voltage = messverstaerker.get_value();
					const float result = typJ_uV_to_TempDiff_Fast(voltage);
					// Immutable receiver contract; firmware revision is separate.
					(void)dataUartPrintf("%s-%i-XT", LUNA_ID, DATA_FORMAT_VER);
					(void)dataUartSendHex(now_ms);
					(void)dataUartPrintf("XA");
					(void)dataUartSendHex(adc_system_voltage->getAveragedFloatValue());
					(void)dataUartPrintf("XB");
                    // Legacy XB is the corrected cold-junction estimate.
                    // Monitor/history above retain the actual TMP117 reading.
                    (void)dataUartSendHex(board + monitor.temperatureOffset());
					(void)dataUartPrintf("XC");
					(void)dataUartSendHex(voltage * 1000.0f);
					(void)dataUartPrintf("XD");
					(void)dataUartSendHex(result);
				}
			}
			monitor.process(second);
		}//if
	}//void
};//class		 
		 
		 
		 
		 
		 
class cLunaApp : public nsLunaPLC::cLuna
{
public: 
	cSPS			sps;
	ecShutdownResult Shutdown() noexcept override
	{ return sps.maintainStopped() ? ecShutdownResult::complete : ecShutdownResult::failed; }
	ecShutdownResult EmergencyStop() noexcept override { return Shutdown(); }
	bool MaintainSafe() noexcept override { return sps.maintainStopped(); }

	void board_setup() override
	{
		
		this->sps.setup(this);
		auto* entry = this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::processing, &this->sps, 50, 1U);
		if (entry != nullptr) { entry->main_program_only = true; }
	}
};

cLunaApp LunaPLC_App;

int main()
{
	LunaPLC_App.start();
	/* Returning would silently terminate Zephyr's main thread. */
	k_oops();
	return 0;
}
