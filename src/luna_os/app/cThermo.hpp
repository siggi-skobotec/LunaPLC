/*
 * cThermo.hpp
 *
 *  Created on: 22.05.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_APP_CTHERMO_HPP_
#define LUNA_OS_APP_CTHERMO_HPP_


#include <zephyr/kernel.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>
#include <cstdint>

namespace nsLunaRTOS
{
    class cThermo
    {
    private:
        // GPIO Control Pins
        struct gpio_dt_spec 	pin_shdn;
        struct gpio_dt_spec 	pin_cal;
        struct gpio_dt_spec 	pin_gs;

        // ADC
        struct adc_dt_spec  	adc_channel;
        struct adc_sequence     adc_seq;

    public:
		int32_t   adc_raw;
        int32_t   adc_mv;   // Ergebnis in mV, öffentlich lesbar

		void    init(const struct gpio_dt_spec shdn,
 		             const struct gpio_dt_spec cal,
		             const struct gpio_dt_spec gs,
		             const struct adc_dt_spec  adc);

        void    setup();
        void    measure();  // einmal aufrufen = eine Messung
		
		float   get_volt();
    };
}


#endif /* LUNA_OS_APP_CTHERMO_HPP_ */
