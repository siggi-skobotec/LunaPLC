/*
 * app.cpp
 *
 *  Created on: 12.05.2026
 *      Author: skoda
 */

#include <cmath>
#include <array>
#include <atomic>
#include <limits>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/init.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/eeprom.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/timing/timing.h>
#include <sys_malloc.h>

#include "luna_os/app/cINA351.hpp"
#include "luna_os/cLunaFatal.hpp"
#include "luna_os/core/cTaskManager.hpp"
#include "luna_os/driver/zephyr/cUart.hpp"
#include "luna_os/driver/zephyr/cLunaLogBackend.hpp"
#include "luna_os/driver/device/btt6030/cBtt6030.hpp"
#include "luna_os/driver/device/l260007_thermocouple/cL260007ThermocoupleReceiver.hpp"
#include "luna_os/driver/device/motortech_nox/cMotortechNox.hpp"
#include "cL260009MonitorService.hpp"
#include "l260009_build_info.hpp"
#include "luna_os/core/DeSAB/cDeSAB_UART_Device.hpp"
#include "apps/L260009_V10/status_wire.hpp"
#include "mcu_parameter.h"

#include "luna_os/SPS/Device/Input/cADC.h"

#include "zephyr/logging/log.h"
LOG_MODULE_REGISTER(LunaPLC_app, LOG_LEVEL_DBG); 

/* Core clock frequency: 96MHz */
#define CLOCK_INIT_CORE_CLOCK               96000000U
#define BOARD_BOOTCLOCKFROHF180M_CORE_CLOCK 96000000U

#include "luna_os/cLuna.hpp"


#define ZEPHYR_USER_NODE DT_NODELABEL(zephyr_user)
#define LUNAPLC_TIMER_NODE DT_ALIAS(lunaplc_1khztimer)

#define BTT6030_SETUP_FROM_DT(node_id)                                      \
	{                                                                       \
		GPIO_DT_SPEC_GET(node_id, input_a_gpios),                            \
		GPIO_DT_SPEC_GET(node_id, input_b_gpios),                            \
		GPIO_DT_SPEC_GET(node_id, diagnostic_enable_gpios),                  \
		GPIO_DT_SPEC_GET(node_id, diagnostic_select_gpios),                  \
		GPIO_DT_SPEC_GET(node_id, sense_input_gpios),                        \
		ADC_DT_SPEC_GET(node_id),                                            \
		LUNA_BTT6030_ADC_MEASUREMENT_ENABLED                                 \
			? nsLunaPLC::nsDevice::ecBtt6030SenseAcquisition::adc_measurement \
			: nsLunaPLC::nsDevice::ecBtt6030SenseAcquisition::external_observation, \
		LUNA_BTT6030_DIAGNOSTICS_ENABLED != 0,                              \
		DT_PROP(node_id, sense_resistor_ohms),                               \
		DT_PROP(node_id, current_sense_ratio),                               \
		DT_PROP(node_id, overrange_millivolts),                              \
		DT_PROP(node_id, low_load_milliamps),                                \
		DT_PROP(node_id, average_window_samples),                            \
	}

#define THERMOCOUPLE_UART_FROM_DT(node_id) \
	DEVICE_DT_GET(DT_PHANDLE(node_id, uart))
#define THERMOCOUPLE_DIRECTION_FROM_DT(node_id) \
	GPIO_DT_SPEC_GET(node_id, transceiver_direction_gpios)



/* Optional: compile-time check */
//BUILD_ASSERT(DT_NODE_HAS_PROP(ZEPHYR_USER_NODE, io_channels),  
//         "zephyr,user node must define io-channels");

using namespace nsLunaPLC;
#define LUNA_ID "L260009_V10"
class cSPS: public cvCycleCallback, public nsL260009::vL260009MonitorOwner
{
	cINA351 messverstaerker;
	
	cLuna *luna;

	uint32_t cycels = 0U;
	uint32_t desab_cycle_start_ms_ = 1000U;
	uint32_t next_desab_batch_ms_ = 1000U;
	std::size_t next_desab_batch_index_ = 0U;
	uint32_t application_drops = 0U;
	nsL260009::ecM4LinkState m4_link_state_ =
		nsL260009::ecM4LinkState::probing;
	uint32_t btt_input_errors = 0U;
	uint32_t next_thermocouple_process_ms = 0U;
	std::size_t next_thermocouple_index = 0U;

	static constexpr uint8_t first_port = 2U;
	static constexpr uint8_t last_port = 9U;
	static constexpr uint8_t last_automatic_port = 9U;
	static constexpr uint32_t initial_startup_delay_ms = 10000U;
	static constexpr uint32_t inter_pair_delay_ms = 10000U;
	static_assert((last_automatic_port - first_port + 1U) % 2U == 0U,
		"Automatic startup must include complete CAN port pairs");
	enum class ecStartupState : uint8_t
	{
		not_started = 0U,
		initial_wait,
		wait_for_next_pair,
		final_stabilization,
		complete,
	};
	ecStartupState startup_state_ = ecStartupState::not_started;
	uint8_t next_startup_port_ = first_port;
	uint32_t startup_deadline_ms_ = 0U;
	std::array<bool, 8U> manual_off_latched_{};
	std::array<bool, 8U> dewpoint_override_enabled_{};
	struct sMonitorCommand
	{
		nsL260009::ecL260009MonitorCommand command{};
		uint8_t port = 0U;
		int16_t temperature = 140;
		uint16_t sequence = 0U;
		uint32_t host_session = 0U;
	};
	static constexpr std::size_t monitor_command_capacity = 16U;
	std::array<sMonitorCommand, monitor_command_capacity> monitor_commands_{};
	std::atomic<std::size_t> monitor_command_in_{0U};
	std::atomic<std::size_t> monitor_command_out_{0U};
	nsL260009::cL260009MonitorService monitor_service_{};
	nsL260009::cDewpointSettings dewpoint_settings_{};
	nsL260009::sDewpointMonitorSnapshot dewpoint_result_{};

	/*
	 * POWER and startup STATUS share a 250 ms half-period, which produces a
	 * 2 Hz blink without any sleep or worker thread. INFO indications are kept
	 * independent so a successful port transition can enqueue three short
	 * flashes while the 100 Hz application and UART continue to run.
	 */
	static constexpr uint32_t heartbeat_led_half_period_ms = 250U;
	static constexpr uint32_t info_led_half_period_ms = 100U;
	enum class ecInfoLedState : uint8_t
	{
		idle = 0U,
		blinking,
		inter_sequence_pause,
	};
	uint32_t next_heartbeat_led_ms = heartbeat_led_half_period_ms;
	bool heartbeat_led_on = true;
	bool startup_status_latched_on = false;
	ecInfoLedState info_led_state = ecInfoLedState::idle;
	uint32_t next_info_led_ms = 0U;
	uint8_t info_led_edges_remaining = 0U;
	uint8_t pending_info_blink_sequences = 0U;
	bool info_led_on = false;

	/*
	 * The application owns all external-device instances in fixed storage.
	 * U29/ports 0-1 are deliberately absent; U33-U45 cover ports 2-9. The
	 * coordinator only borrows this array and owns the single bounded ADC raw
	 * buffer used by the 100 Hz Input/Output phase pair.
	 */
	std::array<nsLunaPLC::nsDevice::cBtt6030, 4U> btt6030_{};
	nsLunaPLC::nsDevice::cBtt6030MeasurementCoordinator btt6030_measurement_{};

