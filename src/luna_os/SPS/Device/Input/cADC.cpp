/*
 * cADC.cpp
 *
 *  Created on: 23.06.2026
 *      Author: skoda
 */

#include <zephyr/kernel.h>

#include <new>
 
#include "luna_os/SPS/Device/Input/cADC.h"
#include "luna_os/cLuna.hpp"
#include "zephyr/logging/log.h"

LOG_MODULE_REGISTER(LunaRTOS_cADC, LOG_LEVEL_DBG); 

#if defined(ADC_CONTROLLER_COUNT) && (ADC_CONTROLLER_COUNT > 0)

namespace nsLunaPLC
{
	extern cLuna *sgLuna;
	
	namespace nsSPS
	{
		cADC_Manager *adc_manager = nullptr;
	}
}
 
nsLunaPLC::nsSPS::cADC_MCU_Channel::cADC_MCU_Channel(uint8_t adc_convert_nr, const struct adc_dt_spec &adc, uint16_t avarage_buffer) 
										: zephyr_adc_channel(adc)
{
	if(adc_manager == nullptr) adc_manager = new cADC_Manager();
	adc_manager->add_adc_channel(adc_convert_nr, this);
	
	
	if (!adc_is_ready_dt(&this->zephyr_adc_channel))
	{
	    sgLuna->handleSystemMessage(ecSystemMessageCode::luna_sps_input_adc_adc_channel_not_ready, "Thermo ADC not ready\n", 0, 0);
	    return;
	}

	int ret = adc_channel_setup_dt(&this->zephyr_adc_channel);
	if (ret != 0)
	{
	    sgLuna->handleSystemMessage(ecSystemMessageCode::luna_sps_input_adc_adc_channel_setup_faild, "Thermo ADC channel setup failed\n", ret, 0);
	    return;
	}
	
	this->setAveragingSamples(avarage_buffer);
}

uint8_t i = 0;

bool nsLunaPLC::nsSPS::cADC_MCU_Channel::addRawSample(uint16_t raw_value)
{
    this->latest_raw_value = raw_value;

    const uint64_t x = static_cast<uint64_t>(raw_value);

    this->averaging_sum += x;
    this->averaging_sum_square += x * x;
    this->averaging_counter++;

    if(this->averaging_counter < this->averaging_target)
        return false;

    this->calculateAveragingResult();

    this->averaging_counter = 0u;
    this->averaging_sum = 0u;
    this->averaging_sum_square = 0u;

    this->averaged_value_valid = true;
	this->averaged_value_updated = true;;

    return true;
}

void nsLunaPLC::nsSPS::cADC_MCU_Channel::calculateAveragingResult()
{
    const uint64_t n = static_cast<uint64_t>(this->averaging_counter);

    /*
     * Rounded integer mean:
     *
     * mean = sum / n
     */
    const uint64_t mean =
        (this->averaging_sum + (n / 2u)) / n;

    this->averaged_raw_value = static_cast<uint16_t>(mean);

    /*
     * Population variance:
     *
     * variance = E[x²] - E[x]²
     *
     * Integer-stable form:
     *
     * variance = (n * sum_square - sum * sum) / (n * n)
     *
     * For n <= 60000 and uint16_t raw values this fits into uint64_t.
     */
    const uint64_t variance_numerator =
        (n * this->averaging_sum_square) -
        (this->averaging_sum * this->averaging_sum);

    const uint64_t variance_denominator = n * n;

    const uint64_t variance =
        (variance_numerator + (variance_denominator / 2u)) /
        variance_denominator;

    this->raw_variance = static_cast<uint32_t>(variance);
}			


void nsLunaPLC::nsSPS::cADC_MCU_Channel::setup()
{
	adc_manager->setup();
}

void nsLunaPLC::nsSPS::cADC_MCU_Channel::setAveragingSamples(uint32_t samples)
{
    if(samples == 0u)
        samples = 1u;

    if(samples > max_averaging_samples)
        samples = max_averaging_samples;

    this->averaging_target = samples;

    this->resetAveraging();
}


/* ************************************************************************** */
/*                                                                            */
/*               M A N A G E R                                                */
/*                                                                            */
/* ************************************************************************** */


