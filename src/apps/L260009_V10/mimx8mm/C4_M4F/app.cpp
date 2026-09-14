/*
 * app.cpp
 *
 *  Created on: 12.05.2026
 *      Author: skoda
 */

#include <cmath>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/init.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/eeprom.h>

#include "luna_os/app/cINA351.hpp"
#include "luna_os/core/cTaskManager.hpp"
#include "luna_os/driver/zephyr/cUart.hpp"
#include "luna_os/core/DeSAB/cDeSAB_UART_Device.hpp"
#include "apps/L260009_V10/status_wire.hpp"
#include "rpmsg_status_bridge.hpp"
#include "mcu_parameter.h"
#include "m4_build_info.hpp"
#include "luna_os/driver/zephyr/cLunaLogBackend.hpp"

#include "luna_os/SPS/Device/Input/cADC.h"
#include "luna_os/SPS/Device/Input/cI2C_TMP117.h"

#include "common/tools.h"

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaOS_app, LOG_LEVEL_DBG);

/* Core clock frequency: 96MHz */
#define CLOCK_INIT_CORE_CLOCK               96000000U
#define BOARD_BOOTCLOCKFROHF180M_CORE_CLOCK 96000000U

#include "luna_os/cLuna.hpp"


#define ZEPHYR_USER_NODE DT_NODELABEL(zephyr_user)

/* Optional: compile-time check */
//BUILD_ASSERT(DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, io_channels),  
//         "zephyr,user node must define io-channels");

#define MARKER_LUNA  0x4C554E41U  /* LUNA */
#define MARKER_CONF  0x434F4E46U  /* CONF */
#define MARKER_DEVS  0x44455653U  /* DEVS */
#define MARKER_UART  0x55415254U  /* UART */
#define MARKER_GPIO  0x4750494FU  /* GPIO */
#define MARKER_SCHD  0x53434844U  /* SCHD */
#define MARKER_RUN   0x52554E20U  /* RUN  */
#define MARKER_RDY   0x52445920U  /* RDY  */

#include <stdint.h>
#include <zephyr/toolchain.h>
#include <zephyr/fatal.h>
#include <zephyr/arch/arm/arch.h>

#define M4_DEBUG_BASE 0x58000000UL

struct M4FaultInfo
{
	uint32_t marker;
	uint32_t reason;

	uint32_t pc;
	uint32_t lr;
	uint32_t xpsr;

	uint32_t r0;
	uint32_t r1;
	uint32_t r2;
	uint32_t r3;
	uint32_t r12;

	uint32_t bfar;
	uint32_t hfsr;
};

struct M4AssertInfo
{
	uint32_t magic;       /* "ASST" = 0x41535354 */
	uint32_t file;        /* Pointer auf Dateinamen */
	uint32_t line;        /* Zeilennummer */
	uint32_t reserved;
};


//static volatile uint32_t * const m4_debug =
//    reinterpret_cast<volatile uint32_t *>(M4_DEBUG_BASE);

	volatile M4FaultInfo m4_fault_info __noinit;
	volatile M4AssertInfo m4_assert_info __noinit;


using namespace nsLunaPLC;
#define LUNA_ID "L260009_V10"
#define FIRMWARE_VER 001

uint64_t ms;
#if defined(LUNA_M4_FAULT_INJECTION)
// Qualification only. A root-only host write triggers an actual kernel panic
// or IRQ-masked infinite loop in Processing. Cleared before triggering; never
// persists across reload. Completely absent from production ELF.
extern "C" { volatile uint32_t luna_m4_test_command = 0U; }
#endif

class cStatusReceiveService final : public nsDeSAB::vDeSABReceiveService
{
public:
	nsDeSAB::ecDeSABReceiveResult receive(
	    const nsDeSAB::cPackage& packet,
	    nsDeSAB::cDeSABReplyToken) noexcept override
	{
		nsL260009Status::sSensorBatch values{};
		nsL260009Status::sSensorStateBatch states{};
		if (!nsL260009Status::decodeBatch(packet.payloadData(), packet.payloadSize(), values) &&
		    !nsL260009Status::decodeStateBatch(packet.payloadData(), packet.payloadSize(), states))
		{
			return nsDeSAB::ecDeSABReceiveResult::payload_or_config_incompatible;
		}
		return nsL260009Rpmsg::enqueue(packet.payloadData(), packet.payloadSize())
		    ? nsDeSAB::ecDeSABReceiveResult::accepted
		    : nsDeSAB::ecDeSABReceiveResult::buffer_overflow;
	}
};

