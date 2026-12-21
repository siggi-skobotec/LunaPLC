/*
 * cTaskManager.cpp
 * Project: Luna-PLC 0.1.3; Iteration: 2
 *
 *  Created on: 16.06.2026
 *      Author: skoda
 */


#include "cTaskManager.hpp"
#include "mcu_parameter.h"
#include "cPitDiagnostics.hpp"
#include "luna_os/cLunaFatal.hpp"
#include "luna_os/driver/zephyr/cUart.hpp"
#include "luna_os/cLuna.hpp"
#include "luna_os/cLunaSystemMassageCodes.hpp"
//#include "luna_os/core/USBService.hpp"
#include <new>

#include <zephyr/drivers/counter.h>
#include <zephyr/kernel.h>
#include <zephyr/timing/timing.h>
#if defined(CONFIG_CPU_LOAD)
#include <zephyr/debug/cpu_load.h>
#endif

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaPLC_cTaskManager, LOG_LEVEL_DBG); 

namespace
{
nsLunaPLC::cScheduleManager* runtime_scheduler = nullptr;
nsLunaPLC::sPitDiagnostics pit_stats{};
bool pit_ready = false;
#if defined(LUNA_E31B_PIT_UART)
uint32_t pit_previous = 0U;
#endif
#ifndef LUNA_TIMER_IRQ_HZ
#if defined(LUNA_E31B_PIT_UART)
#define LUNA_TIMER_IRQ_HZ 10000U
#else
#define LUNA_TIMER_IRQ_HZ 1000U
#endif
#endif
static_assert(LUNA_TIMER_IRQ_HZ >= 1000U && LUNA_TIMER_IRQ_HZ % 1000U == 0U,
              "Hardware IRQ rate must be an integral multiple of 1 kHz");
#if defined(LUNA_E31B_PIT_UART)
static_assert(LUNA_TIMER_IRQ_HZ == 10000U, "E31B UART service requires 10 kHz");
#endif

const char* queueName(nsLunaPLC::ecTaskQueue queue) noexcept
{
	switch (queue)
	{
		case nsLunaPLC::ecTaskQueue::fast_run: return "fast";
		case nsLunaPLC::ecTaskQueue::input: return "input";
		case nsLunaPLC::ecTaskQueue::processing: return "processing";
		case nsLunaPLC::ecTaskQueue::output: return "output";
		default: return "invalid";
	}
}
}

const char* nsLunaPLC::schedulerTaskName(ecSchedulerTaskId task_id) noexcept
{
	switch (task_id)
	{
		case ecSchedulerTaskId::luna_system: return "LunaOS";
		case ecSchedulerTaskId::luna_monitor: return "LunaMonitor";
		case ecSchedulerTaskId::luna_monitor_services: return "LunaMonitorServices";
		case ecSchedulerTaskId::adc_manager: return "ADC manager";
		case ecSchedulerTaskId::tmp117: return "TMP117";
		case ecSchedulerTaskId::l260007_application: return "L260007 app";
		case ecSchedulerTaskId::l260009_e31b_application: return "L260009 E31B app";
		case ecSchedulerTaskId::l260009_m4_application: return "L260009 M4 app";
        case ecSchedulerTaskId::l260009_n947_application: return "L260009 N947 app";
		case ecSchedulerTaskId::l260010_application: return "L260010 app";
		case ecSchedulerTaskId::invalid:
		default: return "unknown";
	}
}


nsLunaPLC::cScheduleEntry* nsLunaPLC::cScheduleEntry::runTask(ecTaskQueue task_queue)
{
/*
	switch(task_queue)
	{
		case ecTaskQueue::fast_run:
			LOG_INF(" -=- Type: FastRUN  - requrst_id: %i -=- \n", this->callback_id);
			break;
		case ecTaskQueue::input:
			LOG_INF(" -=- Type: Input  - requrst_id: %i -=- \n", this->callback_id);
			break;
		case ecTaskQueue::processing:
			LOG_INF(" -=- Type: Processing  - requrst_id: %i -=- \n", this->callback_id);
			break;
		case ecTaskQueue::output:
			LOG_INF(" -=- Type: Output  - requrst_id: %i -=- \n", this->callback_id);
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
		    uint32_t callback_id,
		    uint32_t budget_us )
{
    /*
     * This is setup code.
     *
     * Invalid arguments are considered programming errors. Depending on the
     * final Luna error handling policy, these checks may later be replaced by
     * a defined fatal error handler.
     */
	if (task == nullptr || !accepting_entries_ ||
	    task->taskId() == ecSchedulerTaskId::invalid ||
	    this->identityAlreadyRegistered(task->taskId(), callback_id))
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
	new_entry->task_id = task->taskId();
	new_entry->budget_us = budget_us;
    new_entry->task = task;

    this->insertEntrySorted(root_entry, new_entry);

    this->entry_count++;

    return new_entry;
}

bool nsLunaPLC::cScheduleManager::identityAlreadyRegistered(
	ecSchedulerTaskId task_id, uint32_t callback_id) const noexcept
{
	const cScheduleEntry* const roots[] = {
		&this->tasklist_root_fastRun,
		&this->tasklist_root_input,
		&this->tasklist_root_processing,
		&this->tasklist_root_output,
	};
	for (const cScheduleEntry* root : roots)
	{
		for (const cScheduleEntry* entry = root; entry != nullptr; entry = entry->next)
		{
			if (entry->task != nullptr && entry->task_id == task_id &&
			    entry->callback_id == callback_id)
			{
				return true;
			}
		}
	}
	return false;
}

void nsLunaPLC::cScheduleManager::configureRootEntry(
	cScheduleEntry& entry, cvCycleCallback& task, uint32_t callback_id) noexcept
{
	entry.priority = cScheduleEntry::root_priority;
	entry.task = &task;
	entry.task_id = task.taskId();
	entry.callback_id = callback_id;
	entry.budget_us = default_task_budget_us;
	entry.next = nullptr;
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
		current_entry = this->runMeasuredTask(current_entry, queue);
    }
}

uint32_t nsLunaPLC::cScheduleManager::runtimeCounter() const noexcept
{
	return this->runtime_timing_ready_
		? static_cast<uint32_t>(timing_counter_get())
		: 0U;
}