void nsLunaPLC::nsSPS::cADC_Manager::add_adc_channel(uint8_t adc_convert_nr, cADC_MCU_Channel *adc_channel)
{
	if(adc_channel == nullptr)
	    return;

	if(adc_convert_nr >= ADC_CONTROLLER_COUNT)
	    return;

	const uint8_t new_channel_id =
	    adc_channel->getZephyrADCChannel().channel_id;

	cADC_MCU_Channel **insert_position =
	    &this->adc_channel_list[adc_convert_nr];

	while((*insert_position != nullptr) &&
	      ((*insert_position)->getZephyrADCChannel().channel_id < new_channel_id))
	{
	    insert_position = &((*insert_position)->next_element);
	}

	if((*insert_position != nullptr) &&
	   ((*insert_position)->getZephyrADCChannel().channel_id == new_channel_id))
	{
	    /*
	     * Same Zephyr channel_id registered twice for this ADC controller.
	     * This is a setup/configuration error.
	     */
	    return;
	}

	adc_channel->next_element = *insert_position;
	*insert_position = adc_channel;
}

void nsLunaPLC::nsSPS::cADC_Manager::copyRawValuesToChannels(uint8_t adc_convert_nr)
{
    cADC_MCU_Channel *channel = this->adc_channel_list[adc_convert_nr];

    while(channel != nullptr)
    {
        channel->setRawValue(
            this->raw_buffer[adc_convert_nr][channel->getBufferIndex()]
        );
		channel->addRawSample(
		    static_cast<uint16_t>(
		        this->raw_buffer[adc_convert_nr][channel->getBufferIndex()]
		    )
		);

        channel = channel->next_element;
    }
}


void nsLunaPLC::nsSPS::cADC_Manager::processADCController(uint8_t adc_convert_nr)
{
    if(this->controller_enabled[adc_convert_nr] == false)
	{
        return;
	}
	
	/*
	 * Step 1:
	 * If a conversion was started in the previous cycle,
	 * it must be finished now.
	 */
	if(this->conversion_running[adc_convert_nr] == true)
	{
	    unsigned int signaled = 0;
	    int result = 0;

	    k_poll_signal_check(
	        &this->signal[adc_convert_nr],
	        &signaled,
	        &result
	    );

	    if(signaled == 0)
	    {
	        /*
	         * ADC did not finish within one Luna cycle.
	         * This is a configuration/design error.
	         */
			 //sgLuna->handleSystemMessage(ecSystemMessageCode::luna_sps_input_adc_adc_timer_overrun, "The ADC-Timer has been overrun. Snapshot not taken this time, working with old data.\n", signaled, 0);
			 LOG_WRN("The ADC-Timer-overrun");
			 return;
	        
			 //k_fatal_halt(K_ERR_KERNEL_PANIC);
	    }

	    this->conversion_running[adc_convert_nr] = false;

	    if(result != 0)
	    {
	        /*
	         * ADC driver reported an error.
	         */
	        k_fatal_halt(K_ERR_KERNEL_PANIC);
	    }

	    this->copyRawValuesToChannels(adc_convert_nr);
	}

	/*
	 * Step 2:
	 * Start next conversion for the next 1 ms cycle.
	 */
	k_poll_signal_reset(&this->signal[adc_convert_nr]);

	int err = adc_read_async(
	    this->adc_device[adc_convert_nr],
	    &this->sequence[adc_convert_nr],
	    &this->signal[adc_convert_nr]
	);

	if(err != 0)
	{
	    /*
	     * Could not start ADC conversion.
	     */
	    k_fatal_halt(K_ERR_KERNEL_PANIC);
	}

	this->conversion_running[adc_convert_nr] = true;
}


void nsLunaPLC::nsSPS::cADC_Manager::onTaskManagerCycle(ecTaskQueue cycle_slot, uint32_t callback_id)
{
	ARG_UNUSED(cycle_slot);
	ARG_UNUSED(callback_id);
	
	for(uint8_t adc_convert_nr = 0; adc_convert_nr < ADC_CONTROLLER_COUNT; adc_convert_nr++)
	{
	    this->processADCController(adc_convert_nr);
	}
}

uint8_t nsLunaPLC::nsSPS::cADC_Manager::countChannels(uint8_t adc_convert_nr) const
{
    uint8_t count = 0;

    cADC_MCU_Channel *channel = this->adc_channel_list[adc_convert_nr];

    while(channel != nullptr)
    {
        count++;
        channel = channel->next_element;
    }

    return count;
}