class cSPS: public cvCycleCallback
{
	cLuna *luna;

	uint32_t cycels = 0U;
	
	nsLunaPLC::nsCommunicationBuffer::cUART* uart_desab = nullptr;
	nsLunaPLC::nsCommunicationBuffer::cUART* uart_monitor = nullptr;
	nsDeSAB::cLunaNet* main_network = nullptr;
	nsDeSAB::cDeSAB_UART_Device* desab_transport = nullptr;
	cStatusReceiveService status_service;
	uint32_t next_diagnostics_ms = 30000U;

	const struct device *luna_desab_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_desab));
	const struct device *luna_1khz_timer = DEVICE_DT_GET(DT_ALIAS(lunaplc_1khztimer));

//	const struct gpio_dt_spec led_info      	= GPIO_DT_SPEC_GET(DT_ALIAS(led_info), gpios);
	
public:
	cSPS() noexcept
		: cvCycleCallback(ecSchedulerTaskId::l260009_m4_application)
	{
	}

	void setup(cLuna* _luna)
	{
		this->luna = _luna;

		// Verdin connector UART1 is SoC UART2 (RX+TX already in pinctrl).
		const auto monitor_registration = luna->registerDevice(
		    "/dev/uart/2", uart_monitor, DEVICE_DT_GET(DT_ALIAS(luna_debug)), 2U);
		if (!monitor_registration.succeeded() ||
		    uart_monitor->book({115200U, 1024U, 4096U, true}, nullptr) !=
		        nsCommunicationBuffer::ecUARTResult::ok) {
		    luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
		        "M4 monitor UART booking failed", 2, 0);
		}
		nsMonitor::sLunaMonitorConfig monitor_config{};
		monitor_config.service_capacity = 8U;
		monitor_config.maximum_payload = 512U;
		monitor_config.rx_bytes_per_tick = 32U;
		monitor_config.rx_capacity = 1024U;
		monitor_config.rx_pause_threshold = 768U;
		nsMonitor::sLunaMonitorSystemSetup monitor_setup{};
		monitor_setup.identity = {nsLunaProjectIdentity::l260009_controller,
		    "L260009_V10-M4", m4_build_id,
#if defined(LUNA_M4_FAULT_INJECTION)
		    "0.1.2-m4-supervised-test"};
#else
		    "0.1.2-m4-supervised"};
#endif
		monitor_setup.target_session_id = k_cycle_get_32() | 1U;
		monitor_setup.memory_provider = [](void*) noexcept -> nsMonitor::sLunaMonitorMemorySnapshot {
		    const auto m = platformMcu().heapSnapshot();
		    return {m.valid, m.free_bytes, m.total_bytes};
		};
		monitor_setup.resource_provider = [](void*) noexcept -> nsMonitor::sLunaMonitorResources {
		    return {2U, 0U, 0U}; // Published after complete required UART setup.
		};
		if (!luna->configureMonitor(*uart_monitor, monitor_config, monitor_setup) ||
		    !nsLogging::attach(luna->monitorLoggingService(), *uart_monitor)) {
		    luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
		        "M4 monitor initialization failed", 2, 0);
		}
		
//		const struct device *luna_uart3_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
		
//		this->adc_thermocouple 		= new nsSPS::cADC_MCU_Channel(0, adc_thermo, 1000); 
//		this->adc_system_voltage 	= new nsSPS::cADC_MCU_Channel(0, adc_system, 1000); 
//		this->adc_temp 				= new nsSPS::cADC_MCU_Channel(0, adc_temp, 1000); 
//		this->adc_thermocouple->setup();
		
