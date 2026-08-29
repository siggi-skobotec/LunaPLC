/*
 * cTaskManager.cpp
 *
 *  Created on: 16.06.2026
 *      Author: skoda
 */


#include "cTaskManager.hpp"
#include "luna_os/cLuna.hpp"
#include "luna_os/cLunaSystemMassageCodes.hpp"
//#include "luna_os/core/USBService.hpp"
#include <zephyr/dfu/mcuboot.h>


#include <new>

#include <zephyr/drivers/counter.h>
#include <zephyr/kernel.h>
#include <zephyr/dfu/mcuboot.h>

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaPLC_cTaskManager, LOG_LEVEL_DBG); 


nsLunaPLC::cScheduleEntry* nsLunaPLC::cScheduleEntry::runTask(ecTaskQueue task_queue)
{
/*
	switch(task_queue)
	{
		case ecTaskQueue::fast_run:
			printk(" -=- Type: FastRUN  - requrst_id: %i -=- \n", this->callback_id);
			break;
		case ecTaskQueue::input:
			printk(" -=- Type: Input  - requrst_id: %i -=- \n", this->callback_id);
			break;
		case ecTaskQueue::processing:
			printk(" -=- Type: Processing  - requrst_id: %i -=- \n", this->callback_id);
			break;
		case ecTaskQueue::output:
			printk(" -=- Type: Output  - requrst_id: %i -=- \n", this->callback_id);
			break;
	} //*/
	
//	if(this->task != nullptr)
		this->task->onTaskManagerCycle(task_queue, this->callback_id);

	return this->next;
}

namespace nsLunaPLC
{
	extern cLuna *sgLuna;
}

nsLunaPLC::cScheduleManager::~cScheduleManager()
{
    cScheduleEntry* roots[] = {
        &tasklist_root_fastRun,
        &tasklist_root_input,
        &tasklist_root_processing,
        &tasklist_root_output,
    };
    for (cScheduleEntry* root : roots)
    {
        cScheduleEntry* entry = root->next;
        root->next = nullptr;
        while (entry != nullptr)
        {
            cScheduleEntry* const next = entry->next;
            delete entry;
            entry = next;
        }
    }
}

/*******************************************************************************/
/*******************************************************************************/
/*******************************************************************************/

nsLunaPLC::cScheduleEntry*
nsLunaPLC::cScheduleManager::createEntry(
		    ecTaskQueue queue,
		    cvCycleCallback* task,
		    uint8_t priority,
		    uint32_t callback_id )
{
    /*
     * This is setup code.
     *
     * Invalid arguments are considered programming errors. Depending on the
     * final Luna error handling policy, these checks may later be replaced by
     * a defined fatal error handler.
     */
    if (task == nullptr || !accepting_entries_)
    {
		if (nsLunaPLC::sgLuna != nullptr)
		{
			nsLunaPLC::sgLuna->handleSystemMessage(
				ecSystemMessageCode::task_null_callback_fatal,
				"Invalid or runtime scheduler entry creation", 0, 0);
		}
        return nullptr;
    }

    cScheduleEntry* root_entry = this->getRootEntry(queue);

    cScheduleEntry* new_entry = new (std::nothrow) cScheduleEntry;

    if (new_entry == nullptr)
    {
		if (nsLunaPLC::sgLuna != nullptr)
		{
			nsLunaPLC::sgLuna->handleSystemMessage(
				ecSystemMessageCode::memory_out_of_memory_fatal,
				"Scheduler entry allocation failed", 0, 0);
		}
        return nullptr;
    }

    new_entry->next = nullptr;
    new_entry->priority = priority > cScheduleEntry::lowest_task_priority
        ? cScheduleEntry::lowest_task_priority : priority;
    new_entry->callback_id = callback_id;
    new_entry->task = task;

    this->insertEntrySorted(root_entry, new_entry);

    this->entry_count++;

    return new_entry;
}

