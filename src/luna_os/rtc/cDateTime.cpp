// SPDX-License-Identifier: Apache-2.0
#include "cDateTime.hpp"
#include <ctime>
#include <cstddef>
#if defined(__ZEPHYR__)
#include <zephyr/sys/timeutil.h>
#endif
namespace nsLunaPLC::nsRTC {
namespace {
struct Transition { int64_t at; int32_t offset; bool dst; };
struct Zone { ecTimeZone id; const char* name; const Transition* transitions; size_t count; };
#include "zones.inc"
const Zone* zone(ecTimeZone id) {
    for(const auto& z:zones) if(z.id==id) return &z;
    return nullptr;
}
bool valid(const cDateTime& d) {
    constexpr uint8_t days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(d.year<1970 || d.year>9999 || d.month<1 || d.month>12 || d.day<1 || d.hour>23 || d.minute>59 || d.second>59) return false;
    const bool leap=d.year%4==0 && (d.year%100!=0 || d.year%400==0);
    return d.day<=days[d.month-1]+(d.month==2 && leap);
}
int64_t civilSeconds(const cDateTime& d) {
    tm t{}; t.tm_year=d.year-1900; t.tm_mon=d.month-1; t.tm_mday=d.day;
    t.tm_hour=d.hour; t.tm_min=d.minute; t.tm_sec=d.second;
#if defined(__ZEPHYR__)
    return timeutil_timegm64(&t);
#else
    return timegm(&t); // Host reference backend; embedded always uses Zephyr.
#endif
}
const Transition& at(const Zone& z,int64_t t) {
    size_t lo=0,hi=z.count;
    while(lo+1<hi) { auto mid=(lo+hi)/2; if(z.transitions[mid].at<=t)lo=mid;else hi=mid; }
    return z.transitions[lo];
}
}
const char* zoneName(ecTimeZone id) noexcept { auto* z=zone(id);return z?z->name:nullptr; }
ecResult fromTimestamp(int64_t t,ecTimeZone id,cDateTime& out) noexcept {
    static_assert(sizeof(time_t)>=8,"RTC requires 64-bit libc time_t");
    const auto* z=zone(id); if(!z)return ecResult::invalid_zone;
    if(t<0 || t>maximum_timestamp)return ecResult::out_of_range;
    if(id!=ecTimeZone::UTC && (t<946684800LL || t>=4102444800LL))return ecResult::out_of_range;
    const auto transition=id==ecTimeZone::UTC?Transition{0,0,false}:at(*z,t);
    const time_t local=t+transition.offset; tm v{};
    if(!gmtime_r(&local,&v) || v.tm_year<70 || v.tm_year>8099)return ecResult::out_of_range;
    out={static_cast<uint16_t>(v.tm_year+1900),static_cast<uint8_t>(v.tm_mon+1),static_cast<uint8_t>(v.tm_mday),
         static_cast<uint8_t>(v.tm_hour),static_cast<uint8_t>(v.tm_min),static_cast<uint8_t>(v.tm_sec),
         static_cast<uint8_t>(v.tm_wday==0?7:v.tm_wday),transition.offset,transition.dst};
    return ecResult::ok;
}
ecResult toTimestamp(const cDateTime& d,ecTimeZone id,int64_t& out,ecFold fold) noexcept {
    const auto* z=zone(id); if(!z)return ecResult::invalid_zone;
    if(!valid(d))return ecResult::invalid_date;
    if(fold!=ecFold::reject && fold!=ecFold::earlier && fold!=ecFold::later)return ecResult::invalid;
    const int64_t local=civilSeconds(d);
    if(id==ecTimeZone::UTC){out=local;return ecResult::ok;}
    int64_t first=0,last=0; unsigned found=0;
    // Each interval contributes at most one candidate, including non-hour changes.
    for(size_t i=0;i<z->count;++i) {
        const int64_t t=local-z->transitions[i].offset;
        const int64_t end=i+1<z->count?z->transitions[i+1].at:4102444800LL;
        if(t>=z->transitions[i].at && t<end){if(!found)first=t;last=t;++found;}
    }
    if(!found) {
        if(local<946684800LL+z->transitions[0].offset || local>=4102444800LL+z->transitions[z->count-1].offset)return ecResult::out_of_range;
        return ecResult::nonexistent_local_time;
    }
    if(found>1 && fold==ecFold::reject)return ecResult::ambiguous_local_time;
    out=fold==ecFold::later?last:first; return ecResult::ok;
}
}