//		this->tmp117  				= new nsSPS::cI2C_TMP117(i2c, 0x48, 1000);
		
		const auto desab_registration = this->luna->registerDevice(
		    "/dev/uart/4", this->uart_desab, this->luna_desab_dev, 4U);
		if (!desab_registration.succeeded() ||
		    this->uart_desab->book({115200U, nsDeSAB::config::uart_rx_ring_bytes,
		                            nsDeSAB::config::uart_tx_ring_bytes, true}, this->luna) !=
		        nsLunaPLC::nsCommunicationBuffer::ecUARTResult::ok)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
			    "UART registration/booking failed", 0, 0);
		}
		const nsDeSAB::sLunaNetSetup network_setup{
		    LUNA_DESAB_LOCAL_NET_ID,
		    nsDeSAB::config::peer_capacity,
		    nsDeSAB::config::route_capacity,
		    nsDeSAB::config::service_capacity,
		    nsDeSAB::config::address_token_capacity,
		    nsDeSAB::config::transport_capacity,
		    nsDeSAB::config::tx_pool_capacity,
		    nsDeSAB::config::control_tx_reserve};
		if (this->luna->networkContainer().createNetwork(
		        "main", network_setup, this->main_network) != nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->createTransport(
		        this->desab_transport, *this->uart_desab, 4U,
		        nsDeSAB::config::transport_decoded_frame_bytes, this->luna) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->addPeer("e31b", LUNA_DESAB_PEER_NET_ID) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->addRoute(LUNA_DESAB_PEER_NET_ID, *this->desab_transport) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->bindService(
		        nsL260009Status::desab_port, this->status_service) !=
		        nsDeSAB::ecLunaNetResult::ok)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
			    "Static DeSAB topology setup failed", 0, 0);
		}
		this->luna->scheduleManager.config_mcu(
		    luna_1khz_timer, nsLunaPLC::ecTimerMode::DYNAMIC_TOP);

/*		if (!gpio_is_ready_dt(&this->thermo_shdn))
		{
		    LOG_ERR("GPIO Treiber ist nicht bereit");
		} //*/

//		gpio_pin_configure_dt(&this->led_info, GPIO_OUTPUT_ACTIVE);
//		gpio_pin_configure_dt(&this->thermo_cal, GPIO_OUTPUT_INACTIVE);
//		gpio_pin_configure_dt(&this->thermo_gs, GPIO_OUTPUT_INACTIVE);
		
//		this->messverstaerker.setup(&this->thermo_shdn, &this->thermo_cal, &this->thermo_gs, this->adc_thermocouple);
//		this->messverstaerker.set_calibration(false);
//		this->messverstaerker.set_amplification(false);
		
/*		if (!device_is_ready(this->eeprom))
		{
			LOG_ERR("FATAl: EEPROM not ready");
			while(true);
		} //*/
		
/*		eeprom_read(eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal)); 
		if(std::isnan(this->messverstaerker.cal) || (this->messverstaerker.cal < 0.0f) || (this->messverstaerker.cal > 2000.0f))
		{
			this->messverstaerker.cal = 274.0f;
			eeprom_write(this->eeprom, 0, &this->messverstaerker.cal, sizeof(this->messverstaerker.cal));			
			LOG_INF("Calibration Data not valid. Store default calibration Data");
		} //*/
	}
	
	void onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override
	{
//		LOG_INF("Test: %i", this->luna->ms());
//		this->uart_desab.printf(buffer, 30, "Hallo Welt!");
		if(cycle_slot == ecTaskQueue::processing)
		{
#if defined(LUNA_M4_FAULT_INJECTION)
			const uint32_t command = luna_m4_test_command;
			luna_m4_test_command = 0U;
			if (command == 0x4c465431U) { k_panic(); }
			if (command == 0x4c465432U) {
			    (void)irq_lock();
			    for (;;) { __asm__ volatile("nop"); }
			}
#endif
			ms = this->luna->ms();
			const uint32_t now = static_cast<uint32_t>(ms);
			if (static_cast<int32_t>(now - this->next_diagnostics_ms) >= 0)
			{
				this->next_diagnostics_ms += 30000U;
				const auto& desab = this->main_network->diagnostics();
				const auto rpmsg = nsL260009Rpmsg::diagnostics();
				LOG_INF("Status M4 rx=%u ack=%u nack=%u svc_drop=%u rpmsg=%u/%u qdrop=%u unavailable=%u senddrop=%u ready=%u",
				    desab.packets_received, desab.ack_generated, desab.nack_generated,
				    desab.service_overflow, rpmsg.sent, rpmsg.enqueued,
				    rpmsg.queue_drops, rpmsg.unavailable_drops, rpmsg.send_drops,
				    rpmsg.endpoint_ready ? 1U : 0U);
			}
		}
	}//void
};//class		 
		 
