/*
 * cTaskManager.hpp
 * Project: Luna-PLC 0.1.3; Iteration: 2
 *
 *  Created on: 16.06.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CORE_CTASKMANAGER_HPP_
#define LUNA_OS_CORE_CTASKMANAGER_HPP_

#include <stdint.h>
#include "cHfTick.hpp"
#include <array>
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
	 * Stable identity of an object which can be scheduled by LunaOS.
	 *
	 * The value identifies the callback owner, not one registration of that
	 * owner.  A concrete scheduler entry is identified by the pair
	 * (task_id, callback_id).  Values are deliberately explicit so retained
	 * diagnostics remain useful after a firmware update.
	 */
	enum class ecSchedulerTaskId : uint16_t
	{
		invalid = 0x0000U,
		luna_system = 0x0001U,
		luna_monitor = 0x0002U,
		luna_monitor_services = 0x0003U,
		adc_manager = 0x0010U,
		tmp117 = 0x0011U,
		l260007_application = 0x1000U,
		l260009_e31b_application = 0x1100U,
		l260009_m4_application = 0x1101U,
        l260009_n947_application = 0x1102U,
		l260010_application = 0x1200U,
	};

	struct sTaskRuntimeWindow
	{
		uint32_t total_cycles = 0U;
		uint32_t maximum_cycles = 0U;
		uint32_t invocation_count = 0U;
		uint32_t budget_overrun_count = 0U;
	};

	struct sTaskRuntimeSnapshot
	{
		static constexpr std::size_t history_capacity = 4U;
		ecSchedulerTaskId task_id = ecSchedulerTaskId::invalid;
		uint32_t callback_id = 0U;
		ecTaskQueue queue = ecTaskQueue::fast_run;
		uint32_t average_cycles = 0U;
		uint32_t maximum_cycles = 0U;
		uint32_t total_cycles = 0U;
		uint32_t invocation_count = 0U;
		uint32_t budget_overrun_count = 0U;
		uint32_t lifetime_budget_overrun_count = 0U;
		uint8_t history_count = 0U;
		std::array<sTaskRuntimeWindow, history_capacity> history{};
	};

	struct sTaskExecutionTrace
	{
		ecSchedulerTaskId task_id = ecSchedulerTaskId::invalid;
		uint32_t callback_id = 0U;
		ecTaskQueue queue = ecTaskQueue::fast_run;
		uint8_t main_step = 0U;
		uint32_t main_cycle = 0U;
		uint32_t timestamp_ms = 0U;
		uint32_t duration_cycles = 0U;
	};

	struct sSchedulerRuntimeSnapshot
	{
		static constexpr std::size_t top_capacity = 10U;
		bool valid = false;
		bool cpu_valid = false;
		uint32_t counter_frequency_hz = 0U;
		uint16_t cpu_average_permille = 0U;
		uint16_t cpu_peak_permille = 0U;
		uint16_t scheduler_average_permille = 0U;
		uint16_t scheduler_peak_permille = 0U;
		uint32_t tick_jitter_max_cycles = 0U;
		uint32_t scheduler_wake_max_cycles = 0U;
		uint32_t missed_tick_count = 0U;
		uint32_t dropped_fast_run_count = 0U;
		uint32_t maximum_fast_run_gap_ticks = 0U;
		uint32_t phase_budget_overrun_count = 0U;
		uint32_t reserve_use_count = 0U;
		uint32_t extended_main_cycle_count = 0U;
		uint32_t dropped_main_frame_count = 0U;
		/** Main callback completions occurring in the third 10 ms frame. */
		uint32_t third_main_frame_task_count = 0U;
		/** Main callback completions occurring in the fourth 10 ms frame. */
		uint32_t fourth_main_frame_task_count = 0U;
		/** Complete 10 ms recovery frames remaining before timing FATAL. */
		uint32_t main_recovery_frames_remaining = 0U;
		bool main_recovery_active = false;
		uint32_t task_budget_overrun_count = 0U;
		uint32_t lifetime_task_budget_overrun_count = 0U;
		ecSchedulerTaskId last_budget_overrun_task_id = ecSchedulerTaskId::invalid;
		uint32_t last_budget_overrun_callback_id = 0U;
		uint32_t last_budget_overrun_cycles = 0U;
		uint32_t last_budget_overrun_timestamp_ms = 0U;
		uint8_t top_count = 0U;
		std::array<sTaskRuntimeSnapshot, top_capacity> top{};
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

	    [[nodiscard]] constexpr ecSchedulerTaskId taskId() const noexcept
	    {
	        return this->task_id_;
	    }
	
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

	protected:
	    /** Every schedulable object must deliberately select a stable identity. */
	    explicit constexpr cvCycleCallback(ecSchedulerTaskId task_id) noexcept
	        : task_id_(task_id)
	    {
	    }

	private:
	    const ecSchedulerTaskId task_id_;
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

		/** Stable copy of task->taskId(), captured and validated during setup. */
		ecSchedulerTaskId task_id = ecSchedulerTaskId::invalid;

		/** Per-registration budget; zero disables only the entry-level counter. */
		uint32_t budget_us = 1000U;
		/** Set during setup for normal application policy only. Drivers, Input,
		 * Output and diagnostic services normally run in every program. */
		bool main_program_only = false;

		uint64_t lifetime_cycles = 0U;
		uint32_t invocation_count = 0U;
		uint32_t last_cycles = 0U;
		uint32_t maximum_cycles = 0U;
		uint32_t budget_overrun_count = 0U;
		sTaskRuntimeWindow current_window{};
		std::array<sTaskRuntimeWindow, sTaskRuntimeSnapshot::history_capacity>
			runtime_history{};
		uint8_t runtime_history_next = 0U;
		uint8_t runtime_history_count = 0U;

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
	 * The 1 kHz hardware-timer ISR first advances cLuna::ms() and then releases an
	 * internal Zephyr semaphore. The scheduler treats that semaphore as a wake
	 * notification, runs one current FastRun pass and then continues cooperative
	 * Main-cycle work. Stale wake tokens are never replayed as stale FastRun work.
	 *
	 * The main cycle consists of three phases:
	 *
	 *   Input -> Processing -> Output -> Input -> ...
	 *
	 * The FastRun queue is not part of this Main-cycle sequence. It is executed
	 * once for the current serviced 1 ms hardware tick and is intended for short
	 * high-priority system/driver tasks. After an indivisible callback delay it
	 * resumes immediately for current time; missed invocations are counted rather
	 * than replayed.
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
		static constexpr std::size_t trace_capacity = 64U;
		static constexpr uint32_t default_task_budget_us = 1000U;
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
		 * The interrupt handler advances the authoritative cLuna::ms() clock and
		 * then gives this semaphore. All FastRun and Main task execution remains in
		 * scheduler context. The semaphore is a wake notification, not a clock;
		 * accumulated stale tokens may be collapsed after a delay.
		 */
		struct k_sem timer_1khz_sem;
		std::atomic<int> irq_timer_error_{0};
		std::atomic<uint32_t> last_timer_irq_cycle_{0U};
		std::atomic<uint16_t> active_task_id_{
			static_cast<uint16_t>(ecSchedulerTaskId::invalid)};
		std::atomic<uint32_t> active_callback_id_{0U};
		std::atomic<uint32_t> active_start_cycle_{0U};
		bool accepting_entries_ = true;
		bool initialized_ = false;
		bool timer_configured_ = false;
		bool runtime_timing_ready_ = false;
		uint32_t runtime_frequency_hz_ = 0U;
		uint32_t runtime_cycles_per_us_ = 0U;
			uint32_t current_runtime_ms_ = 0U;
			uint32_t main_cycle_sequence_ = 0U;
			cLuna* runtime_luna_ = nullptr;
			bool frame_epoch_valid_ = false;
			uint64_t frame_epoch_ms_ = 0U;
			uint64_t last_fast_run_ms_ = 0U;
			bool last_fast_run_valid_ = false;
			uint32_t next_main_frame_index_ = 0U;
			uint32_t active_main_frame_index_ = 0U;
			bool main_cycle_active_ = false;
			bool main_recovery_active_ = false;
			bool reserve_used_this_cycle_ = false;
			uint32_t main_recovery_frames_elapsed_ = 0U;
			uint32_t main_recovery_frames_remaining_ = 0U;
			/* Five consecutive unavailable Main frames (50 ticks) are fatal. */
			static constexpr uint32_t main_stall_fatal_frames_ = 5U;
			uint32_t dropped_fast_run_count_ = 0U;
			uint32_t maximum_fast_run_gap_ticks_ = 0U;
			uint32_t phase_budget_overrun_count_ = 0U;
			uint32_t reserve_use_count_ = 0U;
			uint32_t extended_main_cycle_count_ = 0U;
			uint32_t dropped_main_frame_count_ = 0U;
			uint32_t third_main_frame_task_count_ = 0U;
			uint32_t fourth_main_frame_task_count_ = 0U;
			uint64_t next_runtime_window_ms_ = 0U;
			bool runtime_window_finalization_active_ = false;
			uint8_t runtime_window_target_index_ = 0U;
			uint8_t runtime_window_queue_index_ = 0U;
			cScheduleEntry* runtime_window_entry_ = nullptr;
		uint32_t previous_timer_irq_cycle_ = 0U;
		bool previous_timer_irq_valid_ = false;
		uint32_t window_tick_busy_cycles_ = 0U;
		uint32_t window_tick_peak_cycles_ = 0U;
		uint32_t window_tick_jitter_max_cycles_ = 0U;
		uint32_t window_scheduler_wake_max_cycles_ = 0U;
		bool cpu_stats_ready_ = false;
		uint32_t previous_cpu_active_cycles_ = 0U;
		uint64_t previous_cpu_wall_cycles_ = 0U;
		uint64_t window_cpu_execution_cycles_ = 0U;
		uint64_t window_cpu_non_idle_cycles_ = 0U;
		uint16_t window_cpu_peak_permille_ = 0U;
		uint32_t missed_tick_count_ = 0U;
		ecSchedulerTaskId last_budget_overrun_task_id_ = ecSchedulerTaskId::invalid;
		uint32_t last_budget_overrun_callback_id_ = 0U;
		uint32_t last_budget_overrun_cycles_ = 0U;
		uint32_t last_budget_overrun_timestamp_ms_ = 0U;
		std::array<sTaskExecutionTrace, trace_capacity> execution_trace_{};
		std::atomic<uint32_t> execution_trace_sequence_{0U};
		std::array<sSchedulerRuntimeSnapshot, 2U> runtime_snapshots_{};
		std::atomic<uint8_t> published_runtime_snapshot_{0U};

		[[nodiscard]] uint32_t runtimeCounter() const noexcept;
		cScheduleEntry* runMeasuredTask(cScheduleEntry* entry, ecTaskQueue queue) noexcept;
		void recordCompletedTask(
			cScheduleEntry& entry, ecTaskQueue queue, uint32_t duration_cycles) noexcept;
		void beginRuntimeWindowFinalization() noexcept;
		void finalizeRuntimeWindowStep() noexcept;
		void recordTickTiming(uint32_t tick_start_cycles, uint32_t timer_irq_cycles) noexcept;
		void recordCpuLoad() noexcept;
		[[nodiscard]] bool identityAlreadyRegistered(
			ecSchedulerTaskId task_id, uint32_t callback_id) const noexcept;
		void configureRootEntry(
			cScheduleEntry& entry, cvCycleCallback& task, uint32_t callback_id) noexcept;
		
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
		 * Accounts for hardware ticks which elapsed while scheduler execution was
		 * delayed.
		 *
		 * Stale notifications are collapsed without replaying FastRun. A delayed
		 * tick is diagnostic by itself; only a continuous five-frame Main stall,
		 * not the mere presence of another semaphore token, determines FATAL.
		 *
		 * @param luna
		 *        LunaOS system instance used to report the fatal error.
		 */
		void accountFastRunGap(uint64_t now_ms) noexcept;
		void collapseStaleWakeNotifications() noexcept;
		[[nodiscard]] uint32_t mainFrameIndex(uint64_t now_ms) const noexcept;
		[[nodiscard]] uint8_t mainFrameSlot(uint64_t now_ms) const noexcept;
		void startMainCycle(uint32_t frame_index) noexcept;
		void prepareMainCycle(uint64_t now_ms, cLuna* luna);
		void completeMainCycle(uint64_t now_ms, cLuna* luna);
		void updateMainRecovery(uint32_t elapsed_frames, cLuna* luna);
		void reportMainTimingFatal(cLuna* luna, const char* reason);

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
		void runActiveMainTasksUntilTick(
			ecTaskQueue selected_phase, bool unrestricted, cLuna* luna);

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
		bool runNextMainTask(cLuna* luna);
		
		
		uint8_t	step_counter = 0;
						
		void advanceMainPhase(cLuna* luna);
		
		uint32_t	ticks_per_ms = 0;
        uint32_t ticks_per_irq_ = 0;
        cHfTick hf_tick_;
        bool hf_started_ = false;
        std::atomic<bool> hf_actions_enabled_{false};
		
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
		    uint32_t callback_id,
		    uint32_t budget_us = default_task_budget_us
		);

		/**
		 * Return the last complete one-second diagnostic snapshot.
		 *
		 * The fixed top array is ordered by the largest single invocation in
		 * that window. It therefore preserves short deadline threats instead of
		 * allowing a harmless high-frequency callback to hide a rare slow one.
		 */
		[[nodiscard]] sSchedulerRuntimeSnapshot runtimeSnapshot() const noexcept;
		/** Copy the last published snapshot directly into preallocated panic storage.
		 * Terminal caller excludes normal writers; no large stack temporary. */
		void runtimeSnapshot(sSchedulerRuntimeSnapshot& output) const noexcept;

		/** Freeze setup-time registration and make diagnostic indexing stable. */
		[[nodiscard]] bool seal() noexcept;

		/** Number of immutable scheduler entries, including the four LunaOS roots. */
		[[nodiscard]] std::size_t diagnosticEntryCount() const noexcept
		{ return static_cast<std::size_t>(entry_count) + 4U; }

		/** Copy one scheduler entry without exposing mutable scheduler internals. */
		[[nodiscard]] bool diagnosticEntrySnapshot(
			std::size_t index, sTaskRuntimeSnapshot& snapshot) const noexcept;

		/** Number of currently retained execution-trace entries. */
		[[nodiscard]] std::size_t executionTraceCount() const noexcept;

		/** Copy one retained trace entry, oldest entry at index zero. */
		[[nodiscard]] bool executionTraceSnapshot(
			std::size_t index, sTaskExecutionTrace& snapshot) const noexcept;

		/** Emit bounded scheduler state from Zephyr's terminal FATAL context. */
		void logFatalRuntimeDiagnostics() const noexcept;

		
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
		
        /** Setup-only prepared ISR actions. Contexts must outlive the runtime.
         * Activation is explicit; disable before Shutdown/SAFE and establish safe
         * outputs outside this ISR. Timer frequency comes from mcu_parameter.h.
         */
        bool configureHfActions(const cHfTick::Action* actions, std::size_t count) noexcept;
        void enableHfActions(bool enabled) noexcept {
            hf_actions_enabled_.store(enabled, std::memory_order_release);
        }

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
		 * - wait for a 1 kHz wake notification
		 * - observe the ISR-owned current LunaOS time and account missed FastRun
		 * - collapse stale wake notifications without replay
		 * - execute one current FastRun pass
		 * - continue the regular or bounded-recovery Main cycle until the next tick
		 * - feed the MCU watchdog only when a Main cycle completes successfully
		 *
		 * This method is not expected to return.
		 *
		 * @param luna
		 *        LunaOS system instance used for system hooks, watchdog handling
		 *        and fatal error reporting.
		 */
		void schedulerLoop(cLuna* luna);
	};

	/** Called by the central FATAL policy; does nothing before scheduler init. */
	void logSchedulerFatalDiagnostics() noexcept;

	/** Stable diagnostic name for a scheduler task ID; never allocates. */
	[[nodiscard]] const char* schedulerTaskName(ecSchedulerTaskId task_id) noexcept;
		
}//namespace

#endif /* LUNA_OS_CORE_CTASKMANAGER_HPP_ */