/*		
void nsLunaPLC::cScheduleManager::runFastRun()
{
    this->runQueue(&this->tasklist_root_fastRun, ecTaskQueue::fast_run);
}


void nsLunaPLC::cScheduleManager::runInput()
{
    this->runQueue(&this->tasklist_root_input, ecTaskQueue::input);
}


void nsLunaPLC::cScheduleManager::runProcessing()
{
    this->runQueue(&this->tasklist_root_processing, ecTaskQueue::processing);
}


void nsLunaPLC::cScheduleManager::runOutput()
{
    this->runQueue(&this->tasklist_root_output, ecTaskQueue::output);
}
//*/

nsLunaPLC::cScheduleEntry*
nsLunaPLC::cScheduleManager::getRootEntry(ecTaskQueue queue)
{
    switch (queue)
    {
        case ecTaskQueue::fast_run:
            return &this->tasklist_root_fastRun;

        case ecTaskQueue::input:
            return &this->tasklist_root_input;

        case ecTaskQueue::output:
            return &this->tasklist_root_output;

		case ecTaskQueue::processing:
        default:
		return &this->tasklist_root_processing;
    }
}

void nsLunaPLC::cScheduleManager::insertEntrySorted(
    cScheduleEntry* root_entry,
    cScheduleEntry* new_entry
)
{
    cScheduleEntry* current_entry = root_entry;

    while (
        (current_entry->next != nullptr) &&
        (current_entry->next->priority <= new_entry->priority)
    )
    {
        current_entry = current_entry->next;
    }

    new_entry->next = current_entry->next;
    current_entry->next = new_entry;
}


void nsLunaPLC::cScheduleManager::runQueue(
    cScheduleEntry* root_entry,
    ecTaskQueue queue
)
{
    cScheduleEntry* current_entry = root_entry;

    while (current_entry != nullptr)
    {
        current_entry = current_entry->runTask(queue);
    }
}


void nsLunaPLC::cScheduleManager::init(
	cvCycleCallback* system_task
)	
{
	if (this->initialized_ || system_task == nullptr)
	{
		if (nsLunaPLC::sgLuna != nullptr)
		{
			nsLunaPLC::sgLuna->handleSystemMessage(
				ecSystemMessageCode::scheduler_invalid_state_fatal,
				"Scheduler initialized more than once or without system callback", 0, 0);
		}
		return;
	}
	this->initialized_ = true;
	this->tasklist_root_fastRun.priority 		= -1;
	this->tasklist_root_fastRun.task 			= system_task;
	this->tasklist_root_fastRun.callback_id 	= 37;
	this->tasklist_root_fastRun.next 			= nullptr;
	
	this->tasklist_root_input.priority 			= -1;
	this->tasklist_root_input.task				= system_task;
	this->tasklist_root_input.callback_id   	= 128;
	this->tasklist_root_input.next 				= nullptr;
	
	this->tasklist_root_processing.priority		= -1;
	this->tasklist_root_processing.task			= system_task;
	this->tasklist_root_processing.callback_id  = 2547;
	this->tasklist_root_processing.next 		= nullptr;
	
	this->tasklist_root_output.priority 		= -1;
	this->tasklist_root_output.task				= system_task;
	this->tasklist_root_output.callback_id  	= 8888;
	this->tasklist_root_output.next 			= nullptr;
	
	this->next_main_entry = &this->tasklist_root_input;
}

void nsLunaPLC::cScheduleManager::config_mcu(
	const device 				*timer,
	ecTimerMode 		 		 timer_mode
)
{
	if (this->timer_configured_ || timer == nullptr || timer_mode == ecTimerMode::NO_INIT)
	{
		if (nsLunaPLC::sgLuna != nullptr)
		{
			nsLunaPLC::sgLuna->handleSystemMessage(
				ecSystemMessageCode::scheduler_not_initliced_fatal,
				"Invalid or repeated 1 kHz timer configuration", 0, 0);
		}
		return;
	}
	this->timer_1khz_device = timer;
	this->timer_mode = timer_mode;
	this->timer_configured_ = true;
	
}

