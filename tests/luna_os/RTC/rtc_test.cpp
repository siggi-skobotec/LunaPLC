// SPDX-License-Identifier: Apache-2.0
#include "luna_os/rtc/cLunaRtc.hpp"
#include "luna_os/rtc/cBatteryEvaluation.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace nsLunaPLC::nsRTC;
struct Source: vTimeSource {
    int64_t t=1700000000;unsigned ticks=0,reads=0;bool valid=true,oscillator_failed=false;ecResult write_result=ecResult::ok;
    sTimeSourceInfo info() const noexcept override{return {"fake","test",true,true,true};}
    ecResult book() noexcept override{return ecResult::ok;}
    ecResult read(uint64_t ms,sTimeSample& out) noexcept override{++reads;out={t,ms,oscillator_failed};return valid?ecResult::ok:ecResult::invalid;}
    ecResult write(int64_t v) noexcept override{if(write_result==ecResult::ok)t=v;return write_result;}
    uint32_t seconds() const noexcept override{return ticks;}
};
struct Battery: vBatteryTest {
    unsigned starts=0,loads=0;bool active=false,load=false;int64_t saved=0;
    ecBatteryState load_state=ecBatteryState::good,saved_state=ecBatteryState::unknown;
    const char* model() const noexcept override{return "fake";}
    ecResult book() noexcept override{return ecResult::ok;}
    ecResult start(bool value,uint64_t) noexcept override{++starts;load=value;loads+=value;active=true;return ecResult::ok;}
    ecResult poll(uint64_t now,sBatteryReport& out) noexcept override {
        out.measured_ms=now;out.state=load?load_state:ecBatteryState::good;
        out.voltage_valid=true;out.load_valid=load;return ecResult::ok;
    }
    void abort() noexcept override{active=false;}
    bool lastLoad(int64_t& t,ecBatteryState& state) noexcept override{t=saved;state=saved_state;return saved!=0;}
    ecResult storeLastLoad(int64_t t,ecBatteryState state) noexcept override{saved=t;saved_state=state;return ecResult::ok;}
};
int main(){
    {
        sRtcState state; Source source; cLunaRtc clock(state);
        assert(clock.bind(&source,nullptr)==ecResult::ok);
        clock.process(0);
        const auto initial=source.t;
        clock.setSynchronizationPaused(true);
        source.ticks=3600;
        clock.process(3600000);
        assert(source.reads==1 && clock.snapshot().timestamp==initial+3600);
        assert(clock.set(initial+9000,ecSource::manual_monitor,3600000)==ecResult::unsupported);
        assert(source.t==initial);
        clock.setSynchronizationPaused(false);
        source.t=initial+3600;
        clock.process(3600010);
        assert(source.reads==2 && clock.snapshot().timestamp==source.t);
    }
    assert(evaluateCr2032(499)==ecBatteryState::not_present);
    assert(evaluateCr2032(2700)==ecBatteryState::low);
    assert(evaluateCr2032(2699)==ecBatteryState::prefail);
    assert(evaluateCr2032(2900,true,2700)==ecBatteryState::good);
    assert(evaluateCr2032(3000,true,2799)==ecBatteryState::prefail);
    assert(evaluateCr2032(3000,true,2800)==ecBatteryState::good);
    {sRtcState a;Battery b;cLunaRtc r(a);r.bind(nullptr,&b);r.process(0);
     assert(b.starts==1 && b.loads==0); // No repeated load pulses before a durable epoch.
     r.set(1700000000,ecSource::manual_monitor,100);b.load_state=ecBatteryState::prefail;r.process(100);r.process(110);
     assert(b.loads==1 && b.saved==1700000000);
     r.process(86400100);assert(b.loads==1 && r.snapshot().battery_report.state==ecBatteryState::prefail);
     r.process(14ULL*86400000+100);assert(b.loads==2);
     r.process(30ULL*86400000,false);assert(b.loads==2);
     sRtcState restarted;cLunaRtc fresh(restarted);fresh.bind(nullptr,&b);
     fresh.set(b.saved+60,ecSource::manual_monitor,0);fresh.process(0);assert(b.loads==2);
     assert(fresh.snapshot().battery_report.state==ecBatteryState::prefail);
    }

    cDateTime date;int64_t timestamp=42;
    // Independent POSIX UTC boundary fixtures (not merely roundtrip symmetry).
    struct Boundary {cDateTime date;int64_t timestamp;};
    const Boundary boundaries[]={
        {{1970,1,1},0},{{1999,12,31,23,59,59},946684799},{{2000,1,1},946684800},
        {{2000,2,29},951782400},{{2000,3,1},951868800},
        {{2038,1,19,3,14,8},2147483648LL},{{2100,1,1},4102444800LL},
        {{2100,3,1},4107542400LL},{{2400,1,1},13569465600LL},
        {{9999,12,31,23,59,59},253402300799LL}};
    for(const auto& b:boundaries){
        assert(toTimestamp(b.date,ecTimeZone::UTC,timestamp)==ecResult::ok && timestamp==b.timestamp);
        assert(fromTimestamp(b.timestamp,ecTimeZone::UTC,date)==ecResult::ok);
        assert(date.year==b.date.year && date.month==b.date.month && date.day==b.date.day &&
               date.hour==b.date.hour && date.minute==b.date.minute && date.second==b.date.second);
    }

    for(int64_t t=946684800;t<13569465600LL;t+=86400){
        assert(fromTimestamp(t,ecTimeZone::UTC,date)==ecResult::ok);
        assert(toTimestamp(date,ecTimeZone::UTC,timestamp)==ecResult::ok && timestamp==t);
    }
    for(auto year:{1900,2100}){date={uint16_t(year),2,29};assert(toTimestamp(date,ecTimeZone::UTC,timestamp)==ecResult::invalid_date);}
    for(auto year:{2000,2400}){date={uint16_t(year),2,29};assert(toTimestamp(date,ecTimeZone::UTC,timestamp)==ecResult::ok);}
    date={2026,3,29,2,30};assert(toTimestamp(date,ecTimeZone::Europe_Berlin,timestamp)==ecResult::nonexistent_local_time);
    date={2026,10,25,2,30};assert(toTimestamp(date,ecTimeZone::Europe_Berlin,timestamp)==ecResult::ambiguous_local_time);
    int64_t later;assert(toTimestamp(date,ecTimeZone::Europe_Berlin,timestamp,ecFold::earlier)==ecResult::ok);
    assert(toTimestamp(date,ecTimeZone::Europe_Berlin,later,ecFold::later)==ecResult::ok && later-timestamp==3600);
    assert(fromTimestamp(2147483648LL,ecTimeZone::UTC,date)==ecResult::ok && date.year==2038);
    assert(fromTimestamp(maximum_timestamp,ecTimeZone::UTC,date)==ecResult::ok && date.year==9999);
    assert(fromTimestamp(0,ecTimeZone::Invalid,date)==ecResult::invalid_zone);
    assert(fromTimestamp(-1,ecTimeZone::UTC,date)==ecResult::out_of_range);
    sRtcState s; cLunaRtc rtc(s); Source hw;
    assert(rtc.bind(&hw,nullptr)==ecResult::ok);rtc.process(0);assert(rtc.snapshot().timestamp==hw.t);
    hw.ticks=3;rtc.process(3001);assert(rtc.snapshot().timestamp==hw.t+3 && hw.reads==1);
    hw.t+=3600;rtc.process(3600000);assert(rtc.snapshot().timestamp==hw.t && rtc.snapshot().correction==3597);
    sCorrection event;assert(rtc.popCorrection(event) && event.delta==3597);
    hw.write_result=ecResult::io_error;assert(rtc.set(hw.t+100,ecSource::manual_monitor,3600000)==ecResult::io_error);
    assert(rtc.snapshot().timestamp==hw.t);hw.write_result=ecResult::ok;
    assert(rtc.set(hw.t-100,ecSource::manual_monitor,3600000)==ecResult::ok);
    assert(rtc.popCorrection(event) && event.delta==-100);
    hw.ticks+=3600;hw.t+=3600;rtc.process(7200000);assert(rtc.snapshot().timestamp==hw.t);
    for(int delta:{-3,-1,1,3}){sRtcState a;Source h;cLunaRtc r(a);r.bind(&h,nullptr);r.process(0);h.t+=delta;r.process(3600000);assert(r.snapshot().correction==0);}
    for(int delta:{-4,4}){sRtcState a;Source h;cLunaRtc r(a);r.bind(&h,nullptr);r.process(0);h.t+=delta;r.process(3600000);assert(r.snapshot().correction==delta);}
    {
        sRtcState state; Source source; cLunaRtc clock(state);
        source.oscillator_failed=true;
        assert(clock.bind(&source,nullptr)==ecResult::ok);
        clock.process(0);
        assert(clock.snapshot().timestamp==source.t && !clock.snapshot().timeValid());
        assert(clock.snapshot().oscillator_failed && clock.snapshot().fault_unacknowledged);
        assert(clock.snapshot().battery_report.state==ecBatteryState::not_available);
        source.ticks=1;
        clock.process(1000);
        assert(clock.snapshot().timestamp==source.t+1);
        clock.acknowledgeFault();
        clock.process(3600000);
        assert(!clock.snapshot().fault_unacknowledged && !clock.snapshot().timeValid());
        source.oscillator_failed=false;
        clock.process(7200000);
        assert(clock.snapshot().timeValid());
        source.oscillator_failed=true;
        clock.process(10800000);
        assert(clock.snapshot().fault_unacknowledged);
        source.oscillator_failed=false;
        clock.process(14400000);
        assert(clock.snapshot().timeValid() && clock.snapshot().fault_unacknowledged);
    }
    {sRtcState a;Source h;h.ticks=UINT32_MAX-1;cLunaRtc r(a);r.bind(&h,nullptr);r.process(0);h.ticks=1;r.process(3000);assert(r.snapshot().timestamp==h.t+3);}
    {sRtcState a;cLunaRtc r(a);r.bind(nullptr,nullptr);r.process(9000);assert(r.snapshot().quality==ecQuality::uninitialized);
     assert(r.set(100,ecSource::manual_monitor,9000)==ecResult::ok);r.process(9999);assert(r.snapshot().timestamp==100);r.process(11234);assert(r.snapshot().timestamp==102);}
    {sRtcState a;Source h;cLunaRtc r(a);r.bind(&h,nullptr);r.process(0);
     h.valid=false;h.ticks=3600;r.process(3600000);
     assert(r.snapshot().quality==ecQuality::holdover && r.snapshot().timestamp==h.t+3600);
     h.valid=true;h.t+=3600;r.process(3601000);assert(r.snapshot().quality==ecQuality::valid);
     for(int i=0;i<10;++i)assert(r.set(h.t+i,ecSource::manual_monitor,3601000)==ecResult::ok);
     assert(r.snapshot().dropped_events==2);
    }
    printf("PASS calendar 400-year roundtrips, DST, service ticks/corrections/write failures; state=%zu snapshot=%zu\n",sizeof(sRtcState),sizeof(sRtcSnapshot));
}
