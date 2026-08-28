/*
 * LunaPLC 0.1.1 - cLuna.cpp - Iteration 2
 * Created: 2026-05-13
 * Developed with AI-assisted software engineering tools.
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h> 
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/counter.h>
#include <zephyr/sys/printk.h>
#include <zephyr/toolchain.h>
#include <zephyr/sys/__assert.h>

#if defined(CONFIG_MCUBOOT_IMG_MANAGER)
#include <zephyr/dfu/mcuboot.h>
#endif

//#include "core/cTimer1kHz.hpp"
#include "cLuna.hpp" 
//#include "luna_os/core/USBService.hpp"

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(LunaPLC, LOG_LEVEL_DBG); 

//extern void LunaPCL_board_setup();
//extern void LunaPCL_board_system_loop(uint32_t ms);

namespace nsLunaPLC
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

void nsLunaPLC::cLuna::setup()
{
	////////////////////////////////////////////////////	
	// USB
	/*bool usb_ok = setupUSBService();	
	
	if(usb_ok)
	{
		(void) waitForTerminalDTR(K_MSEC(1500));
		printk("Luna USB terminal active\n");
	}//*/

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

	/* No global topology mutation is permitted once SPS runtime begins. */
	this->sealSetupInfrastructure();

}


void nsLunaPLC::cLuna::sealSetupInfrastructure() noexcept
{
	this->device_registry_.seal();
	(void)this->luna_namespace_.seal();
}

/*
void nsLunaPLC::cLuna::main_waiting_loop()
{
	
	while (true)
	{
		k_sem_take(&luna_1khz_sem, K_FOREVER);
		this->main_1kHz_timer_loop();
	}
}

void nsLunaPLC::cLuna::main_1kHz_timer_loop()
{
	if((this->ms % 1000) == 0)
	{
		gpio_pin_toggle_dt(&status_led);
		//LOG_INF("ok");
	}

	//LunaRTOS_board_system_loop(this->ms);
}//*/

void nsLunaPLC::cLuna::__watchdog_reset()
{
    /*
     * Dummy implementation.
     *
     * Later this method will reset/feed the hardware watchdog.
     */
}

void nsLunaPLC::cLuna::onTaskManagerCycle(
    nsLunaPLC::ecTaskQueue task_queue,
    uint32_t callback_id
)
{
    switch (task_queue)
    {
        case nsLunaPLC::ecTaskQueue::fast_run:
            this->_ms++;
			//this->onFastRunHook();
            if(!(this->_ms % 1000))
			{
				// einmal pro Sekunde.
	//			this->us_activ_per_second = this->us_activ_running;
	//			this->us_activ_running = 0;
			}
			break;

        case nsLunaPLC::ecTaskQueue::input:
            //this->onInputPhaseHook();
            break;

        case nsLunaPLC::ecTaskQueue::processing:
            //this->onProcessingPhaseHook();
            break;

        case nsLunaPLC::ecTaskQueue::output:
            //this->onOutputPhaseHook();
            break;
    }

    (void)callback_id;
}


void nsLunaPLC::cLuna::start()
{
	sgLuna = this;
	
	LOG_INF("Starte LunaRTOS");
	this->setup();

	LOG_INF("Starte Abgeschlosse. SPS loop Startet.");
	
	//Übergebe die Macht an den Scheduler
	this->scheduleManager.schedulerLoop(this);
}

/*
void nsLunaPLC::cLuna::handleSystemMassage(ecSystemMessageCode error_code, const char* system_massage, uint32_t param1, uint32_t param2)
{
	printf(ANSI_LIGHTGREEN "LunaRTOS" ANSI_RESET " -- " ANSI_RED "FATAL SYSTEM ERROR " ANSI_RESET " -- %.3f: %s", (static_cast<double>(this->_ms)/1000.0), system_massage);
	printf("System halted.");
	
}//*/