nsLunaPLC::cScheduleEntry* nsLunaPLC::cScheduleManager::runMeasuredTask(
	cScheduleEntry* entry, ecTaskQueue queue) noexcept
{
	if (entry == nullptr || entry->task == nullptr)
	{
		return nullptr;
	}
	if (entry->main_program_only && this->runtime_luna_ != nullptr &&
	    this->runtime_luna_->operatingProgram() != ecOperatingProgram::main_loop)
	{
		return entry->next;
	}
	if (!this->runtime_timing_ready_)
	{
		return entry->runTask(queue);
	}

	const uint32_t start = this->runtimeCounter();
	this->active_start_cycle_.store(start, std::memory_order_relaxed);
	this->active_callback_id_.store(entry->callback_id, std::memory_order_relaxed);
	this->active_task_id_.store(
		static_cast<uint16_t>(entry->task_id), std::memory_order_release);

	entry->task->onTaskManagerCycle(queue, entry->callback_id);

	const uint32_t duration = this->runtimeCounter() - start;
	this->active_task_id_.store(
		static_cast<uint16_t>(ecSchedulerTaskId::invalid),
		std::memory_order_release);
	this->recordCompletedTask(*entry, queue, duration);
	return entry->next;
}

void nsLunaPLC::cScheduleManager::recordCompletedTask(
	cScheduleEntry& entry, ecTaskQueue queue, uint32_t duration_cycles) noexcept
{
	entry.last_cycles = duration_cycles;
	entry.lifetime_cycles += duration_cycles;
	++entry.invocation_count;
	if (duration_cycles > entry.maximum_cycles)
	{
		entry.maximum_cycles = duration_cycles;
	}
	entry.current_window.total_cycles += duration_cycles;
	++entry.current_window.invocation_count;
	if (queue != ecTaskQueue::fast_run && this->main_cycle_active_ &&
	    this->frame_epoch_valid_ && this->runtime_luna_ != nullptr)
	{
		const uint32_t completion_frame = this->mainFrameIndex(this->runtime_luna_->ms());
		const uint32_t elapsed_frames =
			completion_frame - this->active_main_frame_index_;
		if (elapsed_frames == 2U)
		{
			++this->third_main_frame_task_count_;
		}
		else if (elapsed_frames == 3U)
		{
			++this->fourth_main_frame_task_count_;
		}
	}
	if (duration_cycles > entry.current_window.maximum_cycles)
	{
		entry.current_window.maximum_cycles = duration_cycles;
	}
	if (entry.budget_us != 0U &&
	    duration_cycles > entry.budget_us * this->runtime_cycles_per_us_)
	{
		++entry.current_window.budget_overrun_count;
		++entry.budget_overrun_count;
		this->last_budget_overrun_task_id_ = entry.task_id;
		this->last_budget_overrun_callback_id_ = entry.callback_id;
		this->last_budget_overrun_cycles_ = duration_cycles;
		this->last_budget_overrun_timestamp_ms_ = this->current_runtime_ms_;
	}

	const uint32_t sequence =
		this->execution_trace_sequence_.load(std::memory_order_relaxed);
	auto& trace = this->execution_trace_[sequence % trace_capacity];
	trace.task_id = entry.task_id;
	trace.callback_id = entry.callback_id;
	trace.queue = queue;
	trace.main_step = this->step_counter;
	trace.main_cycle = this->main_cycle_sequence_;
	trace.timestamp_ms = this->current_runtime_ms_;
	trace.duration_cycles = duration_cycles;
	std::atomic_thread_fence(std::memory_order_release);
	this->execution_trace_sequence_.store(sequence + 1U, std::memory_order_release);
}

void nsLunaPLC::cScheduleManager::beginRuntimeWindowFinalization() noexcept
{
	if (!this->runtime_timing_ready_ || this->runtime_frequency_hz_ == 0U ||
	    this->runtime_window_finalization_active_)
	{
		return;
	}

	const uint8_t published =
		this->published_runtime_snapshot_.load(std::memory_order_relaxed);
	const uint8_t target_index = static_cast<uint8_t>(published ^ 1U);
	auto& snapshot = this->runtime_snapshots_[target_index];
	snapshot = {};
	snapshot.valid = true;
	snapshot.counter_frequency_hz = this->runtime_frequency_hz_;
	snapshot.missed_tick_count = this->missed_tick_count_;
	snapshot.dropped_fast_run_count = this->dropped_fast_run_count_;
	snapshot.maximum_fast_run_gap_ticks = this->maximum_fast_run_gap_ticks_;
	snapshot.phase_budget_overrun_count = this->phase_budget_overrun_count_;
	snapshot.reserve_use_count = this->reserve_use_count_;
	snapshot.extended_main_cycle_count = this->extended_main_cycle_count_;
	snapshot.dropped_main_frame_count = this->dropped_main_frame_count_;
	snapshot.third_main_frame_task_count = this->third_main_frame_task_count_;
	snapshot.fourth_main_frame_task_count = this->fourth_main_frame_task_count_;
	snapshot.main_recovery_frames_remaining =
		this->main_recovery_frames_remaining_;
	snapshot.main_recovery_active = this->main_recovery_active_;
	snapshot.tick_jitter_max_cycles = this->window_tick_jitter_max_cycles_;
	snapshot.scheduler_wake_max_cycles = this->window_scheduler_wake_max_cycles_;
	snapshot.last_budget_overrun_task_id = this->last_budget_overrun_task_id_;
	snapshot.last_budget_overrun_callback_id =
		this->last_budget_overrun_callback_id_;
	snapshot.last_budget_overrun_cycles = this->last_budget_overrun_cycles_;
	snapshot.last_budget_overrun_timestamp_ms =
		this->last_budget_overrun_timestamp_ms_;

	const uint64_t scheduler_average_permille =
		(static_cast<uint64_t>(this->window_tick_busy_cycles_) * 1000U) /
		this->runtime_frequency_hz_;
	const uint32_t one_ms_cycles = this->runtime_frequency_hz_ / 1000U;
	const uint64_t scheduler_peak_permille = one_ms_cycles == 0U ? 0U :
		(static_cast<uint64_t>(this->window_tick_peak_cycles_) * 1000U) /
		one_ms_cycles;
	snapshot.scheduler_average_permille = static_cast<uint16_t>(
		scheduler_average_permille > UINT16_MAX ? UINT16_MAX :
		scheduler_average_permille);
	snapshot.scheduler_peak_permille = static_cast<uint16_t>(
		scheduler_peak_permille > UINT16_MAX ? UINT16_MAX :
		scheduler_peak_permille);
	if (this->window_cpu_execution_cycles_ != 0U)
	{
		snapshot.cpu_valid = true;
		const uint64_t cpu_average_permille =
			(this->window_cpu_non_idle_cycles_ * 1000U) /
			this->window_cpu_execution_cycles_;
		snapshot.cpu_average_permille = static_cast<uint16_t>(
			cpu_average_permille > 1000U ? 1000U : cpu_average_permille);
		snapshot.cpu_peak_permille = this->window_cpu_peak_permille_;
	}

	/* Freeze the aggregate window now. Entry histories are copied one per
	 * later scheduler tick so diagnostics never form a monolithic 1 Hz task. */
	this->window_tick_busy_cycles_ = 0U;
	this->window_tick_peak_cycles_ = 0U;
	this->window_tick_jitter_max_cycles_ = 0U;
	this->window_scheduler_wake_max_cycles_ = 0U;
	this->window_cpu_execution_cycles_ = 0U;
	this->window_cpu_non_idle_cycles_ = 0U;
	this->window_cpu_peak_permille_ = 0U;
	this->runtime_window_target_index_ = target_index;
	this->runtime_window_queue_index_ = 0U;
	this->runtime_window_entry_ = &this->tasklist_root_fastRun;
	this->runtime_window_finalization_active_ = true;
}

