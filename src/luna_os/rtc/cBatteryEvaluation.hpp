// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "vBatteryTest.hpp"
namespace nsLunaPLC::nsRTC {
/** Conservative commissioning profile for a generic CR2032, not manufacturer
 * discharge limits. Mechanical absence and a fully depleted cell are indistinguishable.
 * Call only for valid ADC measurements; technical errors stay UNKNOWN. */
inline ecBatteryState evaluateCr2032(uint16_t unloaded_mv,bool loaded_valid=false,uint16_t loaded_mv=0) noexcept {
    if(unloaded_mv<500)return ecBatteryState::not_present;
    if(unloaded_mv<2700 || (loaded_valid && (loaded_mv<2700 || int(unloaded_mv)-int(loaded_mv)>200)))
        return ecBatteryState::prefail;
    if(unloaded_mv<2900)return ecBatteryState::low;
    return ecBatteryState::good;
}
}