constexpr nsLunaPLC::ecSystemMessageClass nsLunaPLC::cLuna::getSystemMessageClass(
    uint32_t message_code
)
{
    const uint8_t message_class =
        static_cast<uint8_t>(message_code & nsLunaPLC::system_message_class_mask);

    switch (message_class)
    {
        case 0x0u:
            return nsLunaPLC::ecSystemMessageClass::info;

        case 0x1u:
            return nsLunaPLC::ecSystemMessageClass::note;

        case 0x2u:
            return nsLunaPLC::ecSystemMessageClass::warning;

        case 0x3u:
            return nsLunaPLC::ecSystemMessageClass::error;

        case 0x4u:
            return nsLunaPLC::ecSystemMessageClass::fatal_software_oops;

        case 0x5u:
            return nsLunaPLC::ecSystemMessageClass::fatal_hardware_panic;

        default:
            return nsLunaPLC::ecSystemMessageClass::reserved;
    }
}

void nsLunaPLC::cLuna::handleSystemMessageAction(
    nsLunaPLC::ecSystemMessageCode message_code
)
{
    const nsLunaPLC::ecSystemMessageClass message_class =
        this->getSystemMessageClass(
            static_cast<uint32_t>(message_code)
        );

    switch (message_class)
    {
        case nsLunaPLC::ecSystemMessageClass::info:
        case nsLunaPLC::ecSystemMessageClass::note:
            break;

        case nsLunaPLC::ecSystemMessageClass::warning:
            //this->warning_led_blink();
            break;

        case nsLunaPLC::ecSystemMessageClass::error:
            //this->error_led_on();
            //this->notify_master_sps();
            break;

        case nsLunaPLC::ecSystemMessageClass::fatal_software_oops:
            //this->error_led_on();
            k_oops();
            break;

        case nsLunaPLC::ecSystemMessageClass::fatal_hardware_panic:
            //this->error_led_on();
            k_panic();
            break;

        case nsLunaPLC::ecSystemMessageClass::reserved:
        default:
            //this->error_led_on();
            k_panic();
            break;
    }
}

const char* nsLunaPLC::cLuna::getSystemMessageClassText(
    nsLunaPLC::ecSystemMessageClass message_class
) const
{
    switch (message_class)
    {
        case nsLunaPLC::ecSystemMessageClass::info:
            return "INFO";

        case nsLunaPLC::ecSystemMessageClass::note:
            return "NOTE";

        case nsLunaPLC::ecSystemMessageClass::warning:
            return "WARNING";

        case nsLunaPLC::ecSystemMessageClass::error:
            return "ERROR";

        case nsLunaPLC::ecSystemMessageClass::fatal_software_oops:
            return "FATAL SOFTWARE";

        case nsLunaPLC::ecSystemMessageClass::fatal_hardware_panic:
            return "FATAL HARDWARE";

        case nsLunaPLC::ecSystemMessageClass::reserved:
        default:
            return "RESERVED";
    }
}


const char* nsLunaPLC::cLuna::getSystemMessageClassColor(
    nsLunaPLC::ecSystemMessageClass message_class
) const
{
    switch (message_class)
    {
        case nsLunaPLC::ecSystemMessageClass::info:
            return ANSI_WHITE;

        case nsLunaPLC::ecSystemMessageClass::note:
            return ANSI_LIGHTGRAY;

        case nsLunaPLC::ecSystemMessageClass::warning:
            return ANSI_YELLOW;

        case nsLunaPLC::ecSystemMessageClass::error:
            return ANSI_RED;

        case nsLunaPLC::ecSystemMessageClass::fatal_software_oops:
        case nsLunaPLC::ecSystemMessageClass::fatal_hardware_panic:
            return ANSI_MAGENTA;

        case nsLunaPLC::ecSystemMessageClass::reserved:
        default:
            return ANSI_RED;
    }
}

void nsLunaPLC::cLuna::handleSystemMessage(
    nsLunaPLC::ecSystemMessageCode message_code,
    const char* system_message,
    int param1,
    int param2
)
{
    const uint32_t raw_code =
        static_cast<uint32_t>(message_code);

    const nsLunaPLC::ecSystemMessageClass message_class =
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


bool nsLunaPLC::cLuna::confirmRunningFirmwareImage()
{
#if defined(CONFIG_MCUBOOT_IMG_MANAGER)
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
#else

	    /*
	     * Standalone firmware without MCUboot:
	     * there is no image trailer and nothing to confirm.
	     */
	    LOG_DBG("MCUboot image confirmation not required");

#endif
	return true;
}
