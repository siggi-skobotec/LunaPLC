/*
 * LunaPLC
 * --------------------------------------------------------------------------
 * Project:     LunaPLC 0.1.1
 * File:        cLuna.hpp
 * Iteration:   2
 * Created:     2026-05-19
 *
 * Description:
 *   Central LunaOS runtime owner and setup boundary for scheduler, global
 *   namespace and generic device registry infrastructure.
 *
 * Developed with AI-assisted software engineering tools.
 *
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 * --------------------------------------------------------------------------
 */

#ifndef LUNA_OS_CLUNA_HPP_
#define LUNA_OS_CLUNA_HPP_

#include "driver/mcu/shared/cSharedMemory.hpp"
#include <cstdint>
#include <atomic>
#include <array>
#include <utility>

//#include "core/cTimer1kHz.hpp"
#include "core/cTaskManager.hpp"
#include "core/cLunaNamespace/cLunaDeviceRegistry.hpp"
#include "core/cLunaNamespace/cLunaNamespace.hpp"
#include "core/DeSAB/cLunaNetContainer.hpp"
#include "driver/zephyr/cUart.hpp"
#include "monitor/cLunaMonitorServices.hpp"
#include "monitor/cLunaMonitorTask.hpp"
#include "cLunaSystemMassageCodes.hpp"
#include "driver/mcu/vLunaMcu.hpp"
#include "core/cOperatingProgram.hpp"
#include "rtc/cLunaRtc.hpp"

/**
 * @brief Synchronization semaphore for the LunaOS 1 kHz timer tick.
 *
 * This semaphore is defined in @c core/cTimer1kHz.cpp and used by the main loop
 * to block until the next 1 kHz timer event occurs.
 */
//extern struct k_sem luna_1khz_sem;

#include <zephyr/logging/log.h>


namespace nsLunaPLC
{
	/** One centrally measured hardware exception/interrupt source. */
	struct sLunaInterruptEntrySnapshot
	{
		/** Cortex-M exception number from IPSR (external IRQ number + 16). */
		uint16_t vector = 0U;
		uint32_t count = 0U;
		uint32_t total_cycles = 0U;
		uint32_t maximum_cycles = 0U;
	};

	/**
	 * Bounded interval snapshot of centrally traced interrupt activity.
	 *
		 * The snapshot is non-destructive and contains cumulative lifetime values,
		 * so multiple consumers cannot reset one another. No interrupt event
		 * allocates memory or formats text.
	 */
	struct sLunaInterruptDiagnostics
	{
		static constexpr std::size_t entry_capacity = 64U;
		uint32_t counter_frequency_hz = 0U;
		uint16_t active_vector = 0U;
		uint16_t entry_count = 0U;
		bool overflow = false;
		std::array<sLunaInterruptEntrySnapshot, entry_capacity> entries{};
	};
	