void nsLunaPLC::cScheduleManager::finalizeRuntimeWindowStep() noexcept
{
	if (!this->runtime_window_finalization_active_) { return; }

	struct sQueueRoot
	{
		cScheduleEntry* root;
		ecTaskQueue queue;
	};
	const sQueueRoot roots[] = {
		{&this->tasklist_root_fastRun, ecTaskQueue::fast_run},
		{&this->tasklist_root_input, ecTaskQueue::input},
		{&this->tasklist_root_processing, ecTaskQueue::processing},
		{&this->tasklist_root_output, ecTaskQueue::output},
	};
	while (this->runtime_window_entry_ == nullptr &&
	       this->runtime_window_queue_index_ < std::size(roots))
	{
		++this->runtime_window_queue_index_;
		if (this->runtime_window_queue_index_ < std::size(roots))
		{
			this->runtime_window_entry_ =
				roots[this->runtime_window_queue_index_].root;
		}
	}
	if (this->runtime_window_queue_index_ >= std::size(roots))
	{
		std::atomic_thread_fence(std::memory_order_release);
		this->published_runtime_snapshot_.store(
			this->runtime_window_target_index_, std::memory_order_release);
		this->runtime_window_finalization_active_ = false;
		return;
	}

	auto& snapshot = this->runtime_snapshots_[this->runtime_window_target_index_];
	cScheduleEntry* const entry = this->runtime_window_entry_;
	this->runtime_window_entry_ = entry->next;
	const auto window = entry->current_window;
	entry->current_window = {};
	if (window.invocation_count != 0U)
	{
			sTaskRuntimeSnapshot candidate{};
			candidate.task_id = entry->task_id;
			candidate.callback_id = entry->callback_id;
			candidate.queue = roots[this->runtime_window_queue_index_].queue;
			candidate.average_cycles = window.total_cycles / window.invocation_count;
			candidate.maximum_cycles = window.maximum_cycles;
			candidate.total_cycles = window.total_cycles;
			candidate.invocation_count = window.invocation_count;
			candidate.budget_overrun_count = window.budget_overrun_count;
			candidate.lifetime_budget_overrun_count = entry->budget_overrun_count;
			snapshot.task_budget_overrun_count += window.budget_overrun_count;
			snapshot.lifetime_task_budget_overrun_count +=
				entry->budget_overrun_count;

			entry->runtime_history[entry->runtime_history_next] = window;
			entry->runtime_history_next = static_cast<uint8_t>(
				(entry->runtime_history_next + 1U) %
				sTaskRuntimeSnapshot::history_capacity);
			if (entry->runtime_history_count < sTaskRuntimeSnapshot::history_capacity)
			{
				++entry->runtime_history_count;
			}
			candidate.history_count = entry->runtime_history_count;
			for (uint8_t age = 0U; age < candidate.history_count; ++age)
			{
				const std::size_t source =
					(entry->runtime_history_next +
					 sTaskRuntimeSnapshot::history_capacity -
					 candidate.history_count + age) %
					sTaskRuntimeSnapshot::history_capacity;
				candidate.history[age] = entry->runtime_history[source];
			}

			std::size_t position = 0U;
			while (position < snapshot.top_count &&
			       snapshot.top[position].maximum_cycles >= candidate.maximum_cycles)
			{
				++position;
			}
			if (position >= sSchedulerRuntimeSnapshot::top_capacity)
			{
				return;
			}
			const std::size_t old_count = snapshot.top_count;
			const std::size_t new_count = old_count < sSchedulerRuntimeSnapshot::top_capacity
				? old_count + 1U : old_count;
			for (std::size_t move = new_count; move > position + 1U; --move)
			{
				snapshot.top[move - 1U] = snapshot.top[move - 2U];
			}
			snapshot.top[position] = candidate;
			snapshot.top_count = static_cast<uint8_t>(new_count);
	}
}

void nsLunaPLC::cScheduleManager::recordTickTiming(
	uint32_t tick_start_cycles, uint32_t timer_irq_cycles) noexcept
{
	if (!this->runtime_timing_ready_)
	{
		return;
	}
	const uint32_t tick_end_cycles = this->runtimeCounter();
	const uint32_t busy_cycles = tick_end_cycles - tick_start_cycles;
	this->window_tick_busy_cycles_ += busy_cycles;
	if (busy_cycles > this->window_tick_peak_cycles_)
	{
		this->window_tick_peak_cycles_ = busy_cycles;
	}
	const uint32_t wake_cycles = tick_start_cycles - timer_irq_cycles;
	if (wake_cycles > this->window_scheduler_wake_max_cycles_)
	{
		this->window_scheduler_wake_max_cycles_ = wake_cycles;
	}
	if (this->previous_timer_irq_valid_)
	{
		const uint32_t period = timer_irq_cycles - this->previous_timer_irq_cycle_;
		const uint32_t expected = this->runtime_frequency_hz_ / 1000U;
		const uint32_t jitter = period > expected ? period - expected : expected - period;
		if (jitter > this->window_tick_jitter_max_cycles_)
		{
			this->window_tick_jitter_max_cycles_ = jitter;
		}
	}
	this->previous_timer_irq_cycle_ = timer_irq_cycles;
	this->previous_timer_irq_valid_ = true;
	this->recordCpuLoad();
}

