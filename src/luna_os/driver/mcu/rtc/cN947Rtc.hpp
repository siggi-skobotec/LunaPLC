// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "luna_os/rtc/vTimeSource.hpp"
#include "luna_os/core/cLunaNamespace/cLunaNamespace.hpp"
#include <atomic>
#include "luna_os/rtc/vBatteryTest.hpp"
namespace nsLunaPLC::nsRTC {
/** Exclusive CPU0 IRTC adapter. Zephyr RTC driver must remain disabled.
 * DST registers are reserved as battery-domain initialized/version marker;
 * alarm registers retain last successful battery load test. No RTC alarm/DST API.
 * All RTC access requires the unlocked FRO16K path to VBAT and MAIN.
 * Booking establishes it; runtime entry points check it without clock changes.
 * No IRTC_Init/GetDatetime: they reset state or wait without a bound. */
class cN947Rtc final : public vTimeSource {
public:
    cN947Rtc() noexcept=default;
    sTimeSourceInfo info() const noexcept override {return {"NXP MCXN947 RTC0","MCU-internal",true,true,true};}
    ecResult book() noexcept override;
    ecResult read(uint64_t,sTimeSample&) noexcept override;
    ecResult write(int64_t) noexcept override;
    uint32_t seconds() const noexcept override {return ticks_.load(std::memory_order_relaxed);}
    bool lastLoad(int64_t&,ecBatteryState&) noexcept;
    ecResult storeLastLoad(int64_t,ecBatteryState) noexcept;
    static void interrupt(const void*) noexcept;
private:
    std::atomic<uint32_t> ticks_{0};
    std::atomic<bool> irq_fault_{false};
    bool booked_=false,active_=false;
    ecResult activate() noexcept;
};
}
namespace nsLunaPLC {
template<> struct sLunaNamespaceObjectTraits<nsRTC::cN947Rtc> {
    static constexpr bool supported=true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept {
        static const sLunaNamespaceObjectTypeInfo info{"hardware-rtc",nullptr};return info;
    }
};
}