bool nsLunaPLC::cScheduleManager::runNextMainTask()
{
	this->next_main_entry =
        this->next_main_entry->runTask(this->active_main_phase);

    if (this->next_main_entry == nullptr)
    {
        this->advanceMainPhase();

        return false;
    }

    return true;
}


void nsLunaPLC::cScheduleManager::advanceMainPhase()
{
    switch (this->active_main_phase)
    {
        case nsLunaPLC::ecTaskQueue::input:
            this->active_main_phase = nsLunaPLC::ecTaskQueue::processing;
            break;

        case nsLunaPLC::ecTaskQueue::processing:
            this->active_main_phase = nsLunaPLC::ecTaskQueue::output;
            break;

        case nsLunaPLC::ecTaskQueue::output:
            this->active_main_phase = nsLunaPLC::ecTaskQueue::input;
            break;

        case nsLunaPLC::ecTaskQueue::fast_run:
        default:
            nsLunaPLC::sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::scheduler_invalid_state_fatal,
                "cScheduleManager::advanceMainPhase: invalid main-cycle phase", 0, 0
            );
            break;
    }

    this->next_main_entry =
        this->getRootEntry(this->active_main_phase);
}

void nsLunaPLC::cScheduleManager::runActiveMainTasksUntilTick(ecTaskQueue selected_phase)
{
    bool keep_running = true;

	if(this->active_main_phase == selected_phase)
	{
		while (
		    (keep_running == true) &&
		    (this->is1kHzTickPending() == false)
		)
		{
		    keep_running = this->runNextMainTask();
		}//while
	}//if
}


bool nsLunaPLC::cScheduleManager::firstSetup1kHzTimerInterrupt()
{
	switch (timer_mode)
	{
		case ecTimerMode::DYNAMIC_TOP:
			{
				this->next_tick += this->ticks_per_ms;
				const struct counter_alarm_cfg cfg = {
					.callback = nsLunaPLC::cScheduleManager::timer1kHzCallback_DYNAMIC_TOP,
				    .ticks = this->next_tick,
				    .user_data = this,
				    .flags = COUNTER_ALARM_CFG_ABSOLUTE,
				};
		
				int ret =
				    counter_set_channel_alarm(
				        this->timer_1khz_device,
				        0,
				        &cfg
				    );    
		
				if (ret != 0) { return false; }
			}
			break;
		case ecTimerMode::PERIODIC_RELOAD:
			{
				struct counter_top_cfg top_cfg = {
				    .ticks = counter_us_to_ticks(this->timer_1khz_device, 1000),
				    .callback = nsLunaPLC::cScheduleManager::timer1kHzCallback_PERIDIC_RELOAD,
				    .user_data = this,
				    .flags = 0,
				};
	
				int ret = counter_set_top_value(this->timer_1khz_device, &top_cfg);
	
				LOG_INF("Timer frequency=%u top=%u",
				        counter_get_frequency(this->timer_1khz_device),
				        counter_get_top_value(this->timer_1khz_device));				
						
				if (ret != 0) { return false; }
			}
			break;
		default:
			return false;
	}//switch
	return true;
}



void nsLunaPLC::cScheduleManager::setup1kHzTimer()
{
    int ret; 
	
    if ((this->timer_1khz_device == nullptr) || (this->timer_mode == nsLunaPLC::ecTimerMode::NO_INIT))
	{
		nsLunaPLC::sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::scheduler_not_initliced_fatal,
		    "cScheduleManager::setup1kHzTimer: timer device not initiliced", 0, 0
		);
	}

    k_sem_init(
        &this->timer_1khz_sem,
        0,
        255
    );

    if (!device_is_ready(this->timer_1khz_device))
    {
        nsLunaPLC::sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::timer_1khz_device_not_ready_fatal,
            "cScheduleManager::setup1kHzTimer: timer device not ready", 0, 0
        );
    }

    const uint32_t timer_frequency =
        counter_get_frequency(this->timer_1khz_device);

    if (timer_frequency == 0u)
    {
        nsLunaPLC::sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::timer_1khz_invalid_frequency_fatal,
            "cScheduleManager::setup1kHzTimer: invalid timer frequency",0,0
        );
    }

  	this->ticks_per_ms = timer_frequency / 1000u;

    if (this->ticks_per_ms == 0u)
    {
        nsLunaPLC::sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode:: timer_1khz_frequency_too_low_fatal,
            "cScheduleManager::setup1kHzTimer: timer frequency too low", 0,0 
        );
    }

    if ((timer_frequency % 1000u) != 0u)
    {
        printk(
            "LunaOS warning: timer frequency not cleanly divisible by 1000\n"
        );
    }

