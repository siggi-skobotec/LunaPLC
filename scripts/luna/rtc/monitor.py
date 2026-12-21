# SPDX-License-Identifier: Apache-2.0
"""Generic RTC capability codec. MCU calendar fields are never recomputed here."""
import struct
import time

def decode(payload):
    fmt='<HBBBBBHIQqqQQII'
    size=struct.calcsize(fmt)
    if len(payload)<size+30 or payload[2]!=1:
        raise ValueError('RTC schema/length')
    seq,schema,flags,quality,source,error,zone,generation,ms,timestamp,correction,last_source,last_tick,count,dropped=struct.unpack_from(fmt,payload)
    if flags&~31 or quality>2 or source>4 or error>10:
        raise ValueError('RTC status')
    year,month,day,hour,minute,second,weekday,offset,dst,conversion=struct.unpack_from('<H6BiBB',payload,size)
    size+=14
    state,reason,battery_error,valid,unloaded,loaded,measured=struct.unpack_from('<BBBBHHQ',payload,size)
    size+=16
    if state>7 or reason>4 or battery_error>10 or valid&~3 or conversion>10 or dst>1:
        raise ValueError('RTC battery/calendar status')
    strings=[]
    for limit in (47,31,47):
        if size>=len(payload):raise ValueError('RTC string')
        length=payload[size];size+=1
        if length>limit or size+length>len(payload):raise ValueError('RTC string length')
        strings.append(payload[size:size+length].decode('utf-8','replace'));size+=length
    if size!=len(payload):raise ValueError('RTC trailing bytes')
    initialized=quality!=0
    pc=int(time.time())
    return dict(hardware=bool(flags&1),battery=bool(flags&2),seconds_irq=bool(flags&4),
        oscillator_failed=bool(flags&8),fault_unacknowledged=bool(flags&16),time_valid=quality==1 and not (flags&8),
        quality=('uninitialized','valid','holdover')[quality],source=('none','hardware_rtc','manual_monitor','master','ntp')[source],
        error=error,zone=zone,generation=generation,sampled_ms=ms,
        timestamp=str(timestamp) if initialized else None,correction=str(correction),
        last_source_ms=last_source,last_tick_ms=last_tick,corrections=count,dropped_events=dropped,
        calendar=dict(year=year,month=month,day=day,hour=hour,minute=minute,second=second,weekday=weekday,utc_offset=offset,daylight_saving=bool(dst)) if initialized and conversion==0 else None,
        conversion_error=conversion,pc_timestamp=str(pc),difference_seconds=timestamp-pc if initialized else None,
        model=strings[0],bus=strings[1],battery_model=strings[2],
        battery_report=dict(state=('unknown','not_present','good','low','prefail','not_available','failing','dead')[state] if flags&2 else 'not_available',reason=reason,error=battery_error,
            unloaded_mv=unloaded if valid&1 else None,loaded_mv=loaded if valid&2 else None,measured_ms=measured))