void nsLunaPLC::cScheduleManager::recordCpuLoad() noexcept
{
	/*
	 * On MCXE31B the architectural DWT counter stops while the Cortex-M7 is
	 * sleeping in WFI.  Its delta therefore represents cycles for which the
	 * core was actually clocked, including interrupt and non-Luna thread work.
	 * Zephyr's system-cycle counter remains the wall-time reference across WFI.
	 * Comparing both counters avoids attributing the sleeping interval to CPU
	 * load.  The two clock domains need not have the same frequency.
	 */
	const uint32_t active_now = this->runtimeCounter();
	const uint64_t wall_now = k_cycle_get_64();
	if (!this->cpu_stats_ready_)
	{
		this->previous_cpu_active_cycles_ = active_now;
		this->previous_cpu_wall_cycles_ = wall_now;
		this->cpu_stats_ready_ = true;
		return;
	}

	const uint32_t active_delta = active_now - this->previous_cpu_active_cycles_;
	const uint64_t wall_delta = wall_now - this->previous_cpu_wall_cycles_;
	this->previous_cpu_active_cycles_ = active_now;
	this->previous_cpu_wall_cycles_ = wall_now;

	const uint32_t wall_frequency = sys_clock_hw_cycles_per_sec();
	if (wall_delta == 0U || wall_frequency == 0U ||
	    this->runtime_frequency_hz_ == 0U)
	{
		return;
	}

	/* Store both accumulators in their native domains; conversion is done
	 * before accumulation so the one-second average remains overflow-safe. */
#if !defined(CONFIG_CPU_LOAD)
	const uint64_t active_ns =
		(static_cast<uint64_t>(active_delta) * 1000000000ULL) /
		this->runtime_frequency_hz_;
#else
	(void)active_delta;
#endif
	const uint64_t wall_ns =
		(wall_delta * 1000000000ULL) / wall_frequency;
#if defined(CONFIG_CPU_LOAD)
	/* MCXA156 DWT continues counting through WFI in this clock setup.
	 * Use Zephyr's idle-entry/IRQ-exit accounting instead. Snapshot/reset
	 * its 64-bit counters atomically against interrupts on this 32-bit MCU. */
	const unsigned int key = irq_lock();
	const int load = cpu_load_get(true);
	irq_unlock(key);
	const uint64_t bounded_active_ns =
		wall_ns * static_cast<uint32_t>(load < 0 ? 0 : (load > 1000 ? 1000 : load)) / 1000U;
#else
	const uint64_t bounded_active_ns = active_ns > wall_ns ? wall_ns : active_ns;
#endif
	this->window_cpu_execution_cycles_ += wall_ns;
	this->window_cpu_non_idle_cycles_ += bounded_active_ns;
	if (wall_ns != 0U)
	{
		const uint64_t sample_permille =
			(bounded_active_ns * 1000U) / wall_ns;
		const uint16_t bounded = static_cast<uint16_t>(
			sample_permille > 1000U ? 1000U : sample_permille);
		if (bounded > this->window_cpu_peak_permille_)
		{
			this->window_cpu_peak_permille_ = bounded;
		}
	}
}

nsLunaPLC::sSchedulerRuntimeSnapshot
nsLunaPLC::cScheduleManager::runtimeSnapshot() const noexcept
{
	const uint8_t index =
		this->published_runtime_snapshot_.load(std::memory_order_acquire);
	return this->runtime_snapshots_[index];
}

void nsLunaPLC::cScheduleManager::runtimeSnapshot(sSchedulerRuntimeSnapshot& output) const noexcept
{
    const uint8_t index = this->published_runtime_snapshot_.load(std::memory_order_acquire);
    output = this->runtime_snapshots_[index];
}

bool nsLunaPLC::cScheduleManager::seal() noexcept
{
	if (!this->initialized_ || !this->accepting_entries_) { return false; }
	this->accepting_entries_ = false;
	return true;
}

bool nsLunaPLC::cScheduleManager::diagnosticEntrySnapshot(
	std::size_t index, sTaskRuntimeSnapshot& snapshot) const noexcept
{
	struct sQueueRoot
	{
		const cScheduleEntry* root;
		ecTaskQueue queue;
	};
	const sQueueRoot roots[] = {
		{&this->tasklist_root_fastRun, ecTaskQueue::fast_run},
		{&this->tasklist_root_input, ecTaskQueue::input},
		{&this->tasklist_root_processing, ecTaskQueue::processing},
		{&this->tasklist_root_output, ecTaskQueue::output},
	};
	std::size_t current = 0U;
	for (const auto& queue_root : roots)
	{
		for (const cScheduleEntry* entry = queue_root.root;
		     entry != nullptr; entry = entry->next, ++current)
		{
			if (current != index) { continue; }
			snapshot = {};
			snapshot.task_id = entry->task_id;
			snapshot.callback_id = entry->callback_id;
			snapshot.queue = queue_root.queue;
			snapshot.total_cycles = static_cast<uint32_t>(
				entry->lifetime_cycles > UINT32_MAX ? UINT32_MAX : entry->lifetime_cycles);
			snapshot.invocation_count = entry->invocation_count;
			snapshot.average_cycles = entry->invocation_count == 0U ? 0U :
				static_cast<uint32_t>(entry->lifetime_cycles / entry->invocation_count);
			snapshot.maximum_cycles = entry->maximum_cycles;
			snapshot.budget_overrun_count = entry->current_window.budget_overrun_count;
			snapshot.lifetime_budget_overrun_count = entry->budget_overrun_count;
			snapshot.history_count = entry->runtime_history_count;
			for (uint8_t age = 0U; age < snapshot.history_count; ++age)
			{
				const std::size_t source =
					(entry->runtime_history_next + sTaskRuntimeSnapshot::history_capacity -
					 snapshot.history_count + age) % sTaskRuntimeSnapshot::history_capacity;
				snapshot.history[age] = entry->runtime_history[source];
			}
			return true;
		}
	}
	return false;
}