/*  const struct counter_top_cfg top_cfg =
    {
        .ticks = ticks_per_ms - 1u,
        .callback = nsLunaPLC::cScheduleManager::timer1kHzCallback,
        .user_data = this,
        .flags = 0,
    }; //*/
	
	uint32_t now = 0U;
	if (counter_get_value(this->timer_1khz_device, &now) != 0)
	{
		nsLunaPLC::sgLuna->handleSystemMessage(
			ecSystemMessageCode::timer_1khz_set_top_failed_fatal,
			"cScheduleManager::setup1kHzTimer: cannot read timer", 0, 0);
	}

	this->next_tick = now;

	if (!this->firstSetup1kHzTimerInterrupt())
	{
		nsLunaPLC::sgLuna->handleSystemMessage(
			ecSystemMessageCode::timer_1khz_set_top_failed_fatal,
			"cScheduleManager::setup1kHzTimer: timer period/alarm setup failed", 0, 0);
	}
	
/*  ret = counter_set_top_value(this->timer_1khz_device, &top_cfg);

    if (ret != 0)
    {
        nsLunaPLC::sgLuna->handleSystemMessage(ecSystemMessageCode::timer_1khz_set_top_failed_fatal,
            "cScheduleManager::setup1kHzTimer: counter_set_top_value failed - ret = param1",static_cast<uint32_t>(ret),top_cfg.ticks
        );
    } //*/

    ret = counter_start(this->timer_1khz_device);

    if (ret != 0)
    {
        nsLunaPLC::sgLuna->handleSystemMessage(ecSystemMessageCode::timer_1khz_start_failed_fatal,
            "cScheduleManager::setup1kHzTimer: counter_start failed",0,0
        );
    }

    printk(
        "LunaOS 1kHz scheduler timer started, ticks_per_ms=%u\n",
        ticks_per_ms
    );
}

void nsLunaPLC::cScheduleManager::schedulerLoop(
    nsLunaPLC::cLuna* luna
)
{
    if (luna == nullptr)
    {
		LOG_ERR("FATAL ERROR - nsLunaPLC::cScheduleManager::schedulerLoop() needs a pointer to the LunaPLC-System -> System halted");
		k_oops();
	}

	this->accepting_entries_ = false;

    this->setup1kHzTimer();
	
	/************************************/
	// Bestätige nach einem Firmwareupdate, das
	// Die FIrmware lebt.
	(void) luna->confirmRunningFirmwareImage();	

    while (true)
    {
        k_sem_take(
            &this->timer_1khz_sem,
            K_FOREVER
        );

//		uint32_t t0 = k_cycle_get_32();
		
		const int irq_error = this->irq_timer_error_.exchange(0, std::memory_order_acq_rel);
		if (irq_error != 0)
		{
			luna->handleSystemMessage(ecSystemMessageCode::timer_1khz_set_top_failed_fatal,
			    "1 kHz timer IRQ could not arm next deadline", irq_error, 0);
		}
		this->check1kHzTickOverrun(luna);

		//printk("ms++");
        luna->__inc_ms();
		this->step_counter++;
		if(this->step_counter >= 10) this->step_counter = 0;

        luna->__watchdog_reset();

        this->runQueue(
            &this->tasklist_root_fastRun,
            nsLunaPLC::ecTaskQueue::fast_run
        );

		
		ecTaskQueue active_phase = ecTaskQueue::input;
		switch(this->step_counter)
		{
			case 0:
			case 1:
				active_phase = ecTaskQueue::input;
				break;
			case 2:
			case 3:
			case 4:
			case 5:
			case 6:
			case 7:
				active_phase = ecTaskQueue::processing;
				break;
			case 8:
			case 9:
				active_phase = ecTaskQueue::output;
				break;
		}
        this->runActiveMainTasksUntilTick(active_phase);

//		uint32_t t1 = k_cycle_get_32();
		

//		uint32_t cycles = t1 - t0;
//		luna->us_activ_running += k_cyc_to_us_floor32(cycles);

    }
}