	/* One sensor object exists for every theoretical port 2..9. Four bounded
	 * bus endpoints mirror the physical two-ports-per-transceiver topology. */
	static constexpr std::size_t nox_sensor_count = 8U;
	static constexpr std::size_t nox_bus_count = 4U;
	static_assert(nox_sensor_count == nsL260009Status::batch_value_count);
	/* Provisional laboratory-safe fallback. Normal token release is driven by
	 * the sensor's valid OPERATING status; the measured field timing will later
	 * replace this deliberately conservative 12-minute ceiling. */
	static constexpr uint32_t nox_warmup_timeout_ms = 720000U;
	std::array<nsLunaPLC::nsDevice::cMotortechNoxSensor,
	           nox_sensor_count> nox_sensors_{};
	std::array<nsLunaPLC::nsDevice::cMotortechNoxCanBus,
	           nox_bus_count> nox_buses_{};
	const std::array<const struct device*, nox_bus_count> nox_can_devices_{{
		DEVICE_DT_GET(DT_NODELABEL(flexcan_0)), /* ports 2/3 */
		DEVICE_DT_GET(DT_NODELABEL(flexcan_3)), /* ports 4/5 */
		DEVICE_DT_GET(DT_NODELABEL(flexcan_2)), /* ports 6/7 */
		DEVICE_DT_GET(DT_NODELABEL(flexcan_1)), /* ports 8/9 */
	}};
	std::size_t warmup_token_ = nox_sensor_count;
	std::size_t next_warmup_candidate_ = 0U;
	uint32_t warmup_deadline_ms_ = 0U;

	/*
	 * Each physical port has one independent point-to-point UART and one parser.
	 * The Device Registry owns the cUART objects after setup. The application
	 * owns the protocol receivers in fixed storage; every receiver only borrows
	 * its corresponding cUART for the system lifetime.
	 */
	static constexpr std::size_t thermocouple_port_count = 8U;
	std::array<nsLunaPLC::nsCommunicationBuffer::cUART*, thermocouple_port_count>
		thermocouple_uarts_{};
	std::array<nsLunaPLC::nsDevice::cL260007ThermocoupleReceiver,
	           thermocouple_port_count> thermocouple_receivers_{};
	const std::array<const struct device*, thermocouple_port_count>
		thermocouple_uart_devices_{{
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port2)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port3)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port4)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port5)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port6)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port7)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port8)),
			THERMOCOUPLE_UART_FROM_DT(DT_NODELABEL(thermocouple_port9)),
		}};
	const std::array<gpio_dt_spec, thermocouple_port_count>
		thermocouple_direction_gpios_{{
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port2)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port3)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port4)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port5)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port6)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port7)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port8)),
			THERMOCOUPLE_DIRECTION_FROM_DT(DT_NODELABEL(thermocouple_port9)),
		}};
	static constexpr std::array<uint16_t, thermocouple_port_count>
		thermocouple_uart_instances_{{4U, 2U, 13U, 14U, 6U, 15U, 9U, 7U}};
	static constexpr std::array<const char*, thermocouple_port_count>
		thermocouple_uart_paths_{{
			"/dev/uart/4", "/dev/uart/2", "/dev/uart/13", "/dev/uart/14",
			"/dev/uart/6", "/dev/uart/15", "/dev/uart/9", "/dev/uart/7",
		}};

	nsLunaPLC::nsCommunicationBuffer::cUART* uart_desab = nullptr;
	nsLunaPLC::nsCommunicationBuffer::cUART* uart_debug = nullptr;
	nsDeSAB::cLunaNet* main_network = nullptr;
	nsDeSAB::cDeSAB_UART_Device* desab_transport = nullptr;
	const nsDeSAB::cDeSABAddressToken* status_destination = nullptr;
	
//	nsSPS::cADC_MCU_Channel *adc_thermocouple = nullptr;
	nsSPS::cADC_MCU_Channel *adc_system_voltage = nullptr;
	
//	nsSPS::cI2C_TMP117 		*tmp117 = nullptr;
	
//	const device* eeprom = DEVICE_DT_GET(DT_ALIAS(eeprom_0));


//	const struct device* const mcu_temp_dev  = DEVICE_DT_GET(DT_ALIAS(mcu_temp));

/*	float readMcuTemperature()
	{
	    if (!device_is_ready(mcu_temp_dev)) {
	        printk("MCU temperature sensor not ready\n");
	        return false;
	    }

	    int ret = sensor_sample_fetch(mcu_temp_dev);
	    if (ret != 0) {
	        printk("sensor_sample_fetch failed: %d\n", ret);
	        return false;
	    }

	    struct sensor_value value;

	    ret = sensor_channel_get(
	        mcu_temp_dev,
	        SENSOR_CHAN_DIE_TEMP,
	        &value
	    );

	    if (ret != 0) {
	        printk("sensor_channel_get failed: %d\n", ret);
	        return false;
	    }

	    float fret = static_cast<float>(value.val1) +
			         static_cast<float>(value.val2) / 1000000.0f;

	    return fret;
    }	//*/
	
//	const struct gpio_dt_spec thermo_shdn    	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_shdn), gpios);
//	const struct gpio_dt_spec thermo_cal     	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_cal),  gpios);
//	const struct gpio_dt_spec thermo_gs      	= GPIO_DT_SPEC_GET(DT_ALIAS(thermo_gs),   gpios);
//	const struct adc_dt_spec  adc_thermo     	= ADC_DT_SPEC_GET_BY_IDX(ZEPHYR_USER_NODE, 1);
//	const struct adc_dt_spec  adc_temp       	= ADC_DT_SPEC_GET_BY_NAME(DT_PATH(zephyr_user), adc0_ch_temp);

//	const struct device *i2c				 	= DEVICE_DT_GET(DT_NODELABEL(lpi2c2));

