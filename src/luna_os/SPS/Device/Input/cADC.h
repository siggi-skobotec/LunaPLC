/*
 * cADC.h
 *
 *  Created on: 23.06.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_SPS_DEVICE_INPUT_CADC_H_
#define LUNA_OS_SPS_DEVICE_INPUT_CADC_H_

#include "luna_os/core/cTaskManager.hpp"
#include "mcu_parameter.h"

#include <cmath>
#include <zephyr/drivers/adc.h>


namespace nsLunaPLC
{
	namespace nsSPS
	{
		class cAnalog_value
		{
		public:
			float value;
			float error;

			cAnalog_value(float value = 0.0f, float error = 0.0f) : value(value), error(error)
			{}
		};		
		
		
		class cADC_MCU_Channel
		{
		private:
			const struct adc_dt_spec   &zephyr_adc_channel;
			
			static constexpr uint32_t max_averaging_samples = 60'000u;
			
			uint8_t buffer_index = 0;

			uint16_t latest_raw_value = 0u;

			uint32_t averaging_target = 100u;
			uint32_t averaging_counter = 0u;

			uint64_t averaging_sum = 0u;
			uint64_t averaging_sum_square = 0u;

			uint16_t averaged_raw_value = 0u;
			uint32_t raw_variance = 0u;
			
			uint16_t raw_value = 0u;

			bool averaged_value_valid = false;
			bool averaged_value_updated = false;

			void calculateAveragingResult();
			
									
			uint8_t writeAdc2048ValueDecimal(
			    char* buffer,
			    uint16_t buffer_size,
			    uint32_t averaged_raw_value,
			    uint8_t decimal_places
			);

		public:
			cADC_MCU_Channel(uint8_t adc_convert_nr, const struct adc_dt_spec &adc, uint16_t buffer);
			 
			struct adc_dt_spec getZephyrADCChannel() { return this->zephyr_adc_channel;};
			
			cADC_MCU_Channel	*next_element = nullptr;
			
			void setAveragingSamples(uint32_t samples);

			void resetAveraging()
			{
			    this->averaging_counter = 0u;
			    this->averaging_sum = 0u;
			    this->averaging_sum_square = 0u;
			    this->averaged_value_valid = false;
			}

			bool addRawSample(uint16_t raw_value);

			uint16_t getLatestRawValue() const
			{
			    return this->latest_raw_value;
			}

			uint16_t getAveragedRawValue() const
			{
			    return this->averaged_raw_value;
			}

			float getAveragedFloatValue()
			{
				this->averaged_value_updated = false;
				return (static_cast<float>(this->averaged_raw_value)*2048.0f/65536.0f);
			}

			uint8_t getAverageString(char* buffer, uint16_t buffer_size, uint8_t decimal_places)
			{
				return this->writeAdc2048ValueDecimal(buffer, buffer_size, this->averaged_raw_value, decimal_places);
			}
			
						
			uint32_t getRawVariance() const
			{
			    return this->raw_variance;
			}

			float getFloatError() const
			{
			    return (static_cast<float>(sqrt(static_cast<double>(this->raw_variance)))*2048.0f/65536.0f);
			}
			
			uint8_t getStringError(char* buffer, uint16_t buffer_size, uint8_t decimal_places)
			{
				return this->writeAdc2048ValueDecimal(buffer, buffer_size, this->raw_variance, decimal_places);
			}

			bool hasAveragedValue() const
			{
			    return this->averaged_value_valid;
			}
			
			bool hasNewValue() const
			{
				return this->averaged_value_updated;
			}
			
			void setBufferIndex(uint8_t index)
			{
			    this->buffer_index = index;
			}

			uint8_t getBufferIndex() const
			{
			    return this->buffer_index;
			}
			
			void setRawValue(uint16_t value)
			{
				this->raw_value = value;
			}
			
			void setup();
			
			void resetValue()
			{
				this->averaged_value_updated = false;
				this->averaged_value_valid = false;

				this->latest_raw_value = 0u;
				this->averaging_counter = 0u;
				this->averaging_sum = 0u;
				this->averaging_sum_square = 0u;
				this->averaged_raw_value = 0u;
			}
			
			cAnalog_value get_value()
			{
				return cAnalog_value(this->getAveragedFloatValue(), this->getFloatError());
			}
			
		};		
		
		class cADC_Manager : public cvCycleCallback
		{
		private:
			cADC_MCU_Channel		*adc_channel_list[ADC_CONTROLLER_COUNT] = {};
			int16_t 				*raw_buffer[ADC_CONTROLLER_COUNT] = {};

			const struct device 	*adc_device[ADC_CONTROLLER_COUNT] = {};			
			
			struct adc_sequence 	 sequence[ADC_CONTROLLER_COUNT] = {};
			struct k_poll_signal 	 signal[ADC_CONTROLLER_COUNT] = {};
			
			bool 					 conversion_running[ADC_CONTROLLER_COUNT] = {};
			bool 					 controller_enabled[ADC_CONTROLLER_COUNT] = {};
			
			uint8_t					 countChannels(uint8_t adc_convert_nr) const;
			
			void					 processADCController(uint8_t adc_convert_nr);
			
			void					 copyRawValuesToChannels(uint8_t adc_convert_nr);

		public:
			cADC_Manager() noexcept
				: cvCycleCallback(ecSchedulerTaskId::adc_manager)
			{
			}

			void 				 	 onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id) override;
			
			void 				 	 add_adc_channel(uint8_t adc_convert_nr, cADC_MCU_Channel *adc_channel);
			
			
			bool					 setup();
		};
	}
}


#endif /* LUNA_OS_SPS_DEVICE_INPUT_CADC_H_ */
