// SPDX-License-Identifier: Apache-2.0
#include "cLunaRtc.hpp"
#include <cstring>
namespace nsLunaPLC::nsRTC {
namespace {
constexpr uint64_t hour=3600000,day=86400000,fortnight=14*day;
template<size_t N> void copy(char (&dst)[N],const char* src) { if(!src)return;std::strncpy(dst,src,N-1);dst[N-1]=0; }
}
ecResult cLunaRtc::bind(vTimeSource* source,vBatteryTest* battery,ecTimeZone zone) noexcept {
    if(s_.bound || !zoneName(zone))return ecResult::invalid;
    if(source){auto r=source->book();if(r!=ecResult::ok)return r;}
    if(battery){auto r=battery->book();if(r!=ecResult::ok)return r;}
    source_=source;battery_=battery;s_.bound=true;s_.report.zone=zone;
    if(source){auto info=source->info();s_.report.hardware=info.hardware;s_.report.seconds_irq=info.seconds_irq;
        copy(s_.report.model,info.model);copy(s_.report.bus,info.bus);s_.previous_tick=source->seconds();}
    if(battery){s_.report.battery=true;copy(s_.report.battery_model,battery->model());}
    else{s_.report.battery_report.state=ecBatteryState::not_available;}
    return ecResult::ok;
}
void cLunaRtc::advance(uint64_t now) noexcept {
    if(s_.report.seconds_irq && source_){const uint32_t tick=source_->seconds();const uint32_t delta=tick-s_.previous_tick;
        s_.previous_tick=tick;if(delta){s_.elapsed_seconds+=delta;s_.report.last_tick_ms=now;}}
    s_.report.sampled_ms=now;
    if(!s_.initialized)return;
    const uint64_t elapsed=s_.report.seconds_irq?s_.elapsed_seconds:(now-s_.ms_anchor)/1000;
    if(elapsed>uint64_t(maximum_timestamp) || s_.anchor+s_.report.correction>maximum_timestamp-int64_t(elapsed)) {
        s_.report.quality=ecQuality::holdover;s_.report.source_error=ecResult::out_of_range;return;
    }
    s_.report.timestamp=s_.anchor+int64_t(elapsed)+s_.report.correction;
}
void cLunaRtc::accept(int64_t t,ecSource origin,uint64_t now) noexcept {
    advance(now);
    if(!s_.initialized){s_.next_battery_ms=now;s_.anchor=t;s_.ms_anchor=now;s_.elapsed_seconds=0;s_.report.correction=0;s_.initialized=true;}
    else {
        sCorrection e{now,s_.report.timestamp,t,t-s_.report.timestamp,0,++s_.report.corrections,origin};
        s_.report.correction+=e.delta;e.total=s_.report.correction;
        if(s_.event_count==8){++s_.report.dropped_events;}else{
            s_.events[(s_.event_head+s_.event_count)%8]=e;++s_.event_count;}
    }
    s_.report.timestamp=t;s_.report.source=origin;s_.report.last_source_ms=now;
    s_.report.quality=ecQuality::valid;s_.report.source_error=ecResult::ok;++s_.report.generation;
}
ecResult cLunaRtc::set(int64_t t,ecSource origin,uint64_t now) noexcept {
    if(synchronization_paused_)return ecResult::unsupported;
    if(t<0 || t>maximum_timestamp)return ecResult::out_of_range;
    if(origin==ecSource::none || origin==ecSource::hardware_rtc || origin>ecSource::ntp)return ecResult::invalid;
    if(source_ && source_->info().hardware){
        if(!source_->info().writable)return ecResult::unsupported;
        const auto result=source_->write(t);if(result!=ecResult::ok){s_.report.source_error=result;return result;}
    }
    accept(t,origin,now);
    s_.next_check_ms=s_.report.oscillator_failed?now:now+hour;
    if(s_.report.oscillator_failed)s_.report.quality=ecQuality::holdover;
    return ecResult::ok;
}
void cLunaRtc::process(uint64_t now,bool allow_battery) noexcept {
    advance(now);
    if(!synchronization_paused_ && source_ && now>=s_.next_check_ms){
        sTimeSample sample{};const auto result=source_->read(now,sample);
        s_.report.source_error=result;
        if(sample.oscillator_failed && !s_.report.oscillator_failed){
            s_.report.oscillator_failed=true;
            s_.report.fault_unacknowledged=true;
        }
        if(result==ecResult::ok && sample.timestamp>=0 && sample.timestamp<=maximum_timestamp &&
           sample.captured_ms<=now && now-sample.captured_ms<=5000){
            if(!s_.initialized)accept(sample.timestamp,source_->info().source,now);
            else {const auto delta=sample.timestamp-s_.report.timestamp;
                if(delta>3 || delta< -3){
                    const auto origin=s_.report.source;
                    accept(sample.timestamp,source_->info().source,now);
                    if(source_->info().hardware)s_.report.source=origin;
                }
                s_.report.last_source_ms=now;s_.report.quality=ecQuality::valid;}
            s_.report.oscillator_failed=sample.oscillator_failed;
            s_.report.quality=sample.oscillator_failed?ecQuality::holdover:ecQuality::valid;
            s_.next_check_ms=now+hour;
        }else{if(s_.initialized && result!=ecResult::busy)s_.report.quality=ecQuality::holdover;
            if(result==ecResult::ok)s_.report.source_error=ecResult::invalid;
            s_.next_check_ms=now+(result==ecResult::busy?10:1000);}
    }
    if(!battery_)return;
    if(!allow_battery){if(s_.testing)battery_->abort();s_.testing=false;return;}
    if(s_.pending_load_epoch && now>=s_.next_persist_ms){
        const auto result=battery_->storeLastLoad(s_.pending_load_epoch,s_.last_load_state);
        if(result==ecResult::ok || result==ecResult::unsupported)s_.pending_load_epoch=0;
        else {s_.report.battery_report.error=result;s_.next_persist_ms=now+1000;}
    }
    if(!s_.testing && now>=s_.next_battery_ms){
        // Basic tests work without calendar time. Load tests wait for a valid
        // epoch so their retained schedule can survive repeated boots.
        bool load=s_.initialized && (!s_.load_done || now>=s_.next_load_ms);
        int64_t last=0;ecBatteryState retained=ecBatteryState::unknown;
        if(!s_.load_done && s_.initialized && battery_->lastLoad(last,retained) && last<=s_.report.timestamp &&
            s_.report.timestamp-last<14*86400){
            load=false;s_.load_done=true;s_.last_load_state=retained;s_.next_load_ms=now+uint64_t(14*86400-(s_.report.timestamp-last))*1000;
        }
        const auto r=battery_->start(load,now);
        if(r==ecResult::ok){s_.testing=true;s_.load_requested=load;}
        else{s_.report.battery_report.error=r;s_.next_battery_ms=now+60000;}
    }
    if(s_.testing){sBatteryReport report{};const auto r=battery_->poll(now,report);
        if(r!=ecResult::busy){battery_->abort();s_.testing=false;
            if(r==ecResult::ok && report.load_valid)s_.last_load_state=report.state;
            if(r==ecResult::ok && !report.load_valid && report.state!=ecBatteryState::not_present &&
                s_.last_load_state==ecBatteryState::prefail)report.state=ecBatteryState::prefail;
            s_.report.battery_report=report;
            s_.report.battery_report.error=r;s_.next_battery_ms=now+(r==ecResult::ok?day:60000);
            if(r==ecResult::ok && report.load_valid){s_.load_done=true;s_.next_load_ms=now+fortnight;
                if(s_.initialized){s_.pending_load_epoch=s_.report.timestamp;s_.next_persist_ms=now;}}
        }
    }
}
bool cLunaRtc::popCorrection(sCorrection& out) noexcept {
    if(!s_.event_count)return false;
    out=s_.events[s_.event_head];s_.event_head=(s_.event_head+1)%8;--s_.event_count;return true;
}
}
