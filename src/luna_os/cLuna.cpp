/*
 * cLuna.cpp
 *
 *  Created on: 13.05.2026
 *      Author: skoda
 */

#include <zephyr/kernel.h> 
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/counter.h>
#include <zephyr/sys/printk.h>
#include <zephyr/toolchain.h>
#include <zephyr/sys/__assert.h>
#include <zephyr/logging/log.h>

//#include "core/cTimer1kHz.hpp"
#include "cLuna.hpp" 
//#include "luna_os/core/USBService.hpp"

#define LUNARTOS_STATUS_LED_NODE DT_ALIAS(lunartos_statusled)

#if !DT_NODE_HAS_STATUS(LUNARTOS_STATUS_LED_NODE, okay)
#error "Unsupported board: led0 alias is not defined"
#endif

LOG_MODULE_REGISTER(LunaRTOS, LOG_LEVEL_DBG); 

static const struct gpio_dt_spec status_led =
							GPIO_DT_SPEC_GET(LUNARTOS_STATUS_LED_NODE, gpios);		
							
extern void	LunaRTOS_board_setup();
extern void LunaRTOS_board_system_loop(uint32_t ms);

namespace nsLunaRTOS
{
	cLuna *sgLuna = nullptr;	
}

 
/**
 * @brief Initializes the board clock configuration.
 *
 * This function is provided by the Zephyr board configuration and is expected
 * to configure the MCU clock tree before peripheral drivers are initialized.
 *
 * The implementation is board-specific and typically generated or adapted from
 * the vendor clock configuration tool.
 *
 * @note The implementation is provided by clock_config.c. C linkage is required
 *       here to avoid C++ name mangling when referenced from C++ code.
 */

void nsLunaRTOS::cLuna::setup()
{
	int32_t ret;
	
	////////////////////////////////////////////////////	
	// USB
	/*bool usb_ok = setupUSBService();	
	
	if(usb_ok)
	{
		(void) waitForTerminalDTR(K_MSEC(1500));
		printk("Luna USB terminal active\n");
	}//*/
	
	////////////////////////////////////////////////////	
	// GPIO
	if (!gpio_is_ready_dt(&status_led))
	{
		printk("Status LED GPIO not ready\n");
		while(true);
		return;
	}//

	ret = gpio_pin_configure_dt(&status_led, GPIO_OUTPUT_INACTIVE);
	if (ret != 0)
	{
		printk("Status LED configure failed: %d\n", ret);
		while(true);
		return;	
	} //
		


	////////////////////////////////////////////////////	
	// 1kHz TIMER 
	//this->timer_1khz.setup(this);
	
	////////////////////////////////////////////////////	
	// Initialize the scheduler before cyclic execution starts.
	// The cLuna instance is passed as the system callback object so that the
	// scheduler root entries can call OS-level hooks for FastRun, Input,
	// Processing and Output.
	this->scheduleManager.init(this);
	
	////////////////////////////////////////////////////	
	// Constom Board Setup 
	LOG_INF("Starte Boardsetup");
	this->board_setup();

}

/*
void nsLunaRTOS::cLuna::main_waiting_loop()
{
	
	while (true)
	{
		k_sem_take(&luna_1khz_sem, K_FOREVER);
		this->main_1kHz_timer_loop();
	}
}

void nsLunaRTOS::cLuna::main_1kHz_timer_loop()
{
	if((this->ms % 1000) == 0)
	{
		gpio_pin_toggle_dt(&status_led);
		//LOG_INF("ok");
	}

	//LunaRTOS_board_system_loop(this->ms);
}//*/

void nsLunaRTOS::cLuna::__watchdog_reset()
{
    /*
     * Dummy implementation.
     *
     * Later this method will reset/feed the hardware watchdog.
     */
}

void nsLunaRTOS::cLuna::onTaskManagerCycle(
    nsLunaRTOS::ecTaskQueue task_queue,
    uint32_t callback_id
)
{
    switch (task_queue)
    {
        case nsLunaRTOS::ecTaskQueue::fast_run:
            this->_ms++;
			//this->onFastRunHook();
            if(!(this->_ms % 1000))
			{
				// einmal pro Sekunde.
	//			this->us_activ_per_second = this->us_activ_running;
	//			this->us_activ_running = 0;
			}
			break;

        case nsLunaRTOS::ecTaskQueue::input:
            //this->onInputPhaseHook();
            break;

        case nsLunaRTOS::ecTaskQueue::processing:
            //this->onProcessingPhaseHook();
            break;

        case nsLunaRTOS::ecTaskQueue::output:
            //this->onOutputPhaseHook();
            break;
    }

    (void)callback_id;
}


void nsLunaRTOS::cLuna::start()
{
	sgLuna = this;
	
	LOG_INF("Starte LunaRTOS");
	this->setup();

	LOG_INF("Starte Abgeschlosse. SPS loop Startet.");
	
	//Übergebe die Macht an den Scheduler
	this->scheduleManager.schedulerLoop(this);
}

/*
void nsLunaRTOS::cLuna::handleSystemMassage(ecSystemMessageCode error_code, const char* system_massage, uint32_t param1, uint32_t param2)
{
	printf(ANSI_LIGHTGREEN "LunaRTOS" ANSI_RESET " -- " ANSI_RED "FATAL SYSTEM ERROR " ANSI_RESET " -- %.3f: %s", (static_cast<double>(this->_ms)/1000.0), system_massage);
	printf("System halted.");
	
}//*/