std::size_t nsLunaPLC::cScheduleManager::executionTraceCount() const noexcept
{
	const uint32_t sequence = this->execution_trace_sequence_.load(std::memory_order_acquire);
	return sequence < trace_capacity ? sequence : trace_capacity;
}

bool nsLunaPLC::cScheduleManager::executionTraceSnapshot(
	std::size_t index, sTaskExecutionTrace& snapshot) const noexcept
{
	const uint32_t published = this->execution_trace_sequence_.load(std::memory_order_acquire);
	const std::size_t available = published < trace_capacity ? published : trace_capacity;
	if (index >= available) { return false; }
	const uint32_t oldest = published - static_cast<uint32_t>(available);
	snapshot = this->execution_trace_[(oldest + static_cast<uint32_t>(index)) % trace_capacity];
	return true;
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
	if (system_task->taskId() == ecSchedulerTaskId::invalid)
	{
		if (nsLunaPLC::sgLuna != nullptr)
		{
			nsLunaPLC::sgLuna->handleSystemMessage(
				ecSystemMessageCode::scheduler_invalid_state_fatal,
				"Scheduler system callback has invalid task ID", 0, 0);
		}
		return;
	}
	this->initialized_ = true;
	this->configureRootEntry(this->tasklist_root_fastRun, *system_task, 1U);
	this->configureRootEntry(this->tasklist_root_input, *system_task, 2U);
	this->configureRootEntry(this->tasklist_root_processing, *system_task, 3U);
	this->configureRootEntry(this->tasklist_root_output, *system_task, 4U);
	runtime_scheduler = this;
	
	this->next_main_entry = &this->tasklist_root_input;
}

bool nsLunaPLC::cScheduleManager::configureHfActions(
    const cHfTick::Action* actions, std::size_t count) noexcept
{
    return timer_configured_ && !hf_started_ && hf_tick_.configure(LUNA_TIMER_IRQ_HZ, actions, count);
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
    (void)hf_tick_.configure(LUNA_TIMER_IRQ_HZ);
	
}

bool nsLunaPLC::cScheduleManager::runNextMainTask(cLuna* luna)
{
	this->next_main_entry =
	        this->runMeasuredTask(this->next_main_entry, this->active_main_phase);

    if (this->next_main_entry == nullptr)
    {
	        this->advanceMainPhase(luna);

        return false;
    }

    return true;
}


void nsLunaPLC::cScheduleManager::advanceMainPhase(cLuna* luna)
{
	if (!this->main_recovery_active_ && this->runtime_luna_ != nullptr)
	{
		const uint64_t now_ms = this->runtime_luna_->ms();
		const uint64_t frame_start = this->frame_epoch_ms_ +
			static_cast<uint64_t>(this->active_main_frame_index_) * 10U;
		uint8_t nominal_end = 10U;
		switch (this->active_main_phase)
		{
			case ecTaskQueue::input: nominal_end = 2U; break;
			case ecTaskQueue::processing: nominal_end = 6U; break;
			case ecTaskQueue::output: nominal_end = 8U; break;
			case ecTaskQueue::fast_run: break;
		}
		if (now_ms >= frame_start + nominal_end)
		{
			++this->phase_budget_overrun_count_;
		}
	}

    switch (this->active_main_phase)
    {
        case nsLunaPLC::ecTaskQueue::input:
            this->active_main_phase = nsLunaPLC::ecTaskQueue::processing;
            break;

        case nsLunaPLC::ecTaskQueue::processing:
            this->active_main_phase = nsLunaPLC::ecTaskQueue::output;
            break;

	        case nsLunaPLC::ecTaskQueue::output:
			this->completeMainCycle(
				this->runtime_luna_ == nullptr ? 0U : this->runtime_luna_->ms(), luna);
			return;

        case nsLunaPLC::ecTaskQueue::fast_run:
        default:
            nsLunaPLC::sgLuna->handleSystemMessage(nsLunaPLC::ecSystemMessageCode::scheduler_invalid_state_fatal,
                "cScheduleManager::advanceMainPhase: invalid main-cycle phase", 0, 0
            );
            break;
    }

    this->next_main_entry = this->getRootEntry(this->active_main_phase);
}

void nsLunaPLC::cScheduleManager::runActiveMainTasksUntilTick(
	ecTaskQueue selected_phase, bool unrestricted, cLuna* luna)
{
	if (!this->main_cycle_active_ ||
	    (!unrestricted && this->active_main_phase != selected_phase))
	{
		return;
	}
	while (this->main_cycle_active_ && !this->is1kHzTickPending())
	{
		if (!this->main_recovery_active_ && this->runtime_luna_ != nullptr &&
		    this->mainFrameSlot(this->runtime_luna_->ms()) >= 8U &&
		    !this->reserve_used_this_cycle_)
		{
			this->reserve_used_this_cycle_ = true;
			++this->reserve_use_count_;
		}
		const bool phase_has_more = this->runNextMainTask(luna);
		if (!unrestricted && !phase_has_more)
		{
			break;
		}
	}
}

uint32_t nsLunaPLC::cScheduleManager::mainFrameIndex(uint64_t now_ms) const noexcept
{
	return static_cast<uint32_t>((now_ms - this->frame_epoch_ms_) / 10U);
}

uint8_t nsLunaPLC::cScheduleManager::mainFrameSlot(uint64_t now_ms) const noexcept
{
	return static_cast<uint8_t>((now_ms - this->frame_epoch_ms_) % 10U);
}

void nsLunaPLC::cScheduleManager::startMainCycle(uint32_t frame_index) noexcept
{
	if (this->runtime_luna_ != nullptr) { this->runtime_luna_->beginProgramCycle(); }
	this->active_main_frame_index_ = frame_index;
	this->main_cycle_sequence_ = frame_index;
	this->active_main_phase = ecTaskQueue::input;
	this->next_main_entry = this->getRootEntry(ecTaskQueue::input);
	this->main_cycle_active_ = true;
	this->main_recovery_active_ = false;
	this->main_recovery_frames_elapsed_ = 0U;
	this->main_recovery_frames_remaining_ = 0U;
	this->reserve_used_this_cycle_ = false;
}

