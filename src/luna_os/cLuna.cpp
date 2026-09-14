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
#include <zephyr/drivers/watchdog.h>
#include <zephyr/sys/printk.h>
#include <zephyr/toolchain.h>
#include <zephyr/sys/__assert.h>
#include <cmsis_core.h>

//#include "core/cTimer1kHz.hpp"
#include "cLuna.hpp" 
#include "cLunaFatal.hpp"
//#include "luna_os/core/USBService.hpp"

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(LunaPLC, LOG_LEVEL_DBG); 

//extern void LunaPCL_board_setup();
//extern void LunaPCL_board_system_loop(uint32_t ms);

namespace nsLunaPLC
{
	cLuna *sgLuna = nullptr;	
}

namespace
{
#if defined(CONFIG_TRACING_ISR)
constexpr std::size_t cortex_exception_count = CONFIG_NUM_IRQS + 16U;

struct sInterruptCounters
{
	std::atomic<uint32_t> start_cycles{0U};
	std::atomic<uint32_t> interval_count{0U};
	std::atomic<uint32_t> interval_total{0U};
	std::atomic<uint32_t> interval_maximum{0U};
	std::atomic<uint32_t> lifetime_count{0U};
	std::atomic<uint32_t> lifetime_total{0U};
	std::atomic<uint32_t> lifetime_maximum{0U};
};

std::array<sInterruptCounters, cortex_exception_count> interrupt_counters{};
std::atomic<bool> interrupt_diagnostics_enabled{false};
std::atomic<uint32_t> interrupt_counter_frequency_hz{0U};

void updateMaximum(std::atomic<uint32_t>& destination, uint32_t candidate) noexcept
{
	uint32_t current = destination.load(std::memory_order_relaxed);
	while (candidate > current &&
	       !destination.compare_exchange_weak(
		       current, candidate,
		       std::memory_order_relaxed, std::memory_order_relaxed))
	{}
}

uint32_t cyclesToMicroseconds(uint32_t cycles, uint32_t frequency_hz) noexcept
{
	return frequency_hz == 0U ? 0U : static_cast<uint32_t>(
		(static_cast<uint64_t>(cycles) * 1000000U + frequency_hz - 1U) /
		frequency_hz);
}
#endif
}

nsLunaPLC::cLuna::cLuna() noexcept
		: cvCycleCallback(ecSchedulerTaskId::luna_system),
		  monitor_services_(monitor_manager_, *this),
		  monitor_task_(monitor_manager_,
			  [](void* context) noexcept -> uint64_t {
				  return static_cast<cLuna*>(context)->ms();
			  }, this)
{}

uint64_t nsLunaPLC::cLuna::ms() const
{
	/* Cortex-M cannot read a 64-bit value atomically.  The timer ISR uses the
	 * same tiny interrupt critical section for the sole write. */
	const unsigned int key = irq_lock();
	const uint64_t value = this->_ms;
	irq_unlock(key);
	return value;
}

void nsLunaPLC::cLuna::__inc_ms()
{
	const unsigned int key = irq_lock();
	++this->_ms;
	irq_unlock(key);
}

bool nsLunaPLC::cLuna::configureMonitor(
	nsCommunicationBuffer::vUARTByteChannel& channel,
	const nsMonitor::sLunaMonitorConfig& config,
	const nsMonitor::sLunaMonitorSystemSetup& setup) noexcept
{
	if (monitor_task_registered_ || !monitor_manager_.configure(channel, config) ||
	    !monitor_services_.setup(setup))
	{ return false; }
	if (scheduleManager.createEntry(
			ecTaskQueue::fast_run, &monitor_task_, 5U, 1U, 250U) == nullptr)
	{ return false; }
    // Qualified single-frame budgets for the dual-interface MCXA156 target.
    // Health's larger frame measured ~700 us including interrupt interference.
    constexpr uint32_t core_budget = IS_ENABLED(CONFIG_LUNA_USB_SERVICE) ? 400U : 300U;
    constexpr uint32_t health_budget = IS_ENABLED(CONFIG_LUNA_USB_SERVICE) ? 800U : 500U;
	if (scheduleManager.createEntry(ecTaskQueue::processing, &monitor_services_, 1U,
			nsMonitor::cLunaMonitorSystemServices::core_callback, core_budget) == nullptr ||
	    scheduleManager.createEntry(ecTaskQueue::processing, &monitor_services_, 2U,
			nsMonitor::cLunaMonitorSystemServices::health_callback, health_budget) == nullptr ||
	    scheduleManager.createEntry(ecTaskQueue::processing, &monitor_services_, 3U,
			nsMonitor::cLunaMonitorSystemServices::runtime_callback, 500U) == nullptr)
	{ return false; }
	monitor_task_registered_ = true;
	return true;
}