constexpr nsLunaRTOS::ecSystemMessageClass nsLunaRTOS::cLuna::getSystemMessageClass(
    uint32_t message_code
)
{
    const uint8_t message_class =
        static_cast<uint8_t>(message_code & nsLunaRTOS::system_message_class_mask);

    switch (message_class)
    {
        case 0x0u:
            return nsLunaRTOS::ecSystemMessageClass::info;

        case 0x1u:
            return nsLunaRTOS::ecSystemMessageClass::note;

        case 0x2u:
            return nsLunaRTOS::ecSystemMessageClass::warning;

        case 0x3u:
            return nsLunaRTOS::ecSystemMessageClass::error;

        case 0x4u:
            return nsLunaRTOS::ecSystemMessageClass::fatal_software_oops;

        case 0x5u:
            return nsLunaRTOS::ecSystemMessageClass::fatal_hardware_panic;

        default:
            return nsLunaRTOS::ecSystemMessageClass::reserved;
    }
}

void nsLunaRTOS::cLuna::handleSystemMessageAction(
    nsLunaRTOS::ecSystemMessageCode message_code
)
{
    const nsLunaRTOS::ecSystemMessageClass message_class =
        this->getSystemMessageClass(
            static_cast<uint32_t>(message_code)
        );

    switch (message_class)
    {
        case nsLunaRTOS::ecSystemMessageClass::info:
        case nsLunaRTOS::ecSystemMessageClass::note:
            break;

        case nsLunaRTOS::ecSystemMessageClass::warning:
            //this->warning_led_blink();
            break;

        case nsLunaRTOS::ecSystemMessageClass::error:
            //this->error_led_on();
            //this->notify_master_sps();
            break;

        case nsLunaRTOS::ecSystemMessageClass::fatal_software_oops:
            //this->error_led_on();
            k_oops();
            break;

        case nsLunaRTOS::ecSystemMessageClass::fatal_hardware_panic:
            //this->error_led_on();
            k_panic();
            break;

        case nsLunaRTOS::ecSystemMessageClass::reserved:
        default:
            //this->error_led_on();
            k_panic();
            break;
    }
}

const char* nsLunaRTOS::cLuna::getSystemMessageClassText(
    nsLunaRTOS::ecSystemMessageClass message_class
) const
{
    switch (message_class)
    {
        case nsLunaRTOS::ecSystemMessageClass::info:
            return "INFO";

        case nsLunaRTOS::ecSystemMessageClass::note:
            return "NOTE";

        case nsLunaRTOS::ecSystemMessageClass::warning:
            return "WARNING";

        case nsLunaRTOS::ecSystemMessageClass::error:
            return "ERROR";

        case nsLunaRTOS::ecSystemMessageClass::fatal_software_oops:
            return "FATAL SOFTWARE";

        case nsLunaRTOS::ecSystemMessageClass::fatal_hardware_panic:
            return "FATAL HARDWARE";

        case nsLunaRTOS::ecSystemMessageClass::reserved:
        default:
            return "RESERVED";
    }
}


const char* nsLunaRTOS::cLuna::getSystemMessageClassColor(
    nsLunaRTOS::ecSystemMessageClass message_class
) const
{
    switch (message_class)
    {
        case nsLunaRTOS::ecSystemMessageClass::info:
            return ANSI_WHITE;

        case nsLunaRTOS::ecSystemMessageClass::note:
            return ANSI_LIGHTGRAY;

        case nsLunaRTOS::ecSystemMessageClass::warning:
            return ANSI_YELLOW;

        case nsLunaRTOS::ecSystemMessageClass::error:
            return ANSI_RED;

        case nsLunaRTOS::ecSystemMessageClass::fatal_software_oops:
        case nsLunaRTOS::ecSystemMessageClass::fatal_hardware_panic:
            return ANSI_MAGENTA;

        case nsLunaRTOS::ecSystemMessageClass::reserved:
        default:
            return ANSI_RED;
    }
}

void nsLunaRTOS::cLuna::handleSystemMessage(
    nsLunaRTOS::ecSystemMessageCode message_code,
    const char* system_message,
    int param1,
    int param2
)
{
    const uint32_t raw_code =
        static_cast<uint32_t>(message_code);

    const nsLunaRTOS::ecSystemMessageClass message_class =
        this->getSystemMessageClass(raw_code);

    const double time_seconds =
        static_cast<double>(this->_ms) / 1000.0;

    const char* message_text =
        (system_message != nullptr) ? system_message : "<no message>";

    /*
     * Plain message data.
     *
     * This is the neutral information that can later also be forwarded to
     * other sinks, such as EEPROM, battery RAM, fieldbus diagnostics or a
     * binary event buffer. ANSI color codes must only be added by sinks that
     * explicitly support terminal formatting.
     */
	 printf("\n"
	     ANSI_LIGHTGREEN "LunaRTOS" ANSI_RESET
	     " -- %s%s%s"
	     " -- %.3f s\n"
	     "code=0x%08lX"
	     " -- %s\n"
	     "param1=%i"
	     " -- param2=%i"
	     "\n",
	     this->getSystemMessageClassColor(message_class),
	     this->getSystemMessageClassText(message_class),
	     ANSI_RESET,
	     time_seconds,
	     static_cast<unsigned long>(raw_code),
	     message_text,
	     param1,
	     param2
	 );
	 
	 this->handleSystemMessageAction(message_code);
}