bool nsLunaPLC::nsSPS::cADC_Manager::setup()
{
    bool ret = true;

    for(uint8_t adc_convert_nr = 0; adc_convert_nr < ADC_CONTROLLER_COUNT; adc_convert_nr++)
    {
        uint8_t channel_count = this->countChannels(adc_convert_nr);

        if(channel_count == 0)
            continue;

        this->raw_buffer[adc_convert_nr] =
            new (std::nothrow) int16_t[channel_count];

        if(this->raw_buffer[adc_convert_nr] == nullptr)
        {
            ret = false;
            continue;
        }

        uint32_t channel_mask = 0;
        cADC_MCU_Channel *channel =
            this->adc_channel_list[adc_convert_nr];

        uint8_t buffer_index = 0;

        while(channel != nullptr)
        {
            const struct adc_dt_spec &zephyr_channel =
                channel->getZephyrADCChannel();

            if(!adc_is_ready_dt(&zephyr_channel))
            {
                ret = false;
                break;
            }

            int err = adc_channel_setup_dt(&zephyr_channel);

            if(err != 0)
            {
                ret = false;
                break;
            }

            channel_mask |= BIT(zephyr_channel.channel_id);

            channel->setBufferIndex(buffer_index);
            buffer_index++;

            if(this->adc_device[adc_convert_nr] == nullptr)
            {
                this->adc_device[adc_convert_nr] = zephyr_channel.dev;
            }
            else if(this->adc_device[adc_convert_nr] != zephyr_channel.dev)
            {
                // Dieser adc_convert_nr enthält Kanäle von verschiedenen ADC-Devices.
                // Das darf nicht passieren.
                ret = false;
                break;
            }

            channel = channel->next_element;
        }

        if(ret == false)
            continue;

        k_poll_signal_init(&this->signal[adc_convert_nr]);

        this->sequence[adc_convert_nr].channels = channel_mask;
        this->sequence[adc_convert_nr].buffer = this->raw_buffer[adc_convert_nr];
        this->sequence[adc_convert_nr].buffer_size =
            channel_count * sizeof(this->raw_buffer[adc_convert_nr][0]);

        this->sequence[adc_convert_nr].resolution = 16;
        this->sequence[adc_convert_nr].oversampling = 4;
        this->sequence[adc_convert_nr].calibrate = false;
        this->sequence[adc_convert_nr].options = nullptr;

        this->conversion_running[adc_convert_nr] = false;
        this->controller_enabled[adc_convert_nr] = true;
    }//for

	sgLuna->scheduleManager.createEntry(nsLunaPLC::ecTaskQueue::fast_run, this, 50, 0);
	
    return ret;
}

uint8_t nsLunaPLC::nsSPS::cADC_MCU_Channel::writeAdc2048ValueDecimal(
    char* buffer,
    uint16_t buffer_size,
    uint32_t averaged_raw_value,
    uint8_t decimal_places
)
{
    static constexpr uint32_t pow10_table[5] = {
        1u,
        10u,
        100u,
        1000u,
        10000u
    };

    if ((buffer == nullptr) || (buffer_size == 0u)) {
        return 0u;
    }

    buffer[0] = '\0';

    if (decimal_places > 4u) {
        decimal_places = 4u;
    }

    const uint32_t scale = pow10_table[decimal_places];

    /*
     * Original:
     *   value = averaged_raw_value * 2048 / 65536
     *
     * Simplified:
     *   value = averaged_raw_value / 32
     *
     * For decimal output:
     *   scaled = round(value * scale)
     *          = round(averaged_raw_value * scale / 32)
     *
     * +16 because divisor is 32, so this performs rounding.
     */
    uint32_t scaled_value =
        static_cast<uint32_t>(
            ((static_cast<uint64_t>(averaged_raw_value) * scale) + 16u) / 32u
        );

    uint32_t integer_part = scaled_value / scale;
    uint32_t decimal_part = scaled_value % scale;

    char* out = buffer;
    uint16_t remaining = buffer_size;

    auto putChar = [&](char c) -> bool {
        if (remaining <= 1u) {
            buffer[0] = '\0';
            return false;
        }

        *out = c;
        out++;
        remaining--;
        return true;
    };

    /*
     * Integer part.
     */
    char digits[10];
    uint8_t digit_count = 0u;

    do {
        digits[digit_count] =
            static_cast<char>('0' + static_cast<uint8_t>(integer_part % 10u));

        digit_count++;
        integer_part /= 10u;
    } while ((integer_part > 0u) && (digit_count < sizeof(digits)));

    while (digit_count > 0u) {
        digit_count--;

        if (!putChar(digits[digit_count])) {
            return 0u;
        }
    }

    /*
     * Decimal part.
     */
    if (decimal_places > 0u) {
        if (!putChar(',')) {
            return 0u;
        }

        uint32_t divisor = scale / 10u;

        for (uint8_t i = 0u; i < decimal_places; i++) {
            const uint8_t digit =
                static_cast<uint8_t>(decimal_part / divisor);

            if (!putChar(static_cast<char>('0' + digit))) {
                return 0u;
            }

            decimal_part %= divisor;
            divisor /= 10u;
        }
    }

    *out = '\0';

    return static_cast<uint8_t>(out - buffer);
}

#endif

