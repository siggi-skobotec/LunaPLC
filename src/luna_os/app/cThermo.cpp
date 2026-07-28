/*
 * cThermo.cpp
 *
 *  Created on: 22.05.2026
 *      Author: skoda
 */


#include <zephyr/drivers/adc.h>
#include <zephyr/sys/printk.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/adc.h>

#include "cThermo.hpp"
 
LOG_MODULE_REGISTER(thermo, LOG_LEVEL_DBG); 
 
void nsLunaRTOS::cThermo::init( const struct gpio_dt_spec shdn,
	                            const struct gpio_dt_spec cal,
     	                        const struct gpio_dt_spec gs,
	                            const struct adc_dt_spec  adc)
{
	this->pin_shdn 		= shdn;
	this->pin_cal  		= cal;
	this->pin_gs   		= gs;
	this->adc_channel   = adc;
	this->adc_raw       = 0;
	this->adc_mv        = 0;
}

 void nsLunaRTOS::cThermo::setup()
 {
	int ret;

    // SHDN = HIGH (INA351 aktiv)
	gpio_pin_configure_dt(&pin_shdn, GPIO_OUTPUT_ACTIVE);
    gpio_pin_set_dt(&pin_shdn, 1);

    // CAL = LOW (Normalbetrieb)
    gpio_pin_configure_dt(&pin_cal, GPIO_OUTPUT_INACTIVE);
    gpio_pin_set_dt(&pin_cal, 0);

	// GS = LOW (Gain-Select)
    gpio_pin_configure_dt(&pin_gs, GPIO_OUTPUT_INACTIVE);
    gpio_pin_set_dt(&pin_gs, 0);

    // ADC Setup
    if (!adc_is_ready_dt(&adc_channel))
    {
        printk("Thermo ADC not ready\n");
        return;
    }

    ret = adc_channel_setup_dt(&adc_channel);
    if (ret != 0)
    {
        printk("Thermo ADC channel setup failed: %d\n", ret);
        return;
    }

	adc_sequence_init_dt(&adc_channel, &adc_seq);
    adc_seq.buffer      = &adc_raw;
    adc_seq.buffer_size = sizeof(adc_raw);
	
	printk("Thermo setup ok\n"); 
}

 void nsLunaRTOS::cThermo::measure()
 {
	int ret = adc_read_dt(&adc_channel, &adc_seq);
    if (ret != 0)
    {
        printk("Thermo ADC read failed: %d\n", ret);
        return;
    }
	
	this->adc_mv = this->adc_raw;
	adc_raw_to_millivolts_dt(&adc_channel,  &adc_mv);
 }
 
 float nsLunaRTOS::cThermo::get_volt()
 {
	float volt = static_cast<float>(this->adc_raw) / 20000.0f;
	return volt;
 }