bool nsLunaPLC::cLuna::configureMonitorPeer(
    nsCommunicationBuffer::vUARTByteChannel& channel,
    const nsMonitor::sLunaMonitorSystemSetup& setup) noexcept
{
    if (!monitor_services_.setupPeer(channel, setup)) { return false; }
    // A second heartbeat is a separate indivisible scheduler work item.
    return scheduleManager.createEntry(ecTaskQueue::processing, &monitor_services_, 4U,
        nsMonitor::cLunaMonitorSystemServices::peer_core_callback, 400U) != nullptr;
}

void nsLunaPLC::cLuna::enableInterruptDiagnostics(
	uint32_t counter_frequency_hz) noexcept
{
#if defined(CONFIG_TRACING_ISR)
	if (counter_frequency_hz == 0U) { return; }
	interrupt_counter_frequency_hz.store(
		counter_frequency_hz, std::memory_order_release);
	interrupt_diagnostics_enabled.store(true, std::memory_order_release);
#else
	ARG_UNUSED(counter_frequency_hz);
#endif
}

void nsLunaPLC::cLuna::interruptEnter(uint16_t vector) noexcept
{
#if defined(CONFIG_TRACING_ISR)
	if (!interrupt_diagnostics_enabled.load(std::memory_order_relaxed) ||
	    vector == 0U || vector >= cortex_exception_count)
	{
		return;
	}
	auto& counters = interrupt_counters[vector];
	counters.start_cycles.store(DWT->CYCCNT, std::memory_order_relaxed);
	counters.interval_count.fetch_add(1U, std::memory_order_relaxed);
	counters.lifetime_count.fetch_add(1U, std::memory_order_relaxed);
#else
	ARG_UNUSED(vector);
#endif
}

void nsLunaPLC::cLuna::interruptExit(uint16_t vector) noexcept
{
#if defined(CONFIG_TRACING_ISR)
	if (!interrupt_diagnostics_enabled.load(std::memory_order_relaxed) ||
	    vector == 0U || vector >= cortex_exception_count)
	{
		return;
	}
	auto& counters = interrupt_counters[vector];
	const uint32_t elapsed = DWT->CYCCNT -
		counters.start_cycles.load(std::memory_order_relaxed);
	counters.interval_total.fetch_add(elapsed, std::memory_order_relaxed);
	counters.lifetime_total.fetch_add(elapsed, std::memory_order_relaxed);
	updateMaximum(counters.interval_maximum, elapsed);
	updateMaximum(counters.lifetime_maximum, elapsed);
#else
	ARG_UNUSED(vector);
#endif
}

nsLunaPLC::sLunaInterruptDiagnostics
nsLunaPLC::cLuna::interruptDiagnostics() noexcept
{
	sLunaInterruptDiagnostics snapshot{};
	interruptDiagnostics(snapshot);
	return snapshot;
}