class cLunaApp : public nsLunaPLC::cLuna
{
public: 
	cSPS			sps;
	// Bridge owns no physical process outputs. Stopping its application callback
	// ceases new status forwarding; existing fixed transport queues may drain.
	ecShutdownResult Shutdown() noexcept override { return ecShutdownResult::complete; }
	ecShutdownResult EmergencyStop() noexcept override { return ecShutdownResult::complete; }
	bool MaintainSafe() noexcept override { return true; }

	void board_setup() override
	{
		this->sps.setup(this);
		auto* entry = this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::processing, &this->sps, 50, 1U);
		if (entry != nullptr) { entry->main_program_only = true; }
	}
};

cLunaApp LunaPLC_App;

	
int main()
{
	m4_fault_info.marker = 0x4D41494E; /* "MAIN" */
	nsL260009Rpmsg::start();
	
		LunaPLC_App.start();
		/* The scheduler is the terminal owner of normal execution. */
		k_panic();
		CODE_UNREACHABLE;
	
//	__ASSERT(true, "main -> left SPS-Programm. Should never happen");
/*	while (true)
	{
	} //*/
	
/*    m4_debug[0] = 0x4D344442;  // "M4DB"
    m4_debug[1] = 0x00000100;  // main() erreicht
    m4_debug[2] = 0;

    while (true) {
        m4_debug[2]++;
    } //*/
}

extern "C" void soc_prep_hook(void)
{
    m4_fault_info.marker = 0x50524550; /* "PREP" */
	m4_assert_info.magic = 0x50524550;  /* "ASST" */
}

static int debug_early(void)
{
    m4_fault_info.marker = 0x4541524c; /* EARL */
    return 0;
}

static int debug_pre1(void)
{
    m4_fault_info.marker = 0x50524531; /* PRE1 */
    return 0;
}

static int debug_pre2(void)
{
    m4_fault_info.marker = 0x50524532; /* PRE2 */
    return 0;
}

static int debug_post(void)
{
    m4_fault_info.marker = 0x504f5354; /* POST */
    return 0;
}

static int debug_app(void)
{
    m4_fault_info.marker = 0x41505020; /* APP  */
    return 0;
}

/*
 * Platform-specific register capture is kept separate from the system-wide
 * Luna FATAL policy. The central handler invokes this hook before deciding
 * between the configured permanent halt and automatic recovery.
 */
extern "C" void luna_platform_capture_fatal(
    unsigned int reason,
    const struct arch_esf *esf)
{
    (void)esf;

    m4_fault_info.marker = 0xFA170000 | (reason & 0xffff);
	m4_fault_info.reason = reason;

	if (esf != nullptr) {
		m4_fault_info.pc   = esf->basic.pc;
		m4_fault_info.lr   = esf->basic.lr;
		m4_fault_info.xpsr = esf->basic.xpsr;

		m4_fault_info.r0  = esf->basic.a1;
		m4_fault_info.r1  = esf->basic.a2;
		m4_fault_info.r2  = esf->basic.a3;
		m4_fault_info.r3  = esf->basic.a4;
		m4_fault_info.r12 = esf->basic.ip;
	}

	m4_fault_info.bfar = SCB->BFAR;
	m4_fault_info.hfsr = SCB->HFSR;
}

SYS_INIT(debug_early, EARLY, 0);
SYS_INIT(debug_pre1, PRE_KERNEL_1, 0);
SYS_INIT(debug_pre2, PRE_KERNEL_2, 0);
SYS_INIT(debug_post, POST_KERNEL, 0);
SYS_INIT(debug_app, APPLICATION, 0);


extern "C" void assert_post_action(const char *file, unsigned int line)
{
    m4_assert_info.magic = 0x41535354;  /* "ASST" */
    m4_assert_info.file  = (uintptr_t)file;
    m4_assert_info.line  = line;

    k_panic();
}
