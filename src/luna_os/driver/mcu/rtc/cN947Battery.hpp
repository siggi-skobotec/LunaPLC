// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cN947Rtc.hpp"
#include "luna_os/rtc/vBatteryTest.hpp"
#include <zephyr/drivers/adc.h>
#include <zephyr/kernel.h>
namespace nsLunaPLC::nsRTC {
/** L260009 V10: A8/P0_21 measure, D7/P0_31 load, B8/P0_22 ADC0_A14.
 * ADC0 exclusively booked, 100k/100k divider, 1.5k load. 3.3V nominal VDD_ANA
 * reference; voltages/thresholds require physical production qualification.
 * Kernel timer cuts load at 200ms even if Luna Processing is stalled; this is
 * not a hardware cutoff guarantee if interrupts or the CPU cease working. */
class cN947Battery final : public vBatteryTest {
public:
    explicit cN947Battery(cN947Rtc& rtc) noexcept : rtc_(rtc) {}
    const char* model() const noexcept override{return "L260009 CR2032 GPIO/ADC test";}
    ecResult book() noexcept override;
    ecResult start(bool,uint64_t) noexcept override;
    ecResult poll(uint64_t,sBatteryReport&) noexcept override;
    void abort() noexcept override;
    bool lastLoad(int64_t& t,ecBatteryState& state) noexcept override{return rtc_.lastLoad(t,state);}
    ecResult storeLastLoad(int64_t t,ecBatteryState state) noexcept override{return rtc_.storeLastLoad(t,state);}
private:
    cN947Rtc& rtc_;const device* adc_=nullptr;
    k_timer cutoff_{};k_poll_signal signal_{};adc_sequence sequence_{};
    int16_t raw_=0;uint16_t unloaded_=0;
    uint64_t due_=0;uint8_t phase_=0;bool load_=false,adc_pending_=false,booked_=false;
    std::atomic<bool> cut_{false};
    static void cutoff(k_timer*) noexcept;
    ecResult sample(uint16_t&) noexcept;
};
}
namespace nsLunaPLC {
template<> struct sLunaNamespaceObjectTraits<nsRTC::cN947Battery> {
    static constexpr bool supported=true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept {
        static const sLunaNamespaceObjectTypeInfo info{"battery-test",nullptr};return info;
    }
};
}