//	const struct device 			*luna_uart2_DeSAB_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_desab_uart2));

	const struct gpio_dt_spec 		 led_status 			= GPIO_DT_SPEC_GET(DT_ALIAS(led_status), gpios);		
	const struct gpio_dt_spec 		 led_info   		   	= GPIO_DT_SPEC_GET(DT_ALIAS(led_info), gpios);
	const struct gpio_dt_spec 		 led_error 				= GPIO_DT_SPEC_GET(DT_ALIAS(led_error), gpios);		
	const struct gpio_dt_spec 		 led_power   		   	= GPIO_DT_SPEC_GET(DT_ALIAS(led_power), gpios);
	const struct device				*LunaPLC_1kHz_timer 	= DEVICE_DT_GET(LUNAPLC_TIMER_NODE);
	const struct device* luna_desab_dev = DEVICE_DT_GET(DT_ALIAS(luna_desab));
	const struct device* luna_debug_dev = DEVICE_DT_GET(DT_ALIAS(luna_debug_uart0));

	static bool deadlineReached(uint32_t now_ms, uint32_t deadline_ms) noexcept
	{
		return static_cast<int32_t>(now_ms - deadline_ms) >= 0;
	}

	static std::size_t portIndex(uint8_t port) noexcept
	{ return static_cast<std::size_t>(port - first_port); }

	static std::size_t deviceIndexForPort(uint8_t port) noexcept
	{ return portIndex(port) / 2U; }

	static nsLunaPLC::nsDevice::ecBtt6030Channel channelForPort(uint8_t port) noexcept
	{
		return (port & 1U) == 0U
			? nsLunaPLC::nsDevice::ecBtt6030Channel::channel_a
			: nsLunaPLC::nsDevice::ecBtt6030Channel::channel_b;
	}

	static uint16_t saturatedAge(uint32_t now_ms, uint32_t receive_ms) noexcept
	{
		const uint32_t age = now_ms - receive_ms;
		return static_cast<uint16_t>(age > UINT16_MAX ? UINT16_MAX : age);
	}

	static nsLunaPLC::nsMonitor::sLunaMonitorMemorySnapshot monitorMemorySnapshot(
		void*) noexcept
	{
		const auto ram = nsLunaPLC::platformMcu().heapSnapshot();
		return {ram.valid, ram.free_bytes, ram.total_bytes};
	}

	static nsLunaPLC::nsMonitor::sLunaMonitorResources monitorResources(void* context) noexcept
	{
		const auto& self = *static_cast<cSPS*>(context);
		nsLunaPLC::nsMonitor::sLunaMonitorResources result{0U, 0U, 0U};
		for (auto* uart : self.thermocouple_uarts_) { if (uart && uart->isBooked()) { ++result.uart; } }
		if (self.uart_debug && self.uart_debug->isBooked()) { ++result.uart; }
		if (self.uart_desab && self.uart_desab->isBooked()) { ++result.uart; }
		for (const auto& bus : self.nox_buses_) { if (bus.isSetup()) { ++result.can; } }
		if (device_is_ready(DEVICE_DT_GET(DT_NODELABEL(lpi2c_0)))) { result.i2c = 1U; }
		return result;
	}

	/** Convert one finite physical value to the agreed signed x10 wire unit. */
	static bool scaleTenths(
		float value, bool clamp_negative, int16_t& result) noexcept
	{
		if (!std::isfinite(value))
		{
			return false;
		}
		if (clamp_negative && (value < 0.0F))
		{
			value = 0.0F;
		}
		const float scaled = value * 10.0F;
		if ((scaled < static_cast<float>(std::numeric_limits<int16_t>::min())) ||
		    (scaled > static_cast<float>(std::numeric_limits<int16_t>::max())))
		{
			return false;
		}
		result = static_cast<int16_t>(
			scaled + ((scaled >= 0.0F) ? 0.5F : -0.5F));
		return true;
	}

	static nsL260009Status::ecSensorState wireStatus(
		nsLunaPLC::nsDevice::ecMotortechNoxStatus status) noexcept
	{
		using Input = nsLunaPLC::nsDevice::ecMotortechNoxStatus;
		using Output = nsL260009Status::ecSensorState;
		switch (status)
		{
			case Input::not_present: return Output::not_present;
			case Input::pre_heat: return Output::pre_heat;
			case Input::wait_for_drw: return Output::wait_for_drw;
			case Input::heating: return Output::heating;
			case Input::operating: return Output::operating;
			case Input::malfunction: return Output::malfunction;
			default: return Output::malfunction;
		}
	}

	/**
	 * Snapshot and transmit one quantity for all physical ports 2..9.
	 *
	 * The call performs no wait and owns only its fixed-size stack-local wire
	 * buffer. Invalid values remain zero and are identified by the validity
	 * bitmap. The replaceable telemetry is deliberately sent without ACK.
	 */
	void sendSensorBatch(
		nsL260009Status::ecBatchKind kind, uint32_t now_ms) noexcept
	{
		nsL260009Status::sSensorBatch batch{};
		batch.kind = kind;
		for (std::size_t index = 0U;
		     index < nsL260009Status::batch_value_count; ++index)
		{
			bool valid = false;
			if (kind == nsL260009Status::ecBatchKind::temperature)
			{
				const auto& thermo =
					this->thermocouple_receivers_[index].snapshot();
				valid = thermo.valid &&
					(static_cast<uint32_t>(now_ms - thermo.local_receive_ms) <= 3000U) &&
					scaleTenths(thermo.measurement_temperature_c, false,
						batch.values[index]);
			}
			else
			{
				const auto nox = this->nox_sensors_[index].snapshot();
				valid = nox.values_valid &&
					(nox.status ==
					 nsLunaPLC::nsDevice::ecMotortechNoxStatus::operating);
				if (valid && (kind == nsL260009Status::ecBatchKind::nox))
				{
					valid = scaleTenths(
						nox.nox_ppm, true, batch.values[index]);
				}
				else if (valid)
				{
					valid = scaleTenths(
						nox.oxygen_percent, true, batch.values[index]);
				}
			}
			if (valid)
			{
				batch.valid_bitmap |= static_cast<uint8_t>(1U << index);
			}
			else
			{
				batch.values[index] = 0;
			}
		}

		uint8_t payload[nsL260009Status::batch_size]{};
		nsL260009Status::encodeBatch(payload, batch);
		nsDeSAB::cLunaNet::cTxReservation reservation;
		if (this->main_network->reserveApplicationTx(reservation) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    reservation.packet()->assignPayload(payload, sizeof(payload)) !=
		        nsDeSAB::ecPackageResult::ok ||
		    reservation.commit(*this->status_destination,
		        nsL260009Status::desab_port, false) != nsDeSAB::ecLunaNetResult::ok)
		{
			++this->application_drops;
		}
	}

	void sendSensorStateBatch() noexcept
	{
		nsL260009Status::sSensorStateBatch batch{};
		for (std::size_t index = 0U;
		     index < nsL260009Status::batch_value_count; ++index)
		{
			const auto nox = this->nox_sensors_[index].snapshot();
			batch.status[index] = nsL260009Status::makeStatus(
				wireStatus(nox.status), nox.values_valid,
				nox.communication_present, nox.powered);
		}

		uint8_t payload[nsL260009Status::state_batch_size]{};
		nsL260009Status::encodeStateBatch(payload, batch);
		nsDeSAB::cLunaNet::cTxReservation reservation;
		if (this->main_network->reserveApplicationTx(reservation) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    reservation.packet()->assignPayload(payload, sizeof(payload)) !=
		        nsDeSAB::ecPackageResult::ok ||
		    reservation.commit(*this->status_destination,
		        nsL260009Status::desab_port, false) != nsDeSAB::ecLunaNetResult::ok)
		{
			++this->application_drops;
		}
	}

	void advanceSensorBatchSchedule() noexcept
	{
		++this->next_desab_batch_index_;
		if (this->next_desab_batch_index_ <
		    nsL260009Status::batches_per_cycle)
		{
			this->next_desab_batch_ms_ = this->desab_cycle_start_ms_ +
				static_cast<uint32_t>(this->next_desab_batch_index_) *
					nsL260009Status::batch_spacing_ms;
			return;
		}
		this->next_desab_batch_index_ = 0U;
		this->desab_cycle_start_ms_ += nsL260009Status::cycle_period_ms;
		this->next_desab_batch_ms_ = this->desab_cycle_start_ms_;
	}

	void processNox(uint32_t now_ms) noexcept
	{
		for (std::size_t index = 0U; index < nox_sensor_count; ++index)
		{
			const uint8_t port = static_cast<uint8_t>(index + 2U);
			const auto power = this->btt6030_[index / 2U].snapshot(
				((port & 1U) == 0U)
					? nsLunaPLC::nsDevice::ecBtt6030Channel::channel_a
					: nsLunaPLC::nsDevice::ecBtt6030Channel::channel_b);
			this->nox_sensors_[index].setPowered(
				power.requested_output ==
					nsLunaPLC::nsDevice::ecBtt6030OutputState::enabled,
				now_ms);

			const auto& thermo = this->thermocouple_receivers_[index].snapshot();
			const bool temperature_valid = thermo.valid &&
				(static_cast<uint32_t>(now_ms - thermo.local_receive_ms) <= 3000U);
			const bool laboratory_temperature_permission =
				this->dewpoint_override_enabled_[index];
			this->nox_sensors_[index].setDewPointConditionMet(
				laboratory_temperature_permission ||
				(temperature_valid &&
				 (thermo.measurement_temperature_c > dewpoint_settings_.snapshot().temperature_c)));
		}

		/* A released sensor may leave OPERATING again, for example after an
		 * internal heater restart.  Such a transition must re-acquire the one
		 * global heat-up token.  If another sensor currently owns it, revoke the
		 * older release first; this is conservative and prevents two simultaneous
		 * high-current heat-up phases without relying on inferred current states. */
		for (std::size_t index = 0U; index < nox_sensor_count; ++index)
		{
			auto& sensor = this->nox_sensors_[index];
			const auto state = sensor.snapshot();
			if (!state.dewpoint_released ||
			    (state.status == nsLunaPLC::nsDevice::ecMotortechNoxStatus::operating) ||
			    (index == this->warmup_token_))
			{
				continue;
			}
			if (this->warmup_token_ == nox_sensor_count)
			{
				this->warmup_token_ = index;
				this->warmup_deadline_ms_ = now_ms + nox_warmup_timeout_ms;
			}
			else
			{
				sensor.setDewPointReleased(false);
			}
		}

		/* The token protects only the high-current transition. A sensor that has
		 * reached OPERATING continues receiving its individual release bit while
		 * the token becomes available for the next eligible sensor. */
		if (this->warmup_token_ < nox_sensor_count)
		{
			auto& active = this->nox_sensors_[this->warmup_token_];
			const auto state = active.snapshot();
			if (!state.dewpoint_requested || !state.dewpoint_condition_met ||
			    (!state.communication_present &&
			     !this->dewpoint_override_enabled_[this->warmup_token_]) ||
			    (state.status == nsLunaPLC::nsDevice::ecMotortechNoxStatus::malfunction))
			{
				active.setDewPointReleased(false);
				this->warmup_token_ = nox_sensor_count;
			}
			else if (state.status ==
			         nsLunaPLC::nsDevice::ecMotortechNoxStatus::operating)
			{
				this->warmup_token_ = nox_sensor_count;
			}
			else if (deadlineReached(now_ms, this->warmup_deadline_ms_))
			{
				active.markWarmupTimeout();
				this->warmup_token_ = nox_sensor_count;
			}
		}

		if (this->warmup_token_ == nox_sensor_count)
		{
			for (std::size_t checked = 0U; checked < nox_sensor_count; ++checked)
			{
				const std::size_t candidate =
					(this->next_warmup_candidate_ + checked) % nox_sensor_count;
				auto& sensor = this->nox_sensors_[candidate];
				const auto state = sensor.snapshot();
				if (state.powered &&
				    (state.communication_present ||
				     this->dewpoint_override_enabled_[candidate]) &&
				    state.dewpoint_requested && state.dewpoint_condition_met &&
				    !state.dewpoint_released &&
				    (state.status != nsLunaPLC::nsDevice::ecMotortechNoxStatus::malfunction) &&
				    (state.status != nsLunaPLC::nsDevice::ecMotortechNoxStatus::operating))
				{
					sensor.setDewPointReleased(true);
					this->warmup_token_ = candidate;
					this->warmup_deadline_ms_ = now_ms + nox_warmup_timeout_ms;
					this->next_warmup_candidate_ = (candidate + 1U) % nox_sensor_count;
					break;
				}
			}
		}
	}

	void queueInfoBlinkSequences(uint8_t requests) noexcept
	{
		const uint16_t total = static_cast<uint16_t>(this->pending_info_blink_sequences) +
			static_cast<uint16_t>(requests);
		this->pending_info_blink_sequences = static_cast<uint8_t>(
			total > UINT8_MAX ? UINT8_MAX : total);
	}

	void startInfoBlinkSequence(uint32_t now_ms) noexcept
	{
		if (this->pending_info_blink_sequences == 0U)
		{
			this->info_led_state = ecInfoLedState::idle;
			return;
		}

		--this->pending_info_blink_sequences;
		this->info_led_state = ecInfoLedState::blinking;
		this->info_led_on = true;
		/* Start ON, then perform OFF/ON/OFF/ON/OFF: exactly three flashes. */
		this->info_led_edges_remaining = 5U;
		this->next_info_led_ms = now_ms + info_led_half_period_ms;
		(void)gpio_pin_set_dt(&this->led_info, 1);
	}

	void processLeds(uint32_t now_ms) noexcept
	{
		if (deadlineReached(now_ms, this->next_heartbeat_led_ms))
		{
			this->next_heartbeat_led_ms = now_ms + heartbeat_led_half_period_ms;
			this->heartbeat_led_on = !this->heartbeat_led_on;
			(void)gpio_pin_set_dt(&this->led_power, this->heartbeat_led_on ? 1 : 0);
			if (this->startup_state_ != ecStartupState::complete)
			{
				(void)gpio_pin_set_dt(
					&this->led_status, this->heartbeat_led_on ? 1 : 0);
			}
		}

		if ((this->startup_state_ == ecStartupState::complete) &&
		    !this->startup_status_latched_on)
		{
			(void)gpio_pin_set_dt(&this->led_status, 1);
			this->startup_status_latched_on = true;
		}

		if (this->info_led_state == ecInfoLedState::idle)
		{
			if (this->pending_info_blink_sequences != 0U)
			{
				this->startInfoBlinkSequence(now_ms);
			}
			return;
		}
		if (!deadlineReached(now_ms, this->next_info_led_ms))
		{
			return;
		}

		if (this->info_led_state == ecInfoLedState::inter_sequence_pause)
		{
			this->startInfoBlinkSequence(now_ms);
			return;
		}

		this->info_led_on = !this->info_led_on;
		(void)gpio_pin_set_dt(&this->led_info, this->info_led_on ? 1 : 0);
		--this->info_led_edges_remaining;
		this->next_info_led_ms = now_ms + info_led_half_period_ms;
		if (this->info_led_edges_remaining == 0U)
		{
			/* The fifth edge leaves INFO inactive. Keep one short dark gap
			 * between queued indications so separate power events stay visible. */
			this->info_led_state = ecInfoLedState::inter_sequence_pause;
		}
	}

	/**
	 * Convert exact terminal DeSAB outcomes into a debounced M4 link state.
	 *
	 * Retries and intermediate ACK timeouts do not participate: the network
	 * counters advance only when an application packet is finally abandoned or
	 * positively acknowledged.  Consequently a slow-booting M4 is represented
	 * as one persistent condition instead of a stream of per-packet errors.
	 */
	void processM4LinkHealth() noexcept
	{
		const auto& desab = this->main_network->diagnostics();
		if ((this->m4_link_state_ != nsL260009::ecM4LinkState::offline) &&
		    (desab.consecutive_application_delivery_failed >=
		     LUNA_M4_OFFLINE_DELIVERY_FAILURES))
		{
			this->m4_link_state_ = nsL260009::ecM4LinkState::offline;
			(void)gpio_pin_set_dt(&this->led_error, 1);
			LOG_INF("M4 Offline: %u status packets consecutively undeliverable",
				static_cast<unsigned int>(
					desab.consecutive_application_delivery_failed));
		}
		else if ((this->m4_link_state_ != nsL260009::ecM4LinkState::online) &&
		         (desab.consecutive_application_acknowledged >=
		          LUNA_M4_ONLINE_ACKNOWLEDGEMENTS))
		{
			this->m4_link_state_ = nsL260009::ecM4LinkState::online;
			(void)gpio_pin_set_dt(&this->led_error, 0);
			LOG_INF("M4 Online: %u status packets consecutively acknowledged",
				static_cast<unsigned int>(
					desab.consecutive_application_acknowledged));
		}
	}

	bool enqueueMonitorCommand(
		nsL260009::ecL260009MonitorCommand command, uint8_t port) noexcept override
	{
		if (port < first_port || port > last_port) { return false; }
		const std::size_t in = monitor_command_in_.load(std::memory_order_relaxed);
		const std::size_t next = (in + 1U) % monitor_command_capacity;
		if (next == monitor_command_out_.load(std::memory_order_acquire)) { return false; }
		monitor_commands_[in] = {command, port};
		monitor_command_in_.store(next, std::memory_order_release);
		return true;
	}

	bool enqueueDewpoint(int16_t value, uint16_t sequence, uint32_t host) noexcept override
	{
		if (!nsL260009::cDewpointSettings::valid(value)) { return false; }
		const auto in = monitor_command_in_.load(std::memory_order_relaxed);
		const auto next = (in + 1U) % monitor_command_capacity;
		if (next == monitor_command_out_.load(std::memory_order_acquire)) { return false; }
		monitor_commands_[in] = {nsL260009::ecL260009MonitorCommand::set_dewpoint_temperature,
			0U, value, sequence, host};
		monitor_command_in_.store(next, std::memory_order_release);
		return true;
	}

	nsL260009::sDewpointMonitorSnapshot monitorSettings() const noexcept override
	{
		auto result = dewpoint_result_;
		result.settings = dewpoint_settings_.snapshot();
		return result;
	}

	void processMonitorCommands() noexcept
	{
		for (std::size_t count = 0U; count < 4U; ++count)
		{
			const std::size_t out = monitor_command_out_.load(std::memory_order_relaxed);
			if (out == monitor_command_in_.load(std::memory_order_acquire)) { return; }
			const sMonitorCommand command = monitor_commands_[out];
			if (command.command == nsL260009::ecL260009MonitorCommand::set_dewpoint_temperature) {
				(void)dewpoint_settings_.save(command.temperature);
				dewpoint_result_.sequence = command.sequence;
				dewpoint_result_.host_session = command.host_session;
				dewpoint_result_.has_result = true;
				monitor_command_out_.store((out + 1U) % monitor_command_capacity,
					std::memory_order_release);
				return; // At most one synchronous EEPROM transaction per Main cycle.
			}
			const std::size_t index = portIndex(command.port);
			switch (command.command)
			{
				case nsL260009::ecL260009MonitorCommand::activate:
					manual_off_latched_[index] = false;
					(void)setPortPower(command.port,
						nsLunaPLC::nsDevice::ecBtt6030OutputState::enabled);
					break;
				case nsL260009::ecL260009MonitorCommand::deactivate:
					manual_off_latched_[index] = true;
					(void)setPortPower(command.port,
						nsLunaPLC::nsDevice::ecBtt6030OutputState::disabled);
					break;
				case nsL260009::ecL260009MonitorCommand::set_dewpoint_override:
					dewpoint_override_enabled_[index] = true;
					nox_sensors_[index].requestDewPointRelease(true);
					break;
				case nsL260009::ecL260009MonitorCommand::clear_dewpoint_override:
					dewpoint_override_enabled_[index] = false;
					break;
				case nsL260009::ecL260009MonitorCommand::set_dewpoint_temperature:
					break; // handled above, before converting a sensor port to an index
			}
			LOG_INF("Monitor command=%u port=%u applied",
				static_cast<unsigned int>(command.command),
				static_cast<unsigned int>(command.port));
			monitor_command_out_.store(
				(out + 1U) % monitor_command_capacity, std::memory_order_release);
		}
	}

	bool setPortPower(
		uint8_t port, nsLunaPLC::nsDevice::ecBtt6030OutputState state) noexcept
	{
		if (port < first_port || port > last_port) { return false; }
		const auto previous = btt6030_[deviceIndexForPort(port)].snapshot(channelForPort(port));
		if (btt6030_[deviceIndexForPort(port)].setChannel(channelForPort(port), state) !=
		    nsLunaPLC::nsDevice::ecBtt6030Result::ok)
		{ return false; }
		if (state == nsLunaPLC::nsDevice::ecBtt6030OutputState::enabled &&
		    previous.requested_output == nsLunaPLC::nsDevice::ecBtt6030OutputState::disabled)
		{ queueInfoBlinkSequences(1U); }
		return true;
	}

	void processStartup(uint32_t now_ms) noexcept
	{
		if (startup_state_ == ecStartupState::not_started)
		{
			startup_state_ = ecStartupState::initial_wait;
			next_startup_port_ = first_port;
			startup_deadline_ms_ = now_ms + initial_startup_delay_ms;
			return;
		}
		if (startup_state_ == ecStartupState::complete ||
		    !deadlineReached(now_ms, startup_deadline_ms_)) { return; }
		if (startup_state_ == ecStartupState::initial_wait ||
		    startup_state_ == ecStartupState::wait_for_next_pair)
		{
			// Power both CAN partners in this Processing call. Pre-heat power
			// is independent of the single DRWReady heat-up token in processNox().
			// Each port retains its own manual-OFF latch and one-shot attempt.
			for (uint8_t offset = 0U; offset < 2U; ++offset)
			{
				const uint8_t port = next_startup_port_ + offset;
				if (manual_off_latched_[portIndex(port)]) { continue; }
				const auto current = btt6030_[deviceIndexForPort(port)].snapshot(
					channelForPort(port));
				if (current.requested_output !=
				    nsLunaPLC::nsDevice::ecBtt6030OutputState::enabled)
				{ (void)setPortPower(port,
					nsLunaPLC::nsDevice::ecBtt6030OutputState::enabled); }
			}
			if (next_startup_port_ + 1U < last_automatic_port)
			{
				next_startup_port_ += 2U;
				startup_state_ = ecStartupState::wait_for_next_pair;
			}
			else { startup_state_ = ecStartupState::final_stabilization; }
			startup_deadline_ms_ = now_ms + inter_pair_delay_ms;
			return;
		}
		startup_state_ = ecStartupState::complete;
		for (auto& sensor : nox_sensors_) { sensor.requestDewPointRelease(true); }
	}

	bool monitorSnapshot(
		uint8_t port, uint32_t now_ms,
		nsL260009::sL260009MonitorSnapshot& result) const noexcept override
	{
		if (port < first_port || port > last_port) { return false; }
		const std::size_t index = portIndex(port);
		const auto power = btt6030_[deviceIndexForPort(port)].snapshot(channelForPort(port));
		const auto nox = nox_sensors_[index].snapshot();
		const auto& thermo = thermocouple_receivers_[index].snapshot();
		result = {};
		result.port = port;
		result.sensor_state = static_cast<uint8_t>(nox.status);
		if (power.requested_output == nsLunaPLC::nsDevice::ecBtt6030OutputState::enabled)
		{ result.flags |= nsL260009::MonitorSensorFlag::powered; }
		if (nox.communication_present)
		{ result.flags |= nsL260009::MonitorSensorFlag::can_communication; }
		if (thermo.valid && scaleTenths(thermo.measurement_temperature_c, false,
			result.temperature_tenths_c))
		{ result.flags |= nsL260009::MonitorSensorFlag::temperature_valid; }
		bool values_valid = nox.values_valid &&
			(nox.status == nsLunaPLC::nsDevice::ecMotortechNoxStatus::operating);
		if (values_valid)
		{
			values_valid = scaleTenths(nox.oxygen_percent, true,
				result.oxygen_tenths_percent) &&
				scaleTenths(nox.nox_ppm, true, result.nox_tenths_ppm);
		}
		if (values_valid)
		{ result.flags |= nsL260009::MonitorSensorFlag::process_values_valid; }
		else
		{
			result.oxygen_tenths_percent = 0;
			result.nox_tenths_ppm = 0;
		}
		if (nox.dewpoint_requested)
		{ result.flags |= nsL260009::MonitorSensorFlag::dewpoint_requested; }
		if (nox.dewpoint_condition_met)
		{ result.flags |= nsL260009::MonitorSensorFlag::dewpoint_condition_met; }
		if (nox.dewpoint_released)
		{ result.flags |= nsL260009::MonitorSensorFlag::dewpoint_released; }
		if (dewpoint_override_enabled_[index])
		{ result.flags |= nsL260009::MonitorSensorFlag::dewpoint_override; }
		if (nox.status == nsLunaPLC::nsDevice::ecMotortechNoxStatus::malfunction)
		{ result.flags |= nsL260009::MonitorSensorFlag::malfunction; }
		if (thermo.valid) { result.thermocouple_age_ms = saturatedAge(now_ms, thermo.local_receive_ms); }
		if (nox.data1_received) { result.can_age_ms = saturatedAge(now_ms, nox.last_receive_ms); }
		result.accepted_can_frames = nox_sensors_[index].diagnostics().accepted_data1;
		result.report_status_bits = static_cast<uint8_t>(
			(nox.power_status & 0x03U) |
			((nox.heater_temperature_status & 0x03U) << 2U) |
			((nox.nox_status & 0x03U) << 4U) |
			((nox.oxygen_status & 0x03U) << 6U));
		return true;
	}

	bool monitorCanSnapshot(
		uint8_t bus, nsL260009::sL260009MonitorCanSnapshot& result) const noexcept override
	{
		if (bus >= nox_bus_count) { return false; }
		const auto diagnostics = nox_buses_[bus].diagnostics();
		result = {};
		result.bus = bus;
		result.state = static_cast<uint8_t>(diagnostics.state);
		result.transmit_error_counter = diagnostics.transmit_error_counter;
		result.receive_error_counter = diagnostics.receive_error_counter;
		result.received_frames = diagnostics.received_frames;
		result.receive_drops = diagnostics.receive_drops;
		result.transmitted_drw_frames = diagnostics.transmitted_drw_frames;
		result.transmit_errors = diagnostics.transmit_errors;
		result.tx_pending = diagnostics.tx_pending;
		result.recovery_state = diagnostics.recovery_state;
		result.pending_age_ms = diagnostics.pending_age_ms;
		result.maximum_pending_ms = diagnostics.maximum_pending_ms;
		result.recovery_count = diagnostics.recovery_count;
		result.recovery_errors = diagnostics.recovery_errors;
		result.ack_errors = diagnostics.ack_errors;
		result.last_tx_error = diagnostics.last_tx_error;
		result.recovery_max_us = diagnostics.recovery_max_us;
		result.last_recovery_error = diagnostics.last_recovery_error;
		result.recovery_tx_counter = diagnostics.recovery_tx_counter;
		result.recovery_rx_counter = diagnostics.recovery_rx_counter;
		return true;
	}

