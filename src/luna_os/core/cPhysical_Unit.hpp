/*
 * cPhysical_Unit.hpp
 *
 *  Created on: 06.07.2026
 *      Author: skoda
 */

#ifndef LUNA_OS_CORE_CPHYSICAL_UNIT_HPP_
#define LUNA_OS_CORE_CPHYSICAL_UNIT_HPP_

#include <cstdint>

namespace nsLunaRTOS::nsPhysical
{
	enum class eUnit : uint16_t
	{
	    Undefined       = 0,   // uninitialisiert / Sentinel

	    // --- elektrisch ---
	    Volt            = 1,
	    Ampere          = 2,
	    Watt            = 3,
	    Ohm             = 4,
	    WattHour        = 5,   // Wh

	    // --- thermisch ---
	    Kelvin          = 10,
	    Celsius         = 11,
	    Fahrenheit      = 12,  // absoluter Messwert, affine Umrechnung -> eigenes Konvertermodul
	    DeltaKelvin     = 13,  // Temperatur-DIFFERENZ in K/°C (linear, kein Offset)
	    DeltaFahrenheit = 14,  // Temperatur-DIFFERENZ in °F (linear, kein Offset)

	    // --- Energie ---
	    Joule           = 20,

	    // --- Länge ---
	    Meter           = 30,
	    Inch            = 31,

	    // --- Zeit ---
	    Second          = 40,

	    // --- Masse ---
	    Gram            = 50,

	    // --- proprietäre / Pseudo-Werte ---
	    // Beispiel: LampBrightnessStepElectrolux2000 = 1000,
	    UserDefinedBase = 1000
	};
}

#endif /* LUNA_OS_CORE_CPHYSICAL_UNIT_HPP_ */
