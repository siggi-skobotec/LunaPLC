/*
 * cLunaSystemMassageCodes.hpp
 *
 *  Created on: 21.06.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CLUNASYSTEMMASSAGECODES_HPP_
#define LUNA_OS_CLUNASYSTEMMASSAGECODES_HPP_

#include <cstdint>

namespace nsLunaPLC
{
	static constexpr uint32_t system_message_class_mask = 0x0000000Fu;
	static constexpr uint32_t system_message_base_mask  = 0xFFFFFFF0u;
	
	/**
	 * System message class encoded in the lower 4 bits of a system message code.
	 *
	 * The message class defines the severity of the event and, for fatal events,
	 * the expected fatal handling path.
	 *
	 * Encoding:
	 *
	 *   0x...0 = Info
	 *   0x...1 = Note
	 *   0x...2 = Warning
	 *   0x...3 = Error
	 *   0x...4 = Fatal Software / Oops
	 *   0x...5 = Fatal Hardware / Panic
	 *
	 * Values 0x6 to 0xF are reserved for future use.
	 */
	enum class ecSystemMessageClass : uint8_t
	{
	    /**
	     * Informational event.
	     *
	     * No immediate action is required. This class is intended for diagnostic
	     * information, status changes or events that may be useful for later
	     * analysis.
	     */
	    info = 0x0u,

	    /**
	     * Diagnostic note.
	     *
	     * The event is more relevant than pure information, but still does not
	     * require an immediate reaction. It may be counted, logged or displayed in
	     * service diagnostics.
	     */
	    note = 0x1u,

	    /**
	     * Warning condition.
	     *
	     * The system detected a degraded or unusual condition, but normal operation
	     * can continue. The condition should be indicated and recorded.
	     */
	    warning = 0x2u,

	    /**
	     * Error condition.
	     *
	     * A serious condition occurred. The system attempts to continue operation,
	     * possibly in a degraded mode, but the error must be reported to the
	     * supervising system or operator.
	     */
	    error = 0x3u,

	    /**
	     * Fatal software condition.
	     *
	     * The LunaRTOS or SPS software state is no longer considered valid, but the
	     * underlying hardware platform is assumed to be functional.
	     *
	     * The system should store a fatal record and hand over to Zephyr's software
	     * fatal path, typically by calling k_oops().
	     */
	    fatal_software_oops = 0x4u,

	    /**
	     * Fatal hardware or platform condition.
	     *
	     * The basic hardware, timer base, memory system, storage, HAL or kernel
	     * foundation may no longer be trustworthy.
	     *
	     * The system should perform best-effort logging and enter the hardware
	     * panic policy, typically by calling k_panic() or by entering a defined
	     * halt state.
	     */
	    fatal_hardware_panic = 0x5u,

	    /**
	     * Reserved class.
	     *
	     * Values 0x6 to 0xF are currently undefined and must not be used for normal
	     * system messages. If such a class is encountered, it should be treated
	     * conservatively.
	     */
	    reserved = 0xFu
	};
	
		
	/**
	 * LunaRTOS system message codes.
	 *
	 * A system message code is a 32-bit diagnostic code used for information,
	 * notes, warnings, errors and fatal errors.
	 *
	 * The lower 4 bits encode the message severity:
	 *
	 *   0x...0 = Info
	 *   0x...1 = Note
	 *   0x...2 = Warning
	 *   0x...3 = Error
	 *   0x...4 = Fatal
	 *
	 * Only meaningful combinations are listed as enum values. Code and severity
	 * are intentionally not combined dynamically, because not every event is valid
	 * at every severity level.
	 *
	 * Existing numeric values must not be changed after release. New messages shall
	 * be added with new codes.
	 */
	 	
	enum class ecSystemMessageCode : uint32_t
	{
	    none = 0x00000000u,

	    /*
	     * Severity encoding:
	     *
	     * 0x...0 = Info
	     * 0x...1 = Note
	     * 0x...2 = Warning
	     * 0x...3 = Error
	     * 0x...4 = Fatal
	     *
	     * Not every message exists in every severity. Only meaningful combinations
	     * shall be listed here.
	     */

	    /*
	     * 0x00001000 .. 0x00001FFF
	     * LunaRTOS scheduler and realtime supervision.
	     */

	    realtime_cycle_tight_info = 0x00001000u,
	    // The current SPS cycle was completed, but with very little timing margin.

	    realtime_cycle_overrun_note = 0x00001011u,
	    // The current SPS cycle exceeded its preferred timing window, but the
	    // scheduler was able to compensate without losing a full cycle.

	    realtime_cycle_overrun_warning = 0x00001012u,
	    // The SPS cycle timing was exceeded repeatedly. The system is still able
	    // to continue, but realtime margin is degraded.

	    realtime_cycle_buffer_exhausted_error = 0x00001023u,
	    // The SPS cycle overran so badly that the timing buffer was exhausted.
	    // The system continues operation, but must report the condition to the
	    // supervising controller.

	    realtime_cycle_lost_fatal = 0x00001034u,
	    // Active Main work remained incomplete across five consecutive complete
	    // 10 ms Main-frame deadlines. Separate extensions are not accumulated.

	    scheduler_invalid_main_phase_fatal = 0x00001044u,
	    // The scheduler entered an invalid main-cycle phase. FastRun or another
	    // non-main-cycle state appeared in the cooperative main cycle.

	    scheduler_missed_1khz_tick_fatal = 0x00001054u,
	    // Retained compatibility code for a scheduler timing FATAL. Missed or
	    // collapsed FastRun ticks alone are diagnostic; this code is valid only
	    // after the continuous five-frame Main-stall policy classifies RED.

		scheduler_invalid_state_fatal = 0x00001064u,
		// The scheduler detected an invalid internal state.
		// This indicates a corrupted scheduler control flow, an illegal state
		// transition or inconsistent scheduler data. Deterministic cyclic execution can
		// no longer be guaranteed.		

		scheduler_not_initliced_fatal = 0x00001074u,
		//
		//
		
		/*
	     * 0x00002000 .. 0x00002FFF
	     * LunaRTOS 1 kHz scheduler timer.
	     */

	    timer_1khz_device_not_ready_fatal = 0x00002004u,
	    // The Zephyr timer device used for the LunaRTOS scheduler tick was not
	    // ready during scheduler setup.

	    timer_1khz_invalid_frequency_fatal = 0x00002014u,
	    // The scheduler timer reported an invalid frequency.

	    timer_1khz_frequency_too_low_fatal = 0x00002024u,
	    // The scheduler timer frequency is too low to generate a 1 kHz tick.

	    timer_1khz_set_top_failed_fatal = 0x00002034u,
	    // Zephyr counter_set_top_value() failed while configuring the scheduler
	    // timer.

	    timer_1khz_start_failed_fatal = 0x00002044u,
	    // Zephyr counter_start() failed while starting the scheduler timer.

	    timer_1khz_frequency_fraction_warning = 0x00002052u,
	    // The timer frequency is not cleanly divisible by 1000. The scheduler can
	    // start, but the generated 1 ms tick may have a small systematic error.

		timer_1khz_not_implementet_yet_fatal = 0x00002064u,
		//
		//

	    /*
	     * 0x00003000 .. 0x00003FFF
	     * Memory management.
	     */

	    memory_out_of_memory_fatal = 0x00003004u,
	    // A required memory allocation failed during setup or system operation.

	    memory_arena_overflow_fatal = 0x00003014u,
	    // A Luna memory arena could not satisfy an allocation request.

	    memory_alignment_error_fatal = 0x00003024u,
	    // The memory manager detected an invalid alignment request or produced an
	    // invalid aligned address.

	    /*
	     * 0x00004000 .. 0x00004FFF
	     * Task registration and callback system.
	     */

	    task_null_callback_fatal = 0x00004004u,
	    // A task entry was created or executed with a null callback pointer.

	    task_invalid_priority_note = 0x00004011u,
	    // A task priority outside the normal range was requested and clamped to
	    // the lowest valid priority.

	    task_runtime_overrun_warning = 0x00004022u,
	    // A task exceeded its expected runtime limit. The system can continue, but
	    // timing diagnostics should be inspected.

	    task_runtime_overrun_error = 0x00004023u,
	    // A task exceeded its runtime limit severely enough to endanger cyclic
	    // timing. The system continues, but reports the condition.

	    /*
	     * 0x00005000 .. 0x00005FFF
	     * Realtime clock and time synchronization.
	     */

	    short_realtime_clock_drift_corrected_info = 0x00005000u,
	    // A realtime clock drift below the configured small-drift threshold was
	    // corrected.

	    long_realtime_clock_drift_corrected_note = 0x00005011u,
	    // A realtime clock drift above the small-drift threshold was corrected.
	    // The system continues normally, but the event is relevant for diagnostics.

	    realtime_clock_jump_warning = 0x00005022u,
	    // A significant realtime clock jump was detected. Timestamped data around
	    // this event may need special handling.

		realtime_clock_invalid_error = 0x00005033u,
        realtime_clock_battery_warning = 0x00005042u,
        // Battery absent/depleted, low, weak under load, or test/persistence error.

		/* 0x00006000 .. 0x00006FFF: DeSAB/network/transport. */
		desab_received_nack_warning = 0x00006002u,
		desab_delivery_failed_error = 0x00006013u,
		desab_control_tx_exhausted_warning = 0x00006022u,
		desab_tx_pool_exhausted_warning = 0x00006032u,
		desab_service_overflow_warning = 0x00006042u,
		desab_profile_unsupported_error = 0x00006053u,
		desab_hop_limit_error = 0x00006063u,
		desab_malformed_control_error = 0x00006073u,
		desab_unexpected_response_warning = 0x00006082u,
		desab_route_submission_error = 0x00006093u,
		desab_ingress_route_mismatch_warning = 0x000060A2u,
		desab_oversize_frame_warning = 0x000060B2u,
		desab_uart_line_error_warning = 0x000060C2u,
		desab_uart_rx_overrun_fatal = 0x000060D5u,
		desab_transport_rx_overflow_fatal = 0x000060E4u,
		desab_transport_frame_error_warning = 0x000060F2u,
		desab_setup_fatal = 0x00006104u,
		desab_unknown_peer_info = 0x00006110u,
		// Reserved for explicit operator reporting; current receive admission uses
		// the authoritative unknown_source counter without per-frame log output.
	    // The realtime clock value was invalid. The system continues using its
	    // monotonic uptime source, but absolute timestamps are unreliable.

		/* 0x00007000 .. 0x00007FFF: required board/runtime devices. */
		device_required_setup_fatal = 0x00007004u,
		// A mandatory device could not be configured during the bounded setup phase.
		neopixel_current_budget_error = 0x00007013u,
		neopixel_transfer_error = 0x00007023u,


		/***************/
		/* SPS -Module */
		/***************/
		
		// ADC
		luna_sps_input_adc_adc_channel_not_ready 	 = 0x01001005u,
		luna_sps_input_adc_adc_channel_setup_faild	 = 0x01001015u,
		luna_sps_input_adc_adc_timer_overrun		 = 0x01001022u,

		// I2C TMP117
		luna_sps_input_i2ctmp117_i2c_not_ready 		 = 0x01002005u,
		luna_sps_input_i2ctmp117_tmp117_failed 		 = 0x01002005u,
		
		
		/*
	     * 0xA0000000 .. 0xDFFFFFFF
	     * User-defined messages.
	     *
	     * Meanings must be documented by the application or module manual.
	     */
		 

	    user_defined_begin = 0xA0000000u,

	    /*
	     * 0xE0000000 .. 0xEFFFFFFF
	     * Reserved for internal Luna use only.
	     */

	    luna_internal_reserved_begin = 0xE0000000u,

	    /*
	     * 0xF0000000 .. 0xFFFFFFFF
	     * Reserved for customer-specific purposes only.
	     */

	    customer_reserved_begin = 0xF0000000u,
	};	
	
}


#endif /* LUNA_OS_CLUNASYSTEMMASSAGECODES_HPP_ */
