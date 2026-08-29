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

#include <cstdint>
#include <atomic>
#include <utility>

//#include "core/cTimer1kHz.hpp"
#include "core/cTaskManager.hpp"
#include "core/cLunaNamespace/cLunaDeviceRegistry.hpp"
#include "core/cLunaNamespace/cLunaNamespace.hpp"
#include "core/DeSAB/cLunaNetContainer.hpp"
#include "driver/zephyr/cUart.hpp"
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
 * @brief Synchronization semaphore for the LunaOS 1 kHz timer tick.
 *
 * This semaphore is defined in @c core/cTimer1kHz.cpp and used by the main loop
 * to block until the next 1 kHz timer event occurs.
 */
//extern struct k_sem luna_1khz_sem;

#include <zephyr/logging/log.h>


namespace nsLunaPLC
{
	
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
		std::atomic<uint32_t>       irq_fatal_code_{0U};
		std::atomic<uint32_t>       irq_fatal_detail_{0U};

		constexpr 			ecSystemMessageClass getSystemMessageClass(uint32_t message_code);
		
		void 				handleSystemMessageAction(nsLunaPLC::ecSystemMessageCode message_code);
		
		const char*			getSystemMessageClassText(nsLunaPLC::ecSystemMessageClass message_class) const;
		const char*			getSystemMessageClassColor(nsLunaPLC::ecSystemMessageClass message_class) const;
		
	protected:
		virtual void		board_setup() = 0;
		
	public:
		cScheduleManager	scheduleManager;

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

		void reportDeSABError(
			nsDeSAB::ecDeSABSeverity severity,
			nsDeSAB::ecDeSABError error,
			uint32_t detail) noexcept override;

		void latchUartRxOverrunFromIrq(uint16_t hardware_instance) noexcept override;
							
		bool				confirmRunningFirmwareImage();
	};

}



#endif /* LUNA_OS_CLUNA_HPP_ */