void nsLunaPLC::cScheduleManager::reportMainTimingFatal(
	cLuna* luna, const char* reason)
{
	if (luna != nullptr)
	{
		luna->handleSystemMessage(ecSystemMessageCode::realtime_cycle_lost_fatal,
			reason, static_cast<int>(this->active_main_frame_index_),
			static_cast<int>(this->main_recovery_frames_elapsed_));
	}
}

void nsLunaPLC::cScheduleManager::updateMainRecovery(
	uint32_t elapsed_frames, cLuna* luna)
{
	if (elapsed_frames == 0U)
	{
		return;
	}
	if (!this->main_recovery_active_)
	{
		this->main_recovery_active_ = true;
		++this->extended_main_cycle_count_;
	}
	if (elapsed_frames > this->main_recovery_frames_elapsed_)
	{
		this->dropped_main_frame_count_ +=
			elapsed_frames - this->main_recovery_frames_elapsed_;
		this->main_recovery_frames_elapsed_ = elapsed_frames;
	}
	this->main_recovery_frames_remaining_ =
		(elapsed_frames < this->main_stall_fatal_frames_)
			? this->main_stall_fatal_frames_ - elapsed_frames : 0U;
	if (elapsed_frames >= this->main_stall_fatal_frames_)
	{
		this->reportMainTimingFatal(
			luna, "Main work unavailable for five consecutive 10 ms frames");
	}
}

void nsLunaPLC::cScheduleManager::prepareMainCycle(uint64_t now_ms, cLuna* luna)
{
	if (!this->frame_epoch_valid_)
	{
		this->frame_epoch_ms_ = shared::instance() ? now_ms - now_ms % 10U : now_ms;
		this->frame_epoch_valid_ = true;
		this->next_main_frame_index_ = 0U;
	}
	const uint32_t frame = this->mainFrameIndex(now_ms);
	if (this->main_cycle_active_)
	{
		const uint32_t elapsed_frames = frame - this->active_main_frame_index_;
		if (elapsed_frames != 0U)
		{
			this->updateMainRecovery(elapsed_frames, luna);
		}
		return;
	}
	if (frame < this->next_main_frame_index_)
	{
		return;
	}
	const uint32_t late_frames = frame - this->next_main_frame_index_;
	if (late_frames >= this->main_stall_fatal_frames_)
	{
		this->active_main_frame_index_ = this->next_main_frame_index_;
		this->main_recovery_frames_elapsed_ = late_frames;
		this->reportMainTimingFatal(luna,
			"Main work did not start for five consecutive 10 ms frames");
		return;
	}
	this->startMainCycle(this->next_main_frame_index_);
	if (late_frames != 0U)
	{
		this->updateMainRecovery(late_frames, luna);
	}
}

void nsLunaPLC::cScheduleManager::completeMainCycle(uint64_t now_ms, cLuna* luna)
{
	const uint32_t completion_frame = this->mainFrameIndex(now_ms);
	const uint32_t elapsed_frames =
		completion_frame - this->active_main_frame_index_;
	if (elapsed_frames >= this->main_stall_fatal_frames_)
	{
		this->updateMainRecovery(elapsed_frames, luna);
		return;
	}
	if (elapsed_frames != 0U)
	{
		this->updateMainRecovery(elapsed_frames, luna);
	}
	this->main_cycle_active_ = false;
	this->next_main_entry = nullptr;
	this->next_main_frame_index_ = completion_frame + 1U;
	luna->completedCoreCycle();
	luna->mcu().completedMainCycle(now_ms);
	luna->__watchdog_reset();
	luna->completeProgramCycle();
	this->main_recovery_active_ = false;
	this->main_recovery_frames_elapsed_ = 0U;
	this->main_recovery_frames_remaining_ = 0U;
}

void nsLunaPLC::cScheduleManager::accountFastRunGap(uint64_t now_ms) noexcept
{
	uint64_t gap = 1U;
	if (this->last_fast_run_valid_)
	{
		gap = now_ms - this->last_fast_run_ms_;
		if (gap == 0U) { gap = 1U; }
	}
	this->last_fast_run_ms_ = now_ms;
	this->last_fast_run_valid_ = true;
	const uint32_t capped_gap = gap > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(gap);
	if (capped_gap > this->maximum_fast_run_gap_ticks_)
	{
		this->maximum_fast_run_gap_ticks_ = capped_gap;
	}
	if (gap > 1U)
	{
		const uint64_t dropped = gap - 1U;
		const uint32_t increment = dropped > UINT32_MAX ? UINT32_MAX :
			static_cast<uint32_t>(dropped);
		this->missed_tick_count_ += increment;
		this->dropped_fast_run_count_ += increment;
	}
}

void nsLunaPLC::cScheduleManager::collapseStaleWakeNotifications() noexcept
{
	while (k_sem_take(&this->timer_1khz_sem, K_NO_WAIT) == 0) {}
}