public:
	/** Sensor-master policy: remove all switched sensor supplies. CAN drains,
	 * Input/Output measurement and system services continue; normal startup and
	 * monitor mutation processing are suppressed outside MainLoop. */
	bool maintainStopped() noexcept {
		bool ok = true;
		for (uint8_t port = first_port; port <= last_port; ++port) {
			if (!setPortPower(port, nsLunaPLC::nsDevice::ecBtt6030OutputState::disabled)) ok = false;
		}
		return ok;
	}
	cSPS() noexcept
		: cvCycleCallback(ecSchedulerTaskId::l260009_e31b_application)
	{
	}

	void setup(cLuna* _luna)
	{
		this->luna = _luna;
		nsL260009::setupDewpointSettings(dewpoint_settings_);

		/*
		 * LPUART0 is the canonical, independently booked debug byte channel. The
		 * 8 KiB TX ring absorbs bounded monitor frames and diagnostic bursts
		 * while the UART drains
		 * at 115200 bit/s. It deliberately shares no state, framing or callback
		 * with the LPUART8 DeSAB transport.
		 */
		const auto debug_registration = this->luna->registerDevice(
		    "/dev/uart/0", this->uart_debug, this->luna_debug_dev, 0U);
		if (!debug_registration.succeeded() ||
		    this->uart_debug->book({115200U, LUNA_DEBUG_UART_RX_RING_BYTES,
		                            LUNA_DEBUG_UART_TX_RING_BYTES, true}, nullptr) !=
		        nsLunaPLC::nsCommunicationBuffer::ecUARTResult::ok)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			    "LPUART0 debug registration/booking failed", 0, 0);
		}
		nsLunaPLC::nsMonitor::sLunaMonitorConfig monitor_config{};
		monitor_config.service_capacity = 8U;
		monitor_config.maximum_payload = 512U;
		monitor_config.rx_bytes_per_tick = 32U;
		monitor_config.rx_capacity = LUNA_DEBUG_UART_RX_RING_BYTES;
		monitor_config.rx_pause_threshold = 768U;
		monitor_config.control_tx_reserve = 24U;
		monitor_config.inter_byte_timeout_ms = 100U;
		monitor_config.client_timeout_ms = 3000U;
		monitor_config.timing_counter = []() noexcept -> uint32_t {
			return static_cast<uint32_t>(timing_counter_get());
		};
		nsLunaPLC::nsMonitor::sLunaMonitorSystemSetup monitor_setup{};
		monitor_setup.identity = {
			nsLunaProjectIdentity::l260009_e31b, LUNA_ID, nsL260009BuildInfo::build_id, LUNA_FIRMWARE_VERSION};
		monitor_setup.resource_provider = &cSPS::monitorResources;
		monitor_setup.resource_context = this;
		monitor_setup.target_session_id =
			k_cycle_get_32() ^ static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this)) ^
			(nsLunaPLC::retainedFatalSnapshot().boot_sequence * 0x9E3779B9U);
		if (monitor_setup.target_session_id == 0U) { monitor_setup.target_session_id = 1U; }
		monitor_setup.memory_provider = &cSPS::monitorMemorySnapshot;
		monitor_setup.memory_context = this;
		if (!this->luna->configureMonitor(*this->uart_debug, monitor_config, monitor_setup) ||
		    !this->monitor_service_.setup(*this, this->luna->monitorManager()) ||
		    this->luna->registerMonitorService(this->monitor_service_) !=
		        nsLunaPLC::nsMonitor::ecLunaMonitorRegistrationResult::ok)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			    "Luna Monitor setup/registration failed", 0, 0);
		}
		LOG_INF("BUILD L260009_V10-E31B firmware=%s compiled=%s",
			LUNA_FIRMWARE_VERSION, nsL260009BuildInfo::compile_timestamp);

		if (!this->luna->configureWatchdog(LUNA_WATCHDOG_TIMEOUT_MS))
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
			    "SWT watchdog setup failed", 0, 0);
		}

		const std::array<nsLunaPLC::nsDevice::sBtt6030Setup, 4U> btt_setup{{
			BTT6030_SETUP_FROM_DT(DT_NODELABEL(btt6030_u33)),
			BTT6030_SETUP_FROM_DT(DT_NODELABEL(btt6030_u37)),
			BTT6030_SETUP_FROM_DT(DT_NODELABEL(btt6030_u41)),
			BTT6030_SETUP_FROM_DT(DT_NODELABEL(btt6030_u45)),
		}};
		for (std::size_t index = 0U; index < this->btt6030_.size(); ++index)
		{
			const auto result = this->btt6030_[index].setup(btt_setup[index]);
			if (result != nsLunaPLC::nsDevice::ecBtt6030Result::ok)
			{
				for (auto& device : this->btt6030_)
				{
					(void)device.disableAll();
				}
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"BTT6030 setup failed", static_cast<int>(index),
					static_cast<int>(result));
			}
		}
		if ((LUNA_BTT6030_ADC_MEASUREMENT_ENABLED != 0) &&
		    (this->btt6030_measurement_.setup(
				this->btt6030_.data(), this->btt6030_.size()) !=
		     nsLunaPLC::nsDevice::ecBtt6030Result::ok))
		{
			for (auto& device : this->btt6030_)
			{
				(void)device.disableAll();
			}
			this->luna->handleSystemMessage(
				ecSystemMessageCode::device_required_setup_fatal,
				"BTT6030 measurement coordinator setup failed", 0, 0);
		}
		if (LUNA_BTT6030_ADC_MEASUREMENT_ENABLED == 0)
		{
			LOG_WRN("BTT ADC acquisition disabled; IS pads disconnected");
		}
		if (LUNA_BTT6030_DIAGNOSTICS_ENABLED == 0)
		{
			LOG_WRN("BTT DEN disabled; DEN pads use input pulldown");
		}
		for (std::size_t index = 0U; index < nox_sensor_count; ++index)
		{
			const uint8_t port = static_cast<uint8_t>(index + 2U);
			/* The cable maps the sensor code input to board connector pin 2. The
			 * real hardware test established the connector mapping unambiguously:
			 * even ports use source 0x52 and odd ports use source 0x51. Keep this
			 * physical-port fact here rather than inferring it from the schematic's
			 * earlier, reversed CODE-pin interpretation. */
			const uint8_t address = ((port & 1U) == 0U) ? 0x52U : 0x51U;
			if (!this->nox_sensors_[index].setup(port, address))
			{
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"NOx sensor object setup failed", port, address);
			}
		}
		for (std::size_t bus = 0U; bus < nox_bus_count; ++bus)
		{
			/* cMotortechNoxCanBus stores protocol role 0x51 before 0x52 because
			 * the DPE telegram encodes those roles in distinct bit fields. Physical
			 * port order is the reverse, hence the explicit argument order. */
			if (!this->nox_buses_[bus].setup(*this->nox_can_devices_[bus],
					this->nox_sensors_[bus * 2U + 1U],
					this->nox_sensors_[bus * 2U], static_cast<uint16_t>(bus * 500U)))
			{
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"NOx CAN bus setup failed", static_cast<int>(bus), 0);
			}
		}

		/*
		 * Select receive mode before any UART is enabled. DE and active-low /RE
		 * share one net, so GPIO inactive simultaneously disables line driving
		 * and enables RO. Port 3's PTD16 is deliberately treated as GPIO rather
		 * than LPUART2_RTS: hardware flow-control polarity is not the transceiver
		 * ownership policy for this receive-only legacy link.
		 */
		for (std::size_t index = 0U; index < thermocouple_port_count; ++index)
		{
			const gpio_dt_spec& direction = this->thermocouple_direction_gpios_[index];
			if (!gpio_is_ready_dt(&direction) ||
			    (gpio_pin_configure_dt(&direction, GPIO_OUTPUT_INACTIVE) != 0))
			{
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"Thermocouple RS485 direction GPIO setup failed",
					static_cast<int>(index + 2U), 0);
			}

			const auto registration = this->luna->registerDevice(
				this->thermocouple_uart_paths_[index],
				this->thermocouple_uarts_[index],
				this->thermocouple_uart_devices_[index],
				this->thermocouple_uart_instances_[index]);
			nsLunaPLC::nsDevice::sL260007ThermocoupleConfig receiver_config{};
			/* A port is visited every 80 ms. A one-hertz packet can therefore be
			 * observed with alternating queue delays (typically about 0/40 ms).
			 * Include the complete scheduling quantization plus margin when comparing
			 * remote XT with local processing time; larger clock jumps remain visible. */
			receiver_config.clock_interval_tolerance_ms = 120U;
			if (!registration.succeeded() ||
			    (this->thermocouple_uarts_[index]->book(
					{115200U, LUNA_THERMOCOUPLE_UART_RX_RING_BYTES,
					 LUNA_THERMOCOUPLE_UART_TX_RING_BYTES, true}) !=
			     nsLunaPLC::nsCommunicationBuffer::ecUARTResult::ok) ||
			    !this->thermocouple_receivers_[index].setup(
					*this->thermocouple_uarts_[index], receiver_config))
			{
				/* A noisy or disconnected logging sensor must not cause a runtime
				 * FATAL. Setup failure is different: an unusable declared board UART
				 * means the firmware/hardware description itself is inconsistent. */
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"Thermocouple UART registration/booking failed",
					static_cast<int>(index + 2U),
					static_cast<int>(this->thermocouple_uart_instances_[index]));
			}
		}
		const auto desab_registration = this->luna->registerDevice(
		    "/dev/uart/8", this->uart_desab, this->luna_desab_dev, 8U);
		if (!desab_registration.succeeded() ||
		    this->uart_desab->book({115200U, nsDeSAB::config::uart_rx_ring_bytes,
		                            nsDeSAB::config::uart_tx_ring_bytes, true}, this->luna) !=
		        nsLunaPLC::nsCommunicationBuffer::ecUARTResult::ok)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
			    "LPUART8 registration/booking failed", 0, 0);
		}

		const nsDeSAB::sLunaNetSetup network_setup{
		    LUNA_DESAB_LOCAL_NET_ID,
		    nsDeSAB::config::peer_capacity,
		    nsDeSAB::config::route_capacity,
		    nsDeSAB::config::service_capacity,
		    nsDeSAB::config::address_token_capacity,
		    nsDeSAB::config::transport_capacity,
		    nsDeSAB::config::tx_pool_capacity,
		    nsDeSAB::config::control_tx_reserve,
		    nsDeSAB::ecDeSABOperationalErrorPolicy::aggregate_peer_unavailability};
		if (this->luna->networkContainer().createNetwork(
		        "main", network_setup, this->main_network) != nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->createTransport(
		        this->desab_transport, *this->uart_desab, 8U,
		        nsDeSAB::config::transport_decoded_frame_bytes, this->luna) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->addPeer("m4", LUNA_DESAB_PEER_NET_ID) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->addRoute(LUNA_DESAB_PEER_NET_ID, *this->desab_transport) !=
		        nsDeSAB::ecLunaNetResult::ok ||
		    this->main_network->createAddressToken(
		        "m4", nsL260009Status::desab_port, this->status_destination) !=
		        nsDeSAB::ecLunaNetResult::ok)
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::desab_setup_fatal,
			    "Static E31B DeSAB topology setup failed", 0, 0);
		}
		