void nsLunaPLC::cLuna::interruptDiagnostics(sLunaInterruptDiagnostics& snapshot) noexcept
{
	snapshot.counter_frequency_hz = 0U;
	snapshot.active_vector = 0U;
	snapshot.entry_count = 0U;
	snapshot.overflow = false;
#if defined(CONFIG_TRACING_ISR)
	snapshot.counter_frequency_hz = interrupt_counter_frequency_hz.load(
		std::memory_order_acquire);
	snapshot.active_vector = static_cast<uint16_t>(__get_IPSR());
	for (std::size_t vector = 1U; vector < cortex_exception_count; ++vector)
	{
		const auto& counters = interrupt_counters[vector];
		const uint32_t count = counters.lifetime_count.load(std::memory_order_relaxed);
		const uint32_t maximum = counters.lifetime_maximum.load(std::memory_order_relaxed);
		const uint32_t total = counters.lifetime_total.load(std::memory_order_relaxed);
		if (count == 0U) { continue; }
		if (snapshot.entry_count >= snapshot.entries.size())
		{
			snapshot.overflow = true;
			continue;
		}
		snapshot.entries[snapshot.entry_count++] = {
			static_cast<uint16_t>(vector), count, total, maximum};
	}
#endif
}

void nsLunaPLC::cLuna::logInterruptFatalDiagnostics() noexcept
{
#if defined(CONFIG_TRACING_ISR)
	const uint32_t frequency = interrupt_counter_frequency_hz.load(
		std::memory_order_acquire);
	LOG_ERR("IRQ active vector=%u external=%d", __get_IPSR(),
		static_cast<int32_t>(__get_IPSR()) - 16);
	for (std::size_t vector = 1U; vector < cortex_exception_count; ++vector)
	{
		const auto& counters = interrupt_counters[vector];
		const uint32_t count = counters.lifetime_count.load(std::memory_order_relaxed);
		if (count == 0U) { continue; }
		LOG_ERR("IRQ vector=%u external=%d life=%u/%u us interval=%u/%u us max=%u us",
			static_cast<uint32_t>(vector), static_cast<int32_t>(vector) - 16,
			count,
			cyclesToMicroseconds(
				counters.lifetime_total.load(std::memory_order_relaxed), frequency),
			counters.interval_count.load(std::memory_order_relaxed),
			cyclesToMicroseconds(
				counters.interval_total.load(std::memory_order_relaxed), frequency),
			cyclesToMicroseconds(
				counters.lifetime_maximum.load(std::memory_order_relaxed), frequency));
	}
#endif
}

#if defined(CONFIG_TRACING_ISR)
extern "C" void sys_trace_isr_enter(void)
{
	nsLunaPLC::cLuna::interruptEnter(static_cast<uint16_t>(__get_IPSR()));
}

extern "C" void sys_trace_isr_exit(void)
{
	nsLunaPLC::cLuna::interruptExit(static_cast<uint16_t>(__get_IPSR()));
}
#endif

 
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

	if (this->network_container_.configure(nsDeSAB::config::network_capacity, this) !=
	    nsDeSAB::ecLunaNetResult::ok ||
	    this->luna_namespace_.appendPath("/net", this->network_container_) !=
	    ecLunaNamespaceResult::ok)
	{
		this->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
		    "DeSAB network container setup failed", 0, 0);
	}
	
	////////////////////////////////////////////////////	
	// Constom Board Setup 
	LOG_INF("Starte Boardsetup");
	this->board_setup();

	/* No global topology mutation is permitted once SPS runtime begins. */
	this->sealSetupInfrastructure();

}


void nsLunaPLC::cLuna::sealSetupInfrastructure() noexcept
{
	if (monitor_manager_.configured() && !monitor_manager_.seal())
	{
		this->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
		    "Luna Monitor service registry sealing failed", 0, 0);
	}
	if (monitor_manager_.sealed()) { LOG_INF("Luna Monitor registry sealed"); }
	if (this->network_container_.seal() != nsDeSAB::ecLunaNetResult::ok)
	{
		this->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
		    "DeSAB network setup incomplete", 0, 0);
	}
	this->device_registry_.seal();
	(void)this->luna_namespace_.seal();
	if (!this->scheduleManager.seal())
	{
		this->handleSystemMessage(ecSystemMessageCode::scheduler_invalid_state_fatal,
		    "Scheduler setup sealing failed", 0, 0);
	}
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

	//LunaOS_board_system_loop(this->ms);
}//*/

