/*
 * tools.h
 *
 *  Created on: 30.06.2026
 *      Author: skoda
 */

#ifndef INC_TOOLS_H_
#define INC_TOOLS_H_

#include <cstdint>

uint8_t writeFloatDecimal(
     char* buffer,
     uint16_t buffer_size,
     float value,
     uint8_t decimal_places
 );

#endif /* INC_TOOLS_H_ */
