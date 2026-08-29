/*
 * cTaskManager.hpp
 *
 *  Created on: 16.06.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CORE_CTASKMANAGER_HPP_
#define LUNA_OS_CORE_CTASKMANAGER_HPP_

#include <stdint.h>
#include <atomic>
#include <zephyr/kernel.h>

namespace nsLunaPLC
{
	class cLuna;
	
	enum class ecTimerMode
	{
	    NO_INIT,				// default
		PERIODIC_RELOAD,		// E31B
	    DYNAMIC_TOP,			// i.MX8mm
		COMPARE_CHANNEL,
	};
	
	enum class ecTaskQueue : uint8_t
	{
	    fast_run = 0,
	    input = 7,
	    processing = 18,
	    output = 101,
	};

	/**
	 * Interface for classes that can be called by the task manager.
	 *
	 * Any class that wants to receive cyclic task manager callbacks must inherit
	 * from this interface and implement taskElement().
	 */
	class cvCycleCallback
	{
	public:
	    virtual ~cvCycleCallback() = default;
	
	    /**
	     * Called by the task manager at a configured position within the cycle.
	     *
	     * @param cycle_slot
	     *        The position within the current cycle at which this callback is executed.
	     *
	     * @param callback_id
	     *        User-defined identifier assigned when the callback was registered.
	     *        This allows one object instance to distinguish between multiple
	     *        callbacks registered for the same or different cycle slots.
	     */
	    virtual void onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) = 0;
	};
	
	
	class cScheduleEntry
	{
	private:
		
	public:
	    static constexpr int16_t root_priority 			=  -1;
	    static constexpr int16_t highest_task_priority 	= 	0;
	    static constexpr int16_t lowest_task_priority 	= 100;

		/**
		 * Pointer to the next entry in the same task queue.
		 */
	    cScheduleEntry* next = nullptr;

		/**
		 * Pointer to the object that shall receive the callback.
		 *
		 * The pointed-to object must remain valid for as long as this schedule
		 * entry is registered in the task manager.
		 */
		cvCycleCallback* task = nullptr;

	    /**
	     * Priority inside the queue.
	     *
	     * Lower values are executed earlier.
	     *
	     * Root entries use priority -1.
	     * Normal task entries use priorities 0 to 100.
	     */
	    int16_t priority = cScheduleEntry::lowest_task_priority;

		/**
		 * User-defined identifier passed back to the callback method.
		 */
		uint32_t callback_id = 0u;

		/**
		 * Executes this entry if it contains a valid task.
		 *
		 * Root entries contain the LunaOS callback and are executed first.
		 *
		 * @param task_queue
		 *        Queue from which this task is executed.
		 *
		 * @return Pointer to the next entry in the queue.
		 */
		cScheduleEntry* runTask(ecTaskQueue task_queue);
	};
	
		
	/**
	 * Manages all cyclic LunaOS task queues and owns the scheduler timing loop.
	 *
	 * The schedule manager is the central execution unit of LunaOS. After system
	 * setup, it takes control over the processor by entering schedulerLoop().
	 *
	 * The 1 kHz hardware timer releases an internal Zephyr semaphore. The scheduler
	 * consumes this semaphore, updates the system time, runs the FastRun queue and
	 * then continues the cooperative main-cycle queues.
	 *
	 * The main cycle consists of three phases:
	 *
	 *   Input -> Processing -> Output -> Input -> ...
	 *
	 * The FastRun queue is not part of this main-cycle sequence. It is executed
	 * once per 1 ms scheduler tick and is intended for short high-priority system
	 * driver tasks.
	 *
	 * Each task queue has a root entry. These root entries are real executable
	 * entries and point back to the LunaOS system object. They are used as
	 * OS-level phase hooks and always have the highest priority.
	 *
	 * Normal schedule entries are allocated during system setup and are not deleted
	 * during runtime. This avoids fixed-size task arrays while keeping the cyclic
	 * execution path deterministic after setup.
	 */
	
	class cScheduleManager
	{
	private:
		/**
		 * Root entry of the FastRun queue.
		 *
		 * FastRun is executed once per 1 ms scheduler tick before cooperative
		 * main-cycle work is continued.
		 *
		 * This root entry is a real executable OS hook.
		 */
	    cScheduleEntry 		tasklist_root_fastRun;
		
		/**
		 * Root entry of the Input queue.
		 *
		 * The Input phase is intended to update the process image from physical or
		 * logical inputs.
		 *
		 * This root entry is a real executable OS hook.
		 */
	    cScheduleEntry 		tasklist_root_input;

		/**
		 * Root entry of the Processing queue.
		 *
		 * The Processing phase is intended for cyclic application logic and other
		 * non-blocking processing tasks.
		 *
		 * This root entry is a real executable OS hook.
		 */
		cScheduleEntry 		tasklist_root_processing;

		/**
		 * Root entry of the Output queue.
		 *
		 * The Output phase is intended to apply the calculated output state to
		 * physical or logical outputs.
		 *
		 * This root entry is a real executable OS hook.
		 */
		cScheduleEntry 		tasklist_root_output;

		/**
		 * Returns the root entry for the selected task queue.
		 *
		 * @param queue
		 *        Task queue whose root entry shall be returned.
		 *
		 * @return Pointer to the root entry of the selected queue.
		 */
	    cScheduleEntry* 	getRootEntry(ecTaskQueue queue);

		/**
		 * Inserts a new entry into a task queue while preserving priority order.
		 *
		 * The queue is sorted by ascending priority value:
		 *
		 *   lower numeric value = higher execution priority
		 *
		 * The root entry has priority -1 and therefore always remains the first
		 * entry in the queue. Normal task priorities are clamped to the valid task
		 * priority range during entry creation.
		 *
		 * Entries with identical priority are inserted after already existing
		 * entries of the same priority. This preserves registration order for tasks
		 * with equal priority.
		 *
		 * @param root_entry
		 *        Root entry of the target queue.
		 *
		 * @param new_entry
		 *        New schedule entry to insert.
		 */
	    void insertEntrySorted(
	        cScheduleEntry* root_entry,
	        cScheduleEntry* new_entry
	    );

		/**
		 * Runs all entries of one task queue from root to end.
		 *
		 * The root entry is executed as part of the queue. This is intentional,
		 * because root entries are used as OS-level queue hooks.
		 *
		 * This function is mainly used for the FastRun queue. The cooperative
		 * Input/Processing/Output main cycle is normally executed step by step via
		 * runNextMainTask().
		 *
		 * @param root_entry
		 *        Root entry of the queue to execute.
		 *
		 * @param queue
		 *        Queue identifier passed to each callback.
		 */
	    void runQueue(
	        cScheduleEntry* root_entry,
	        ecTaskQueue queue
	    );
		
		/**
		 * Pointer to the next main-cycle entry to execute.
		 *
		 * This pointer is preserved across scheduler ticks. It allows the
		 * cooperative main cycle to pause when a new 1 ms tick is pending and to
		 * continue at the same position afterwards.
		 *
		 * In valid scheduler state this pointer must always point to a valid entry
		 * of active_main_phase. A nullptr value is only used internally to detect
		 * the end of the currently active queue immediately after a task has run.
		 */
		cScheduleEntry* 	next_main_entry = nullptr;	
		
		/**
		 * Currently active main-cycle phase.
		 *
		 * Only the three queues Input, Processing and Output are valid main-cycle
		 * phases. FastRun is not part of the cooperative main-cycle sequence.
		 *
		 * If FastRun ever appears here, the scheduler state is invalid and a fatal
		 * system error shall be raised.
		 */
		ecTaskQueue			active_main_phase = ecTaskQueue::input;

		/**
		 * Zephyr counter device used as the 1 kHz LunaOS scheduler timer.
		 *
		 * The device is configured by setup1kHzTimer() before schedulerLoop()
		 * enters the endless scheduling loop.
		 */
		const struct device* timer_1khz_device = nullptr;

		/**
		 * Semaphore released by the 1 kHz timer interrupt.
		 *
		 * The interrupt handler only gives this semaphore. All actual scheduler
		 * work, system time updates and task execution happen in scheduler context.
		 *
		 * The semaphore count is also used to detect missed scheduler ticks.
		 */
		struct k_sem timer_1khz_sem;
		std::atomic<int> irq_timer_error_{0};
		bool accepting_entries_ = true;
		bool initialized_ = false;
		bool timer_configured_ = false;
		
		/**
		 * Zephyr counter callback for the 1 kHz scheduler timer.
		 *
		 * This static function is required because the Zephyr C API cannot call a
		 * non-static C++ member function directly. user_data must point to the
		 * cScheduleManager instance.
		 *
		 * @param dev
		 *        Timer device that triggered the callback.
		 *
		 * @param user_data
		 *        Pointer to the cScheduleManager instance.
		 */
		 static void timer1kHzCallback_PERIDIC_RELOAD(
		 	const struct device *dev,
		 	void *user_data			
		 );

		 
		 static void timer1kHzCallback_DYNAMIC_TOP(
			const struct device* dev,
			uint8_t chan_id,
			uint32_t ticks,
			void* user_data
		);
		
		/**
		 * Handles the 1 kHz timer interrupt event.
		 *
		 * This function runs in interrupt context. It must stay short and must not
		 * execute scheduler logic.
		 *
		 * It only releases the scheduler semaphore.
		 */
		void handle1kHzTimerInterrupt();
		
		/**
		 * Configures and starts the 1 kHz scheduler timer.
		 *
		 * The timer device is taken from the Zephyr devicetree alias
		 * lunaplc_1khztimer. The timer top value is configured so that the callback
		 * is executed once per millisecond.
		 *
		 * If the timer cannot be configured or started, this is a fatal system
		 * error because LunaOS cannot run without its scheduler tick.
		 */
		void setup1kHzTimer();

		/**
		 * Checks whether a new 1 kHz tick is already pending.
		 *
		 * This function does not consume the semaphore. It is used while running
		 * cooperative main-cycle tasks to decide whether the scheduler must pause
		 * main-cycle execution and return to official tick handling.
		 *
		 * @return true if at least one 1 kHz tick is pending.
		 */
		bool is1kHzTickPending();

		/**
		 * Checks whether the scheduler missed at least one 1 kHz tick.
		 *
		 * This function is called after one semaphore token has already been
		 * consumed. If the semaphore count is still greater than zero, more than one
		 * tick was pending and the scheduler failed to keep up.
		 *
		 * In that case a fatal system error is raised.
		 *
		 * @param luna
		 *        LunaOS system instance used to report the fatal error.
		 */
		void check1kHzTickOverrun(cLuna* luna);

		/**
		 * Runs cooperative main-cycle tasks until work must stop.
		 *
		 * The method repeatedly calls runNextMainTask() as long as:
		 *
		 * - the released phase can continue, and
		 * - no new 1 kHz tick is pending.
		 *
		 * The method does not report why it stopped. The scheduler loop handles the
		 * next step in all cases.
		 */
		void runActiveMainTasksUntilTick(ecTaskQueue selected_phase);

		/**
		 * Runs exactly one task from the currently active main-cycle phase.
		 *
		 * The scheduler only executes a task if active_main_phase matches the
		 * released phase. If the currently active queue reaches its end, the active
		 * phase is advanced:
		 *
		 *   Input -> Processing -> Output -> Input
		 *
		 * FastRun is not a valid main-cycle phase. If FastRun is detected as active
		 * main phase, this indicates a corrupted scheduler state and causes a fatal
		 * system error.
		 *
		 * @return true if the released phase still has pending entries.
		 *         false if the released phase is not active or has just completed.
		 */
		bool runNextMainTask();		
		
		
		uint8_t	step_counter = 0;
						
		void advanceMainPhase();
		
		uint32_t	ticks_per_ms = 0;
		
		uint32_t	next_tick = 0;
		
		//void set_next_tick();
		
		nsLunaPLC::ecTimerMode 		timer_mode = nsLunaPLC::ecTimerMode::NO_INIT;
		
		bool firstSetup1kHzTimerInterrupt();
		
		
	public:
		~cScheduleManager();
	    //cScheduleEntry* first_entry = nullptr;
	    //cScheduleEntry* last_entry = nullptr;

	    uint32_t entry_count = 0;

		/**
		 * Creates and inserts a task entry into the selected queue.
		 *
		 * The new entry is allocated during setup and is not deleted during runtime.
		 *
		 * @param queue
		 *        Target queue.
		 *
		 * @param task
		 *        Object that shall receive the callback.
		 *
		 * @param priority
		 *        Priority inside the queue. Lower values run earlier.
		 *        Priority 0 is reserved and must not be used.
		 *
		 * @param callback_id
		 *        User-defined identifier passed back to the callback method.
		 *
		 * @return Pointer to the created schedule entry.
		 */
		cScheduleEntry* createEntry(
		    ecTaskQueue queue,
		    cvCycleCallback* task,
		    uint8_t priority,
		    uint32_t callback_id
		);

		
		/**
		 * Initializes the scheduler task queues.
		 *
		 * The supplied system task is installed as callback target for all queue
		 * root entries. These root entries are used as OS-level hooks for FastRun,
		 * Input, Processing and Output.
		 *
		 * This method prepares scheduler data structures only. It does not start
		 * the hardware timer and does not enter the scheduler loop.
		 *
		 * @param system_task
		 *        LunaOS system callback object used by all root entries.
		 */
		void init(
			cvCycleCallback* system_task
		);
		
		void config_mcu(
			const struct device 		*timer,
			ecTimerMode 				 timer_mode
		);

		/**
		 * Starts the scheduler and takes control over the processor.
		 *
		 * This method configures the 1 kHz scheduler timer and then enters the
		 * endless scheduler loop.
		 *
		 * From this point on, the scheduler owns the main execution flow:
		 *
		 * - wait for 1 kHz semaphore
		 * - detect missed ticks
		 * - update system time through the LunaOS system object
		 * - reset/feed the watchdog hook
		 * - execute FastRun
		 * - continue cooperative main-cycle tasks until the next tick is pending
		 *
		 * This method is not expected to return.
		 *
		 * @param luna
		 *        LunaOS system instance used for system hooks, watchdog handling
		 *        and fatal error reporting.
		 */
		void schedulerLoop(cLuna* luna);
	};
		
}//namespace

#endif /* LUNA_OS_CORE_CTASKMANAGER_HPP_ */
