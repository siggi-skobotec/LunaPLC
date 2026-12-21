// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "vTimeSource.hpp"
#include "vBatteryTest.hpp"
namespace nsLunaPLC::nsRTC {
enum class ecQuality : uint8_t { uninitialized, valid, holdover };
struct sCorrection {
    uint64_t ms=0; int64_t before=0,after=0,delta=0,total=0;
    uint32_t sequence=0; ecSource source=ecSource::none;
};
struct sRtcSnapshot {
    uint64_t sampled_ms=0,last_source_ms=0,last_tick_ms=0;
    int64_t timestamp=0,correction=0;
    uint32_t generation=0,corrections=0,dropped_events=0;
    ecQuality quality=ecQuality::uninitialized;
    ecSource source=ecSource::none;
    ecResult source_error=ecResult::ok;
    ecTimeZone zone=ecTimeZone::UTC;
    bool hardware=false,battery=false,seconds_irq=false;
    bool oscillator_failed=false, fault_unacknowledged=false;
    char model[48]{},bus[32]{},battery_model[48]{};
    sBatteryReport battery_report{};
    [[nodiscard]] bool timeValid() const noexcept {return quality==ecQuality::valid && !oscillator_failed;}
};
/** Authoritative state in User-Memory; only the owner accesses this mutable
 * object. Peers receive copied sRtcSnapshot, never pointers or vtables. */
struct sRtcState {
    sRtcSnapshot report{};
    int64_t anchor=0;
    uint64_t elapsed_seconds=0,ms_anchor=0,next_check_ms=0,next_battery_ms=0,next_load_ms=0;
    uint32_t previous_tick=0;
    bool bound=false,initialized=false,testing=false,load_requested=false,load_done=false;
    ecBatteryState last_load_state=ecBatteryState::unknown;
    int64_t pending_load_epoch=0;
    uint64_t next_persist_ms=0;
    sCorrection events[8]{};
    uint8_t event_head=0,event_count=0;
};
/** One serialized thread-mode owner, called from Luna Processing. Facade owns
 * no process state. Setup binds borrowed system-lifetime HALs once. Reads do
 * not touch hardware. All operations bounded; no runtime allocation. */
class cLunaRtc {
public:
    explicit cLunaRtc(sRtcState& state) noexcept : s_(state) {}
    ecResult bind(vTimeSource* source,vBatteryTest* battery,ecTimeZone zone=ecTimeZone::UTC) noexcept;
    void process(uint64_t now_ms,bool allow_battery=true) noexcept;
    const sRtcSnapshot& snapshot() const noexcept {return s_.report;}
    /** Explicit accepted source, never called with arbitrary unauthenticated
     * peer data. Writes local hardware first; failure leaves RAM epoch intact. */
    ecResult set(int64_t timestamp,ecSource source,uint64_t now_ms) noexcept;
    /** Luna Processing only. Continue the system clock while suspending source I/O. */
    void setSynchronizationPaused(bool paused) noexcept { synchronization_paused_ = paused; }
    bool popCorrection(sCorrection&) noexcept;
    /** Acknowledge the reported fault without trusting or modifying the clock. */
    void acknowledgeFault() noexcept {s_.report.fault_unacknowledged=false;}
private:
    sRtcState& s_; vTimeSource* source_=nullptr; vBatteryTest* battery_=nullptr;
    bool synchronization_paused_=false;
    void advance(uint64_t) noexcept;
    void accept(int64_t,ecSource,uint64_t) noexcept;
};
}
