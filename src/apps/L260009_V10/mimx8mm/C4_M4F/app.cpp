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
#include "mcu_parameter.h"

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

class cSPS: public cvCycleCallback
{
	cLuna *luna;

	uint32_t cycels = 0U;
	
	nsLunaPLC::nsCommunicationBuffer::cUART* uart_desab = nullptr;
	nsDeSAB::cLunaNet* main_network = nullptr;
	nsDeSAB::cDeSAB_UART_Device* desab_transport = nullptr;

	const struct device *luna_desab_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_desab));
	const struct device *luna_1khz_timer = DEVICE_DT_GET(DT_ALIAS(lunaplc_1khztimer));

//	const struct gpio_dt_spec led_info      	= GPIO_DT_SPEC_GET(DT_ALIAS(led_info), gpios);
	
public:
	void setup(cLuna* _luna)
	{
		this->luna = _luna;
		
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
		                            nsDeSAB::config::uart_tx_ring_bytes}, this->luna) !=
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
		    this->main_network->addPeer("sensor", LUNA_DESAB_PEER_NET_ID) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->addRoute(LUNA_DESAB_PEER_NET_ID, *this->desab_transport) !=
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
			ms = this->luna->ms();
			if(!((ms-2)%1000))
			{
				LOG_INF("Hallo Welt!");
//				gpio_pin_toggle_dt(&this->led_info);
			}
		}
	}//void
};//class		 
		 
class cLunaApp : public nsLunaPLC::cLuna
{
public: 
	cSPS			sps;

	void board_setup() override
	{
		this->sps.setup(this);
		this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::processing, &this->sps, 50, 0);
	}
};

cLunaApp LunaPLC_App;

	
int main()
{
	m4_fault_info.marker = 0x4D41494E; /* "MAIN" */
	
	LunaPLC_App.start();
	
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

extern "C" void k_sys_fatal_error_handler(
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

    while (true) {
    }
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