void nsLunaPLC::cLuna::__watchdog_reset()
{
    if (!mcu().feedWatchdog(this->ms()))
    {
        this->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
            "Hardware watchdog feed failed", 0, 0);
    }
}

bool nsLunaPLC::cLuna::configureWatchdog(
    uint32_t timeout_ms) noexcept
{
    return mcu().configureWatchdog(timeout_ms);
}

void nsLunaPLC::cLuna::onTaskManagerCycle(
    nsLunaPLC::ecTaskQueue task_queue,
    uint32_t callback_id
)
{
    switch (task_queue)
    {
        case nsLunaPLC::ecTaskQueue::fast_run:
			if (const uint32_t fatal = this->irq_fatal_code_.exchange(0U,
			        std::memory_order_acq_rel); fatal != 0U)
			{
				this->handleSystemMessage(
				    static_cast<ecSystemMessageCode>(fatal),
				    "IRQ-latched fatal communication invariant",
				    static_cast<int>(this->irq_fatal_detail_.load(std::memory_order_relaxed)), 0);
			}
			this->network_container_.process1kHz(static_cast<uint32_t>(this->_ms));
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
            if (operatingProgram() == ecOperatingProgram::shutdown) {
                operating_program_.reportResult(Shutdown());
            } else if (operatingProgram() == ecOperatingProgram::emergency_stop) {
                operating_program_.reportResult(EmergencyStop());
            } else if (operatingProgram() == ecOperatingProgram::safe && !MaintainSafe()) {
                this->handleSystemMessage(ecSystemMessageCode::scheduler_invalid_state_fatal,
                    "SAFE maintenance failed", 0, 0);
            }
            if (operating_program_.failed()) {
                this->handleSystemMessage(ecSystemMessageCode::scheduler_invalid_state_fatal,
                    "Controlled stop failed", static_cast<int>(operatingProgram()), 0);
            }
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
	
	LOG_INF("Starte LunaOS");
	this->setup();
	if (this->network_container_.enterOnline() != nsDeSAB::ecLunaNetResult::ok)
	{
		this->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
		    "DeSAB network failed to enter ONLINE", 0, 0);
	}

	LOG_INF("Starte Abgeschlosse. SPS loop Startet.");
	
	//Übergebe die Macht an den Scheduler
	this->scheduleManager.schedulerLoop(this);
}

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


void nsLunaPLC::cLuna::handleSystemMessage(
    nsLunaPLC::ecSystemMessageCode message_code,
    const char* system_message,
    int param1,
    int param2
)
{
	const uint32_t raw_code =
		static_cast<uint32_t>(message_code);
	this->last_system_message_code_.store(raw_code, std::memory_order_release);

    const nsLunaPLC::ecSystemMessageClass message_class =
        this->getSystemMessageClass(raw_code);

#if defined(LUNA_E31B_PIT_UART)
    if (message_class == ecSystemMessageClass::fatal_software_oops ||
        message_class == ecSystemMessageClass::fatal_hardware_panic ||
        message_class == ecSystemMessageClass::reserved)
    {
        recordFatalSystemMessage(raw_code, param1, param2, this->ms());
        recordFatalLocation(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(__builtin_return_address(0))));
        enterBinaryPanic(K_ERR_KERNEL_PANIC);
    }
