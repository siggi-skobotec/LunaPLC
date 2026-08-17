/*
 * cLuna.h
 *
 *  Created on: 19.05.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CLUNA_HPP_
#define LUNA_OS_CLUNA_HPP_

#include <cstdint>

//#include "core/cTimer1kHz.hpp"
#include "core/cTaskManager.hpp"
#include "cLunaSystemMassageCodes.hpp"

#define ANSI_RESET   "\033[0m"
#define ANSI_BLACK   "\033[30m"
#define ANSI_RED     "\033[31m"
#define ANSI_GREEN   "\033[32m"
#define ANSI_YELLOW  "\033[33m"
#define ANSI_BLUE    "\033[34m"
#define ANSI_MAGENTA "\033[35m"
#define ANSI_CYAN    "\033[36m"
#define ANSI_WHITE   "\033[37m"
#define ANSI_LIGHTGREEN  "\033[92m"
#define ANSI_LIGHTBLUE   "\033[94m"
#define ANSI_LIGHTGRAY   "\033[37m"	

/**
 * @brief Synchronization semaphore for the LunaRTOS 1 kHz timer tick.
 *
 * This semaphore is defined in @c core/cTimer1kHz.cpp and used by the main loop
 * to block until the next 1 kHz timer event occurs.
 */
//extern struct k_sem luna_1khz_sem;

#include <zephyr/logging/log.h>


namespace nsLunaPLC
{
	
	class cLuna : public cvCycleCallback
	{
	private:
		//void 				main_1kHz_timer_loop();
		//cTimer_1kHz			timer_1khz;
	
		void 				setup();

		void 				main_waiting_loop();
		
		uint64_t			_ms = 0;

		constexpr 			ecSystemMessageClass getSystemMessageClass(uint32_t message_code);
		
		void 				handleSystemMessageAction(nsLunaPLC::ecSystemMessageCode message_code);
		
		const char*			getSystemMessageClassText(nsLunaPLC::ecSystemMessageClass message_class) const;
		const char*			getSystemMessageClassColor(nsLunaPLC::ecSystemMessageClass message_class) const;
		
	protected:
		virtual void		board_setup() = 0;
		
	public:
		cScheduleManager	scheduleManager;

//		uint32_t			us_activ_running = 0;
//		uint32_t			us_activ_per_second = 0;

		void 				onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override;

		void				start();
		
		uint64_t			millis() const
		{
			return this->ms();
		}

		uint64_t			ms() const
		{
			return this->_ms;
		}
		
//		void				handleSystemMassage(ecSystemMessageCode error_code, const char* system_massage, uint32_t param1, uint32_t param2);
		
		void 				__watchdog_reset();
	
		void 				__inc_ms() {this->_ms++;};
		
		void 				handleSystemMessage(
							    nsLunaPLC::ecSystemMessageCode message_code,
							    const char* system_message,
							    int param1,
							    int param2
							);
							
		bool				confirmRunningFirmwareImage();
	};

}



#endif /* LUNA_OS_CLUNA_HPP_ */
