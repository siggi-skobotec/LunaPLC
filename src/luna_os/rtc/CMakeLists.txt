# SPDX-License-Identifier: Apache-2.0
target_sources(app PRIVATE cDateTime.cpp cLunaRtc.cpp)
if(CONFIG_SOC_MCXN947_CPU0)
    target_sources(app PRIVATE ../driver/mcu/rtc/cN947Rtc.cpp ../driver/mcu/rtc/cN947Battery.cpp)
endif()