#endif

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
	/*
	 * Deferred Zephyr logging copies the scalar arguments into its bounded
	 * packet. All Luna message strings are static literals and therefore remain
	 * valid until the log thread formats them. No UART polling or float
	 * conversion occurs in the 1 kHz caller anymore.
	 */
	 switch (message_class)
	 {
	     case ecSystemMessageClass::info:
	     case ecSystemMessageClass::note:
	         LOG_INF("LunaOS %s t=%llu ms code=0x%08x: %s p1=%d p2=%d",
	             this->getSystemMessageClassText(message_class), this->_ms,
	             raw_code, message_text, param1, param2); break;
	     case ecSystemMessageClass::warning:
	         LOG_WRN("LunaOS %s t=%llu ms code=0x%08x: %s p1=%d p2=%d",
	             this->getSystemMessageClassText(message_class), this->_ms,
	             raw_code, message_text, param1, param2); break;
	     default:
	         LOG_ERR("LunaOS %s t=%llu ms code=0x%08x: %s p1=%d p2=%d",
	             this->getSystemMessageClassText(message_class), this->_ms,
	             raw_code, message_text, param1, param2); break;
	 }

	 if (message_class == ecSystemMessageClass::fatal_software_oops ||
	     message_class == ecSystemMessageClass::fatal_hardware_panic ||
	     message_class == ecSystemMessageClass::reserved)
	 { recordFatalSystemMessage(raw_code, param1, param2, this->_ms); }
	 
	 this->handleSystemMessageAction(message_code);
}


void nsLunaPLC::cLuna::reportDeSABError(
    nsDeSAB::ecDeSABSeverity severity,
    nsDeSAB::ecDeSABError error,
    uint32_t detail) noexcept
{
    ecSystemMessageCode code = ecSystemMessageCode::desab_transport_frame_error_warning;
    switch (error)
    {
        case nsDeSAB::ecDeSABError::received_nack:
            code = ecSystemMessageCode::desab_received_nack_warning; break;
        case nsDeSAB::ecDeSABError::delivery_failed:
            code = ecSystemMessageCode::desab_delivery_failed_error; break;
        case nsDeSAB::ecDeSABError::control_tx_exhausted:
            code = ecSystemMessageCode::desab_control_tx_exhausted_warning; break;
        case nsDeSAB::ecDeSABError::tx_pool_exhausted:
            code = ecSystemMessageCode::desab_tx_pool_exhausted_warning; break;
        case nsDeSAB::ecDeSABError::service_overflow:
            code = ecSystemMessageCode::desab_service_overflow_warning; break;
        case nsDeSAB::ecDeSABError::profile_unsupported:
            code = ecSystemMessageCode::desab_profile_unsupported_error; break;
        case nsDeSAB::ecDeSABError::hop_limit:
            code = ecSystemMessageCode::desab_hop_limit_error; break;
        case nsDeSAB::ecDeSABError::malformed_control:
            code = ecSystemMessageCode::desab_malformed_control_error; break;
        case nsDeSAB::ecDeSABError::unexpected_response:
            code = ecSystemMessageCode::desab_unexpected_response_warning; break;
        case nsDeSAB::ecDeSABError::route_submission:
            code = ecSystemMessageCode::desab_route_submission_error; break;
        case nsDeSAB::ecDeSABError::ingress_route_mismatch:
            code = ecSystemMessageCode::desab_ingress_route_mismatch_warning; break;
        case nsDeSAB::ecDeSABError::oversize_frame:
            code = ecSystemMessageCode::desab_oversize_frame_warning; break;
        case nsDeSAB::ecDeSABError::uart_line_error:
            code = ecSystemMessageCode::desab_uart_line_error_warning; break;
        case nsDeSAB::ecDeSABError::uart_rx_overrun:
            code = ecSystemMessageCode::desab_uart_rx_overrun_fatal; break;
        case nsDeSAB::ecDeSABError::transport_rx_overflow:
            code = ecSystemMessageCode::desab_transport_rx_overflow_fatal; break;
        case nsDeSAB::ecDeSABError::transport_frame_error:
            code = ecSystemMessageCode::desab_transport_frame_error_warning; break;
    }
    (void)severity;
    this->handleSystemMessage(code, "DeSAB communication event",
                              static_cast<int>(error), static_cast<int>(detail));
}

void nsLunaPLC::cLuna::latchUartRxOverrunFromIrq(uint16_t hardware_instance) noexcept
{
    this->irq_fatal_detail_.store(hardware_instance, std::memory_order_relaxed);
    this->irq_fatal_code_.store(
        static_cast<uint32_t>(ecSystemMessageCode::desab_uart_rx_overrun_fatal),
        std::memory_order_release);
}
