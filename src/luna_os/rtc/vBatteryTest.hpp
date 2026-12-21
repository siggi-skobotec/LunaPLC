// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cDateTime.hpp"
namespace nsLunaPLC::nsRTC {
enum class ecBatteryState : uint8_t {
    unknown, not_present, good, low, prefail, not_available, failing, dead
};
enum class ecBatteryReason : uint8_t { not_tested, voltage, loaded, absent_or_depleted, technical_error };
struct sBatteryReport {
    uint64_t measured_ms=0;
    uint16_t unloaded_mv=0,loaded_mv=0;
    ecBatteryState state=ecBatteryState::unknown;
    ecBatteryReason reason=ecBatteryReason::not_tested;
    bool voltage_valid=false,load_valid=false;
    ecResult error=ecResult::ok;
};
/** Independent of time validity. start/poll/abort are bounded, non-blocking;
 * driver MUST cap physical load, including when normal Processing is delayed.
 * ADC errors do not mean battery missing. lastLoad/storeLastLoad are optional
 * retained UTC metadata, never an EEPROM operation inside an IRQ. */
class vBatteryTest {
public:
    virtual ~vBatteryTest()=default;
    virtual const char* model() const noexcept=0;
    virtual ecResult book() noexcept=0;
    virtual ecResult start(bool load,uint64_t now_ms) noexcept=0;
    virtual ecResult poll(uint64_t now_ms,sBatteryReport&) noexcept=0;
    virtual void abort() noexcept=0;
    virtual bool lastLoad(int64_t&,ecBatteryState&) noexcept {return false;}
    virtual ecResult storeLastLoad(int64_t,ecBatteryState) noexcept {return ecResult::unsupported;}
};
}
