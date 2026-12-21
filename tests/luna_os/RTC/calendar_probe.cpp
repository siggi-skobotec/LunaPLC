// SPDX-License-Identifier: Apache-2.0
#include "luna_os/rtc/cDateTime.hpp"
using namespace nsLunaPLC::nsRTC;
extern "C" int rtc_fields(int64_t timestamp,uint16_t zone,int* fields) {
    cDateTime d;auto r=fromTimestamp(timestamp,static_cast<ecTimeZone>(zone),d);
    const int v[]={d.year,d.month,d.day,d.hour,d.minute,d.second,d.weekday,d.utc_offset,d.daylight_saving};
    for(unsigned i=0;i<9;++i)fields[i]=v[i];return static_cast<int>(r);
}
