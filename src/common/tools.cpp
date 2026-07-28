/*
 * tools.cpp
 *
 *  Created on: 30.06.2026
 *      Author: skoda
 */

#include "tools.h"

uint8_t writeFloatDecimal(
     char* buffer,
     uint16_t buffer_size,
     float value,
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

     if (value < 0.0f) {
         if (!putChar('-')) {
             return 0u;
         }

         value = -value;
     }

     const uint32_t scale = pow10_table[decimal_places];

     /*
      * Fixed-point conversion with rounding.
      *
      * Examples:
      *   decimal_places = 0:  12.6    -> 13
      *   decimal_places = 1:  12.34   -> 12,3
      *   decimal_places = 2:  12.345  -> 12,35
      *   decimal_places = 4:  12.34567 -> 12,3457
      */
     const uint32_t scaled =
         static_cast<uint32_t>((value * static_cast<float>(scale)) + 0.5f);

     uint32_t integer_part = scaled / scale;
     uint32_t decimal_part = scaled % scale;

     /*
      * Integer part.
      */
     char digits[10];
     uint8_t digit_count = 0u;

     do {
         digits[digit_count] =
             static_cast<char>('0' + static_cast<char>(integer_part % 10u));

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