bool nsLunaPLC::cScheduleManager::is1kHzTickPending()
{
    return k_sem_count_get(&this->timer_1khz_sem) > 0u;
}

void nsLunaPLC::cScheduleManager::check1kHzTickOverrun(cLuna* luna)
{
    if (k_sem_count_get(&this->timer_1khz_sem) > 0U)
    {
        luna->handleSystemMessage(ecSystemMessageCode::scheduler_missed_1khz_tick_fatal,
            "More than one 1 kHz scheduler tick is pending", 0, 0);
    }
}

void nsLunaPLC::cScheduleManager::timer1kHzCallback_DYNAMIC_TOP(
    const struct device* dev,
    uint8_t chan_id,
	uint32_t ticks,
	void* user_data
)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(chan_id);
	ARG_UNUSED(ticks);

	/*
     * Zephyr counter callbacks are plain C-style callbacks and therefore
     * cannot directly call a non-static C++ member function.
     *
     * The scheduler instance is passed through user_data during timer setup.
     * This static wrapper restores the object pointer and forwards the event
     * to the real instance method.
     */
    nsLunaPLC::cScheduleManager* scheduler =
        static_cast<nsLunaPLC::cScheduleManager*>(user_data);

    if (scheduler != nullptr)
    {
        scheduler->handle1kHzTimerInterrupt();
    }
}

void nsLunaPLC::cScheduleManager::timer1kHzCallback_PERIDIC_RELOAD(
		 	const struct device *dev,
		 	void *user_data			
		 )
{
	ARG_UNUSED(dev);

	/*
	 * Zephyr counter callbacks are plain C-style callbacks and therefore
	 * cannot directly call a non-static C++ member function.
	 *
	 * The scheduler instance is passed through user_data during timer setup.
	 * This static wrapper restores the object pointer and forwards the event
	 * to the real instance method.
	 */
	nsLunaPLC::cScheduleManager* scheduler =
	    static_cast<nsLunaPLC::cScheduleManager*>(user_data);

	if (scheduler != nullptr)
	{
	    scheduler->handle1kHzTimerInterrupt();
	}
}


void nsLunaPLC::cScheduleManager::handle1kHzTimerInterrupt()
{
	switch (timer_mode)
	{
		case ecTimerMode::DYNAMIC_TOP:
			{
				this->next_tick += this->ticks_per_ms;
				const struct counter_alarm_cfg cfg = {
					.callback = nsLunaPLC::cScheduleManager::timer1kHzCallback_DYNAMIC_TOP,
				    .ticks = this->next_tick,
				    .user_data = this,
				    .flags = COUNTER_ALARM_CFG_ABSOLUTE,
				};
		
				int ret =
				    counter_set_channel_alarm(
				        this->timer_1khz_device,
				        0,
				        &cfg
				    );    
		
				if (ret != 0)
				{
					this->irq_timer_error_.store(ret, std::memory_order_release);
				}
			}
			break;
		case ecTimerMode::PERIODIC_RELOAD:
		    /*
		     * Hardware läuft bereits mit fester 1-ms-Periode.
		     * Kein erneutes counter_set_top_value().
		     */
		    break;
		default:
			this->irq_timer_error_.store(-1, std::memory_order_release);
			break;
	}//switch
	
	k_sem_give(&this->timer_1khz_sem);
}


