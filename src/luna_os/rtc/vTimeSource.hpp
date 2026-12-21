// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cDateTime.hpp"
namespace nsLunaPLC::nsRTC {
enum class ecSource : uint8_t { none, hardware_rtc, manual_monitor, master, ntp };
struct sTimeSourceInfo { const char* model; const char* bus; bool hardware, writable, seconds_irq;
    ecSource source=ecSource::hardware_rtc; };
struct sTimeSample { int64_t timestamp=0; uint64_t captured_ms=0; bool oscillator_failed=false; };
/** Setup-booked, system-lifetime source. All calls are bounded thread-mode work;
 * busy defers to a later cycle. No network/oscillator wait or runtime allocation.
 * read returns ok for a decodable UTC epoch. oscillator_failed reports that the
 * hardware may have lost time even if its calendar can still be read. seconds() is an
 * atomic count of serviced hardware events; it never reads calendar registers.
 * Concrete adapters own IRQs, validity markers and exclusive hardware booking. */
class vTimeSource {
public:
    virtual ~vTimeSource()=default;
    virtual sTimeSourceInfo info() const noexcept=0;
    virtual ecResult book() noexcept=0;
    virtual ecResult read(uint64_t now_ms,sTimeSample&) noexcept=0;
    virtual ecResult write(int64_t timestamp) noexcept { (void)timestamp;return ecResult::unsupported; }
    virtual uint32_t seconds() const noexcept {return 0;}
};
}
