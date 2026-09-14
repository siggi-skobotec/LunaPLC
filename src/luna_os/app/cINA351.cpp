/*
 * cINA351.cpp
 *
 *  Created on: 01.07.2026
 *      Author: skoda
 */


#include <zephyr/logging/log.h>

#include "luna_os/app/cINA351.hpp"
#include "zephyr/drivers/counter.h"

LOG_MODULE_REGISTER(LunaRTOS_cINA351, LOG_LEVEL_DBG); 

void cINA351::setup(
      const struct gpio_dt_spec *_pin_shdn,
	  const struct gpio_dt_spec *_pin_cal,
	  const struct gpio_dt_spec *_pin_gs,
	  nsLunaPLC::nsSPS::cADC_MCU_Channel *_analog_out
   )
{
	this->pin_shdn = _pin_shdn;
	this->pin_cal = _pin_cal;
	this->pin_gs = _pin_gs;
	
	this->analog_out = _analog_out;

	//Stelle den Verstärker auf 50-fach
	this->set_amplification(true);
	

	this->cal = 274.0f;
}   

void cINA351::set_amplification(bool high)
{
	if(high)
	{
		//Aktiviere den Messverstärker
		gpio_pin_set_dt(this->pin_gs, 1);
		this->gain = 50;
	}
	else
	{
		gpio_pin_set_dt(this->pin_gs, 0);
		this->gain = 30;
	}
}

void cINA351::tick()
{
	if(this->analog_out->hasNewValue())	
	{
		this->signal = this->analog_out->get_value();
			
		// The application monitor owns CAL; sampling never changes the zero.
	}
}

float cINA351::get_value() const
{
	return ((this->signal.value - this->cal) / this->gain);
}