//		const struct device *luna_uart3_debug_dev 	= DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
		
//		this->adc_thermocouple 		= new nsSPS::cADC_MCU_Channel(0, adc_thermo, 1000); 
//		this->adc_system_voltage 	= new nsSPS::cADC_MCU_Channel(0, adc_system, 1000); 
//		this->adc_temp 				= new nsSPS::cADC_MCU_Channel(0, adc_temp, 1000); 
//		this->adc_thermocouple->setup();
		
//		this->tmp117  				= new nsSPS::cI2C_TMP117(i2c, 0x48, 1000);
		
/*		if (!gpio_is_ready_dt(&this->thermo_shdn))
		{
		    LOG_ERR("GPIO Treiber ist nicht bereit");
		} //*/

		const std::array<const gpio_dt_spec*, 4U> leds{{
			&this->led_status, &this->led_info, &this->led_power, &this->led_error,
		}};
		for (std::size_t index = 0U; index < leds.size(); ++index)
		{
			if (!gpio_is_ready_dt(leds[index]))
			{
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"Application LED GPIO not ready", static_cast<int>(index), 0);
			}
		}
		const std::array<int, 4U> led_initial_states{{
			GPIO_OUTPUT_ACTIVE,   /* STATUS blinks in phase with POWER during startup. */
			GPIO_OUTPUT_INACTIVE, /* INFO only indicates successful OFF-to-ON events. */
			GPIO_OUTPUT_ACTIVE,   /* POWER heartbeat starts immediately. */
			GPIO_OUTPUT_INACTIVE, /* ERROR has no periodic application indication. */
		}};
		for (std::size_t index = 0U; index < leds.size(); ++index)
		{
			const int result = gpio_pin_configure_dt(leds[index], led_initial_states[index]);
			if (result != 0)
			{
				this->luna->handleSystemMessage(
					ecSystemMessageCode::device_required_setup_fatal,
					"Application LED configure failed", static_cast<int>(index), result);
			}
		}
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
		
		this->luna->scheduleManager.config_mcu(
			LunaPLC_1kHz_timer,
			nsLunaPLC::ecTimerMode::PERIODIC_RELOAD
		);
		if (!nsLunaPLC::nsLogging::attach(
				this->luna->monitorLoggingService(), *this->uart_debug))
		{
			this->luna->handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
				"Luna Monitor logging backend attach failed", 0, 0);
		}
	}
	
	void onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override
	{
		if (cycle_slot == ecTaskQueue::processing && callback_id >= 20U &&
		    callback_id < 20U + nox_bus_count)
		{
			/* Each controller drain is a separate bounded cooperative section.
			 * The scheduler can therefore return to the current FastRun tick
			 * between busy CAN controllers instead of holding all four queues in
			 * one indivisible application callback. */
			this->nox_buses_[callback_id - 20U].process(
				static_cast<uint32_t>(this->luna->ms()));
            const auto d = this->nox_buses_[callback_id - 20U].diagnostics();
            nsLunaPLC::cacheFatalCan(callback_id - 20U, d.received_frames,
                d.receive_drops, d.transmitted_drw_frames, d.transmit_errors);
			return;
		}
		if (cycle_slot == ecTaskQueue::input)
		{
			/* Synchronous ADC completion makes the coordinator's raw buffer wholly
			 * owned by the completed Input phase before Output can inspect it. */
			if ((LUNA_BTT6030_ADC_MEASUREMENT_ENABLED != 0) &&
			    (this->btt6030_measurement_.inputPhase() !=
			    nsLunaPLC::nsDevice::ecBtt6030Result::ok)
			   )
			{
				++this->btt_input_errors;
			}
		}
		else if (cycle_slot == ecTaskQueue::output)
		{
			if (LUNA_BTT6030_ADC_MEASUREMENT_ENABLED != 0)
			{
				this->btt6030_measurement_.outputPhase();
			}
		}
		else if(cycle_slot == ecTaskQueue::processing)
		{
			if (this->luna->operatingProgram() != ecOperatingProgram::main_loop) { return; }
			uint32_t now = static_cast<uint32_t>(this->luna->ms());
#if LUNA_E31B_PANIC_TEST == 1
            if (now >= 5000U)
            { this->luna->handleSystemMessage(ecSystemMessageCode::scheduler_invalid_state_fatal,
                "Qualification: controlled binary panic", 0x504954, 1); }
#elif LUNA_E31B_PANIC_TEST == 2
            if (now >= 5000U) { k_panic(); }
#endif
			this->processMonitorCommands();
			now = static_cast<uint32_t>(this->luna->ms()); // EEPROM may have yielded for programming.
			this->processStartup(now);
			this->processM4LinkHealth();
			this->processNox(now);
			this->processLeds(now);
			this->monitor_service_.process(now);
			if (deadlineReached(now, this->next_thermocouple_process_ms))
			{
				this->next_thermocouple_process_ms = now + 10U;
				this->thermocouple_receivers_[this->next_thermocouple_index].process(now);
				this->next_thermocouple_index =
					(this->next_thermocouple_index + 1U) % this->thermocouple_receivers_.size();
			}
			if (deadlineReached(now, this->next_desab_batch_ms_))
			{
				if (this->next_desab_batch_index_ == 3U)
				{
					this->sendSensorStateBatch();
				}
				else
				{
					const auto kind = static_cast<nsL260009Status::ecBatchKind>(
						this->next_desab_batch_index_ + 1U);
					this->sendSensorBatch(kind, now);
				}
				this->advanceSensorBatchSchedule();
			}
		}
	}//void
};//class		 
		 
class cLunaApp : public nsLunaPLC::cLuna
{
public: 
	cSPS			sps;
	ecShutdownResult Shutdown() noexcept override
	{ return sps.maintainStopped() ? ecShutdownResult::complete : ecShutdownResult::failed; }
	ecShutdownResult EmergencyStop() noexcept override { return Shutdown(); }
	bool MaintainSafe() noexcept override { return sps.maintainStopped(); }

	void board_setup() override
	{
		this->sps.setup(this);
		this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::input, &this->sps, 50, 1U);
		for (uint32_t bus = 0U; bus < 4U; ++bus)
		{
			this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::processing,
				&this->sps, static_cast<uint8_t>(46U + bus), 20U + bus, 300U);
		}
		this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::processing, &this->sps, 50, 2U);
		this->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::output, &this->sps, 50, 3U);
	}
};

cLunaApp LunaPLC_App;

int main()
{
	LunaPLC_App.start();

	/* Returning from the owning scheduler is itself an invalid runtime state.
	 * Re-enter the same central FATAL policy instead of creating a second,
	 * undocumented permanent halt loop in the application. */
	k_panic();
	CODE_UNREACHABLE;
}
