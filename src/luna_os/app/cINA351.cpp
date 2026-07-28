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
	  nsLunaRTOS::nsSPS::cADC_MCU_Channel *_analog_out
   )
{
	this->pin_shdn = _pin_shdn;
	this->pin_cal = _pin_cal;
	this->pin_gs = _pin_gs;
	
	this->analog_out = _analog_out;

	//Stelle den Verstärker auf 50-fach
	this->set_amplification(true);
	
	//aktiviere die Kalibrierungsmessung
//	gpio_pin_set_dt(this->pin_cal, 1);
//	this->calibrating = true;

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

void cINA351::set_calibration(bool activ)
{
	if(activ)
	{
		gpio_pin_set_dt(this->pin_cal, 1);
		this->calibrating = true;
	}
	else
	{
		gpio_pin_set_dt(this->pin_cal, 0);
		this->cal = this->signal.value;
		this->calibrating = false;
	}
}

void cINA351::tick()
{
	if(this->analog_out->hasNewValue())	
	{
		this->signal = this->analog_out->get_value();
			
		// neue kalibration ist nötig, aktiviere kalibrierung
		gpio_pin_set_dt(this->pin_cal, 1);
	}
}

float cINA351::get_value() const
{
	return ((this->signal.value - this->cal) / this->gain);
}