bool nsLunaPLC::cScheduleManager::firstSetup1kHzTimerInterrupt()
{
	switch (timer_mode)
	{
		case ecTimerMode::DYNAMIC_TOP:
			{
				this->next_tick += this->ticks_per_irq_;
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
				    .ticks = this->ticks_per_irq_,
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
    if (auto* m=shared::instance(); m && !m->isMain()) {
        k_sem_init(&timer_1khz_sem,0,255);
        shared::startTick([](void* p){ auto* self=static_cast<cScheduleManager*>(p);
            self->last_timer_irq_cycle_.store(static_cast<uint32_t>(timing_counter_get()),std::memory_order_release);
            k_sem_give(&self->timer_1khz_sem); },this);
        return;
    }
	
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

    if (timer_frequency % LUNA_TIMER_IRQ_HZ != 0U || timer_frequency < LUNA_TIMER_IRQ_HZ)
    {
        nsLunaPLC::sgLuna->handleSystemMessage(
            ecSystemMessageCode::timer_1khz_invalid_frequency_fatal,
            "Counter cannot represent configured HF cadence exactly", timer_frequency, LUNA_TIMER_IRQ_HZ);
        return;
    }
    ticks_per_irq_ = timer_frequency / LUNA_TIMER_IRQ_HZ;
    hf_started_ = true;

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

    LOG_INF(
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
	/*
	 * The architecture timing provider is owned by the scheduler diagnostics.
	 * Start it only after setup has finished, immediately before any runtime
	 * measurement is taken.  Merely querying timing_freq_get() does not enable
	 * the Cortex-M DWT cycle counter.
	 */
	timing_init();
	timing_start();
	const uint64_t timing_frequency = timing_freq_get();
	if (timing_frequency > 0U && timing_frequency <= UINT32_MAX)
	{
		this->runtime_frequency_hz_ = static_cast<uint32_t>(timing_frequency);
		this->runtime_cycles_per_us_ = this->runtime_frequency_hz_ / 1000000U;
		this->runtime_timing_ready_ = this->runtime_cycles_per_us_ != 0U;
		cLuna::enableInterruptDiagnostics(this->runtime_frequency_hz_);
	}
	this->recordCpuLoad();
	this->runtime_luna_ = luna;

    nsCommunicationBuffer::cUART::takeOverRuntime();
    pit_stats.frequency = this->runtime_frequency_hz_;
	    this->setup1kHzTimer();
    pit_ready = true;
    if(auto* m=shared::instance(); m && m->isMain())shared::startTick(nullptr,nullptr);
	
    while (true)
    {
        k_sem_take(
            &this->timer_1khz_sem,
            K_FOREVER
        );
		const uint32_t tick_start_cycles = this->runtimeCounter();
		const uint32_t timer_irq_cycles =
			this->last_timer_irq_cycle_.load(std::memory_order_acquire);

//		uint32_t t0 = k_cycle_get_32();
		
		const int irq_error = this->irq_timer_error_.exchange(0, std::memory_order_acq_rel);
		if (irq_error != 0)
		{
			luna->handleSystemMessage(ecSystemMessageCode::timer_1khz_set_top_failed_fatal,
			    "Timer IRQ deadline or HF action budget failed", irq_error, 0);
		}
			const uint64_t now_ms = luna->ms();
			this->current_runtime_ms_ = static_cast<uint32_t>(now_ms);
			this->accountFastRunGap(now_ms);
			this->collapseStaleWakeNotifications();

	        this->runQueue(
            &this->tasklist_root_fastRun,
            nsLunaPLC::ecTaskQueue::fast_run
	        );
			const uint64_t after_fast_run_ms = luna->ms();
			this->current_runtime_ms_ = static_cast<uint32_t>(after_fast_run_ms);
			this->prepareMainCycle(after_fast_run_ms, luna);
			this->step_counter = this->frame_epoch_valid_
				? this->mainFrameSlot(after_fast_run_ms) : 0U;

			ecTaskQueue active_phase = ecTaskQueue::input;
			bool unrestricted = this->main_recovery_active_;
			switch (this->step_counter)
			{
				case 0:
				case 1:
				active_phase = ecTaskQueue::input;
				break;
			case 2:
			case 3:
			case 4:
			case 5:
					active_phase = ecTaskQueue::processing;
					break;
				case 6:
				case 7:
					active_phase = ecTaskQueue::output;
					break;
				case 8:
				case 9:
					unrestricted = true;
					active_phase = this->active_main_phase;
					break;
			}
	        this->runActiveMainTasksUntilTick(active_phase, unrestricted, luna);
		this->recordTickTiming(tick_start_cycles, timer_irq_cycles);
		if (this->next_runtime_window_ms_ == 0U)
		{
			this->next_runtime_window_ms_ = after_fast_run_ms + 1000U;
		}
		else if (after_fast_run_ms >= this->next_runtime_window_ms_)
		{
			this->beginRuntimeWindowFinalization();
			this->next_runtime_window_ms_ = after_fast_run_ms + 1000U;
		}
		this->finalizeRuntimeWindowStep();

//		uint32_t t1 = k_cycle_get_32();
		

//		uint32_t cycles = t1 - t0;
//		luna->us_activ_running += k_cyc_to_us_floor32(cycles);

    }
}

bool nsLunaPLC::cScheduleManager::is1kHzTickPending()
{
    return k_sem_count_get(&this->timer_1khz_sem) > 0u;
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
#if defined(LUNA_E31B_PIT_UART)
    const uint32_t start = DWT->CYCCNT;
    if (binaryPanicActive())
    {
        nsCommunicationBuffer::cUART::pollPanic();
        return;
    }
    const bool tenth = hf_tick_.advance();
    if (tenth)
    {
        if (this->runtime_luna_) { this->runtime_luna_->__inc_ms(); }
        this->last_timer_irq_cycle_.store(start, std::memory_order_release);
    }
    if (pit_stats.count != 0U)
    {
        const uint32_t gap = start - pit_previous;
        if (gap > pit_stats.maximum_gap_cycles) { pit_stats.maximum_gap_cycles = gap; }
        if (gap > this->runtime_frequency_hz_ / 1000000U * 150U) { ++pit_stats.gaps; }
    }
    pit_previous = start;
    ++pit_stats.count;
    if (hf_actions_enabled_.load(std::memory_order_acquire) && runtime_luna_ &&
        runtime_luna_->operatingProgram() == ecOperatingProgram::main_loop) {
        const uint32_t before = runtimeCounter();
        hf_tick_.runActions();
        if (runtime_timing_ready_ && runtimeCounter() - before > runtime_frequency_hz_ / LUNA_TIMER_IRQ_HZ / 4U) {
            hf_actions_enabled_.store(false, std::memory_order_release);
            irq_timer_error_.store(-ETIME, std::memory_order_release);
        }
    }
    nsCommunicationBuffer::cUART::pollRuntime();
    if (tenth) { k_sem_give(&this->timer_1khz_sem); }
    const uint32_t elapsed = DWT->CYCCNT - start;
    if (elapsed > pit_stats.maximum_cycles) { pit_stats.maximum_cycles = elapsed; }
    if (elapsed >= this->runtime_frequency_hz_ / 10000U) { ++pit_stats.overruns; }
    if (tenth && elapsed > pit_stats.maximum_tenth_cycles) { pit_stats.maximum_tenth_cycles = elapsed; }
    return;
#endif
	if (binaryPanicActive()) { return; }
	const bool system_tick = hf_tick_.advance();
	/* This is the only writer of the authoritative LunaOS clock. */
	if (system_tick && this->runtime_luna_ != nullptr)
	{
		this->runtime_luna_->__inc_ms();
	}
		if (system_tick && this->runtime_timing_ready_)
	{
		this->last_timer_irq_cycle_.store(
			static_cast<uint32_t>(timing_counter_get()),
			std::memory_order_release);
	}
	if (hf_actions_enabled_.load(std::memory_order_acquire) && runtime_luna_ &&
        runtime_luna_->operatingProgram() == ecOperatingProgram::main_loop) {
        const uint32_t before = runtimeCounter();
        hf_tick_.runActions();
        if (runtime_timing_ready_ && runtimeCounter() - before > runtime_frequency_hz_ / LUNA_TIMER_IRQ_HZ / 4U) {
            hf_actions_enabled_.store(false, std::memory_order_release);
            irq_timer_error_.store(-ETIME, std::memory_order_release);
        }
    }
	switch (timer_mode)
	{
		case ecTimerMode::DYNAMIC_TOP:
			{
				this->next_tick += this->ticks_per_irq_;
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
		     * Hardware runs at the configured HF period.
		     * Kein erneutes counter_set_top_value().
		     */
		    break;
		default:
			this->irq_timer_error_.store(-1, std::memory_order_release);
			break;
	}//switch
	
	if (system_tick) { k_sem_give(&this->timer_1khz_sem); }
}

void nsLunaPLC::cScheduleManager::logFatalRuntimeDiagnostics() const noexcept
{
	const uint32_t cycles_per_us = this->runtime_cycles_per_us_;
	if (!this->runtime_timing_ready_ || cycles_per_us == 0U)
	{
		LOG_ERR("RT diagnostics unavailable: no fast runtime counter");
		return;
	}

	const auto snapshot = this->runtimeSnapshot();
	const auto active_id = static_cast<ecSchedulerTaskId>(
		this->active_task_id_.load(std::memory_order_acquire));
	if (active_id != ecSchedulerTaskId::invalid)
	{
		const uint32_t active_cycles = this->runtimeCounter() -
			this->active_start_cycle_.load(std::memory_order_relaxed);
		LOG_ERR("RT active task=0x%04x(%s) cb=%u duration>=%u us",
			static_cast<unsigned int>(active_id),
			schedulerTaskName(active_id),
			this->active_callback_id_.load(std::memory_order_relaxed),
			active_cycles / cycles_per_us);
	}

	LOG_ERR("RT ticks missed=%u snapshot=%s CPU0=%u.%u%%/%u.%u%% Luna=%u.%u%%/%u.%u%%",
		this->missed_tick_count_, snapshot.valid ? "valid" : "pending",
		snapshot.cpu_average_permille / 10U,
		snapshot.cpu_average_permille % 10U,
		snapshot.cpu_peak_permille / 10U,
		snapshot.cpu_peak_permille % 10U,
		snapshot.scheduler_average_permille / 10U,
		snapshot.scheduler_average_permille % 10U,
		snapshot.scheduler_peak_permille / 10U,
		snapshot.scheduler_peak_permille % 10U);
	if (snapshot.valid)
	{
		LOG_ERR("RT jitter_max=%u us wake_max=%u us top=%u",
			snapshot.tick_jitter_max_cycles / cycles_per_us,
			snapshot.scheduler_wake_max_cycles / cycles_per_us,
			static_cast<unsigned int>(snapshot.top_count));
		for (std::size_t index = 0U; index < snapshot.top_count; ++index)
		{
			const auto& task = snapshot.top[index];
			LOG_ERR("RT top[%u] task=0x%04x(%s) cb=%u q=%s avg=%u us max=%u us total=%u us calls=%u over=%u/%u",
				static_cast<unsigned int>(index),
				static_cast<unsigned int>(task.task_id),
				schedulerTaskName(task.task_id), task.callback_id,
				queueName(task.queue), task.average_cycles / cycles_per_us,
				task.maximum_cycles / cycles_per_us,
				task.total_cycles / cycles_per_us,
				task.invocation_count, task.budget_overrun_count,
				task.lifetime_budget_overrun_count);
			for (uint8_t history = 0U; history < task.history_count; ++history)
			{
				const auto& window = task.history[history];
				LOG_ERR("RT top[%u] hist[-%u] avg=%u us max=%u us calls=%u over=%u",
					static_cast<unsigned int>(index),
					static_cast<unsigned int>(task.history_count - history - 1U),
					window.invocation_count == 0U ? 0U :
						(window.total_cycles / window.invocation_count) / cycles_per_us,
					window.maximum_cycles / cycles_per_us,
					window.invocation_count, window.budget_overrun_count);
			}
		}
	}

	const uint32_t published_trace =
		this->execution_trace_sequence_.load(std::memory_order_acquire);
	const uint32_t available = published_trace < trace_capacity
		? published_trace : static_cast<uint32_t>(trace_capacity);
	const uint32_t failed_cycle = available == 0U ? 0U :
		this->execution_trace_[(published_trace - 1U) % trace_capacity].main_cycle;
	uint32_t report_count = 0U;
	for (uint32_t offset = available; offset > 0U; --offset)
	{
		const auto& trace =
			this->execution_trace_[(published_trace - offset) % trace_capacity];
		if (trace.main_cycle == failed_cycle)
		{
			++report_count;
		}
	}
	LOG_ERR("RT failed main cycle=%u completed entries=%u",
		failed_cycle, report_count);
	for (uint32_t offset = available; offset > 0U; --offset)
	{
		const uint32_t sequence = published_trace - offset;
		const auto& trace = this->execution_trace_[sequence % trace_capacity];
		if (trace.main_cycle != failed_cycle)
		{
			continue;
		}
		LOG_ERR("RT trace cycle=%u t=%u step=%u task=0x%04x(%s) cb=%u q=%s duration=%u us",
			trace.main_cycle,
			trace.timestamp_ms, static_cast<unsigned int>(trace.main_step),
			static_cast<unsigned int>(trace.task_id),
			schedulerTaskName(trace.task_id), trace.callback_id,
			queueName(trace.queue), trace.duration_cycles / cycles_per_us);
	}
}

void nsLunaPLC::logSchedulerFatalDiagnostics() noexcept
{
	if (runtime_scheduler != nullptr)
	{
		runtime_scheduler->logFatalRuntimeDiagnostics();
	}
}

nsLunaPLC::sPitDiagnostics nsLunaPLC::pitDiagnostics() noexcept
{
    const auto key = irq_lock();
    const auto snapshot = pit_stats;
    irq_unlock(key);
    return snapshot;
}
bool nsLunaPLC::pitReady() noexcept { return pit_ready; }