	class cLuna : public cvCycleCallback,
	              public nsDeSAB::vDeSABErrorSink,
	              public nsCommunicationBuffer::vUARTFatalLatch
	{
	private:
		//void 				main_1kHz_timer_loop();
		//cTimer_1kHz			timer_1khz;
	
		void 				setup();

		/**
		 * Freeze all central setup infrastructure before scheduler ownership is
		 * transferred. Registry sealing precedes Namespace sealing so no device
		 * can be created after its publication tree becomes immutable.
		 */
		void                sealSetupInfrastructure() noexcept;

		void 				main_waiting_loop();
		
		/**
		 * Authoritative LunaOS millisecond clock. The 1 kHz hardware-timer ISR is
		 * its sole writer and increments it before scheduler wakeup. The eventual
		 * 32-bit-target implementation must protect both this 64-bit write and
		 * ms()'s snapshot with the same short interrupt critical section.
		 */
			uint64_t			_ms = 0;

		/**
		 * Device objects must outlive Namespace leaves which borrow them. Member
		 * declaration order therefore places the Registry first: C++ destroys
		 * luna_namespace_, then the network container and its transports, and only
		 * afterwards the device_registry_ and its booked UART objects.
		 */
		cLunaDeviceRegistry       device_registry_;
		nsDeSAB::cLunaNetContainer network_container_;
			cLunaNamespace             luna_namespace_;
			nsMonitor::cLunaMonitorManager monitor_manager_{};
			nsMonitor::cLunaMonitorSystemServices monitor_services_;
			nsMonitor::cLunaMonitorTask monitor_task_;
			bool monitor_task_registered_ = false;
			cOperatingProgram operating_program_{};
			std::atomic<uint32_t>       irq_fatal_code_{0U};
			std::atomic<uint32_t>       irq_fatal_detail_{0U};
			std::atomic<uint32_t>       last_system_message_code_{0U};

		constexpr 			ecSystemMessageClass getSystemMessageClass(uint32_t message_code);
		
		void 				handleSystemMessageAction(nsLunaPLC::ecSystemMessageCode message_code);
		
		const char*			getSystemMessageClassText(nsLunaPLC::ecSystemMessageClass message_class) const;
		
	protected:
		virtual void		board_setup() = 0;

		/** Mandatory bounded Processing programs, with ordinary Input/Output and
		 * driver scheduling still active. Handle every reachable process state,
		 * including incomplete application startup and unavailable optional devices.
		 * No waiting inside a call, no assumed preceding MainLoop. EmergencyStop
		 * complements hardware interlocks and must never release/reset them.
		 * complete is a proposal: SAFE is committed after the entire Output phase.
		 * There is no total shutdown deadline and no return to MainLoop.
		 */
		virtual ecShutdownResult Shutdown() noexcept = 0;
		virtual ecShutdownResult EmergencyStop() noexcept = 0;
		/** Processing while SAFE: maintain required safe output commands. No normal
		 * process restart. false escalates through the central FATAL policy. */
		virtual bool MaintainSafe() noexcept = 0;
		
	public:
			cLuna() noexcept;
            explicit cLuna(sCoreIdentity identity) noexcept;
            void completedCoreCycle() noexcept;
            virtual void onCoreMessage(const sSystemMessage&) noexcept {}
            sCoreIdentity coreIdentity() const noexcept { return core_identity_; }
        private:
            sCoreIdentity core_identity_{"local", 0, ecCoreType::mainCore};
            bool multicore_=false;
            nsRTC::cLunaRtc* rtc_=nullptr;
            uint32_t rtc_report_entry_=UINT32_MAX;
            nsRTC::ecBatteryState previous_battery_=nsRTC::ecBatteryState::unknown;
            nsRTC::ecResult previous_battery_error_=nsRTC::ecResult::ok;
            uint32_t monitor_session_=0;
            nsRTC::ecResult previous_rtc_error_=nsRTC::ecResult::ok;
            bool previous_rtc_oscillator_failed_=false;
            bool setupRtcRuntime() noexcept;
            void processRtc() noexcept;
        public:
            /** Fixed Luna service. Setup/main owner only; nullptr on auxiliary.
             * Snapshot and set are serialized Luna thread-mode operations. */
            nsRTC::cLunaRtc* rtc() noexcept {return rtc_;}
            bool rtcSnapshot(nsRTC::sRtcSnapshot& out) noexcept;
            template<typename T, typename... Args>
            sLunaDeviceRegistrationResult registerUserDevice(const char* path,T*& device,Args&&... args) noexcept {
                static_assert(alignof(T)<=8);
                device=nullptr;
                if(device_registry_.isSealed())return {ecLunaDeviceRegistryResult::registry_sealed};
                void* storage=shared::allocateUserStorage(path,0x52544344U,sizeof(T));
                return device_registry_.createDeviceInStorage(luna_namespace_,path,storage,device,std::forward<Args>(args)...);
            }
			vLunaMcu& mcu() noexcept { return platformMcu(); }
			void requestShutdown() noexcept { operating_program_.requestShutdown(); }
			void requestEmergencyStop() noexcept { operating_program_.requestEmergencyStop(); }
			[[nodiscard]] ecOperatingProgram operatingProgram() const noexcept
			{ return operating_program_.state(); }
			/** Scheduler-only boundaries; never invoke from application/IRQ code. */
			void beginProgramCycle() noexcept { operating_program_.beginCycle(); }
			void completeProgramCycle() noexcept { operating_program_.completeCycle(); }

			cScheduleManager	scheduleManager;

			/** Configure the optional local monitor and register Luna common services. */
            [[nodiscard]] bool configureMonitorPeer(nsCommunicationBuffer::vUARTByteChannel& channel,
                const nsMonitor::sLunaMonitorSystemSetup& setup) noexcept;
			[[nodiscard]] bool configureMonitor(
				nsCommunicationBuffer::vUARTByteChannel& channel,
				const nsMonitor::sLunaMonitorConfig& config,
				const nsMonitor::sLunaMonitorSystemSetup& setup) noexcept;

			[[nodiscard]] nsMonitor::ecLunaMonitorRegistrationResult registerMonitorService(
				nsMonitor::vLunaMonitorService& service) noexcept
			{ return monitor_manager_.registerService(service); }

			[[nodiscard]] nsMonitor::cLunaMonitorManager& monitorManager() noexcept
			{ return monitor_manager_; }
			[[nodiscard]] const nsMonitor::cLunaMonitorManager& monitorManager() const noexcept
			{ return monitor_manager_; }
			[[nodiscard]] nsMonitor::cLunaMonitorLoggingService& monitorLoggingService() noexcept
			{ return monitor_services_.logging(); }
			[[nodiscard]] uint32_t lastSystemMessageCode() const noexcept
			{ return last_system_message_code_.load(std::memory_order_acquire); }

		/** Enable the central ISR timer after the architecture counter is running. */
		static void enableInterruptDiagnostics(uint32_t counter_frequency_hz) noexcept;
		/** Called only by Zephyr's central ISR tracing hooks. */
		static void interruptEnter(uint16_t vector) noexcept;
		/** Called only by Zephyr's central ISR tracing hooks. */
		static void interruptExit(uint16_t vector) noexcept;
		/** Return a non-destructive bounded cumulative snapshot. */
		[[nodiscard]] static sLunaInterruptDiagnostics interruptDiagnostics() noexcept;
		/** Fill caller-owned fixed storage; avoids a large fault-stack temporary.
		 * Only entries below entry_count are valid; no lock, formatting or allocation. */
		static void interruptDiagnostics(sLunaInterruptDiagnostics& output) noexcept;
		/** Emit lifetime count/max plus an IRQ active at the instant of FATAL. */
		static void logInterruptFatalDiagnostics() noexcept;

		/**
		 * @brief Access the one global LunaPLC namespace owned by this runtime.
		 *
		 * Setup callers may publish supported objects until cLuna seals the tree
		 * after board_setup(). Runtime callers may perform occasional diagnostic
		 * lookup, but cyclic control code should retain setup-resolved pointers.
		 */
		[[nodiscard]]
		cLunaNamespace& lunaNamespace() noexcept
		{
			return luna_namespace_;
		}

		[[nodiscard]]
		const cLunaNamespace& lunaNamespace() const noexcept
		{
			return luna_namespace_;
		}

		/**
		 * @brief Access the sole owner of registered Luna device representations.
		 *
		 * The Registry contains no hardware operations or booking policy. Concrete
		 * device types are introduced separately and remain type-specific.
		 */
		[[nodiscard]]
		cLunaDeviceRegistry& deviceRegistry() noexcept
		{
			return device_registry_;
		}

		[[nodiscard]]
		const cLunaDeviceRegistry& deviceRegistry() const noexcept
		{
			return device_registry_;
		}

		[[nodiscard]] nsDeSAB::cLunaNetContainer& networkContainer() noexcept
		{
			return network_container_;
		}

		[[nodiscard]] const nsDeSAB::cLunaNetContainer& networkContainer() const noexcept
		{
			return network_container_;
		}

		/**
		 * @brief Create and publish a future concrete device in central storage.
		 *
		 * This generic facade prevents application code from constructing a
		 * parallel Registry or publishing a separately owned device accidentally.
		 * T supplies its own Zephyr handle/specification semantics and namespace
		 * type trait; cLuna adds no type-specific behavior.
		 */
		template<typename T, typename... Args>
		[[nodiscard]]
		sLunaDeviceRegistrationResult registerDevice(
			const char* const path,
			T*& device,
			Args&&... args) noexcept
		{
			return device_registry_.createDevice<T>(
				luna_namespace_,
				path,
				device,
				std::forward<Args>(args)...);
		}

//		uint32_t			us_activ_running = 0;
//		uint32_t			us_activ_per_second = 0;

		void 				onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override;

		void				start();
		
		uint64_t			millis() const
		{
			return this->ms();
		}

		/**
		 * Return one coherent snapshot of the ISR-owned LunaOS clock. Scheduler
		 * backlog, collapsed wake tokens and dropped Main frames do not alter its
		 * progression.
		 */
			uint64_t			ms() const;
		
//		void				handleSystemMassage(ecSystemMessageCode error_code, const char* system_massage, uint32_t param1, uint32_t param2);
		
		/** Feed only after successful Main completion, never from ISR/monitor. */
		void 				__watchdog_reset();

		/**
		 * Install and start a single hardware reset watchdog during board setup.
		 * The timeout must exceed a configured automatic FATAL cooldown, otherwise
		 * the watchdog could truncate the diagnostic drain. Debug-halt pause is
		 * requested so an attached debugger does not create artificial resets.
		 */
		[[nodiscard]] bool configureWatchdog(
		    uint32_t timeout_ms) noexcept;
	
		/** Timer-ISR-only clock increment; no other runtime path may call it. */
			void 				__inc_ms();
		
		void 				handleSystemMessage(
							    nsLunaPLC::ecSystemMessageCode message_code,
							    const char* system_message,
							    int param1,
							    int param2
							);

		void reportDeSABError(
			nsDeSAB::ecDeSABSeverity severity,
			nsDeSAB::ecDeSABError error,
			uint32_t detail) noexcept override;

		void latchUartRxOverrunFromIrq(uint16_t hardware_instance) noexcept override;
	};

}



#endif /* LUNA_OS_CLUNA_HPP_ */
