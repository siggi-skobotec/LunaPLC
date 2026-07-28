/*
 * cINA351.hpp
 *
 *  Created on: 01.07.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_APP_CINA351_HPP_
#define LUNA_OS_APP_CINA351_HPP_

#include <cstdint>

#include <zephyr/drivers/gpio.h>

#include "luna_os/SPS/Device/Input/cADC.h"

class cINA351
{
private:
	// GPIO Control Pins
	const struct gpio_dt_spec 	*pin_shdn;
	const struct gpio_dt_spec 	*pin_cal;
	const struct gpio_dt_spec 	*pin_gs;	
	
	nsLunaRTOS::nsSPS::cADC_MCU_Channel
							*analog_out;
							
	bool					 calibrating = false;
 	
	uint16_t				 count_cycles = 0u;
	
	const uint16_t			 calibration_counter = 20;
	
	
public:
	void					 set_amplification(bool high);

	nsLunaRTOS::nsSPS::cAnalog_value
	                         signal;

    uint16_t				 gain = 30;
	
	//nsLunaRTOS::nsSPS::cAnalog_value
	//                         cal;
	float					 cal;

	void					 setup(
			                      const struct gpio_dt_spec *_pin_shdn,
								  const struct gpio_dt_spec *_pin_cal,
								  const struct gpio_dt_spec *_pin_gs,
								  nsLunaRTOS::nsSPS::cADC_MCU_Channel *_analog_out
						     );
						   
	void					 set_calibration(bool activ);
							 
	void 					 tick();
	
	float					 get_value() const;
};


#endif /* LUNA_OS_APP_CINA351_HPP_ */
