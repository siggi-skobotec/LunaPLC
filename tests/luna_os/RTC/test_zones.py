#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare compiled Luna converter with Python ZoneInfo at every selected transition."""
import ctypes,datetime as dt,json,pathlib,re,sys,zoneinfo
root=pathlib.Path(__file__).resolve().parents[3]
zoneinfo.reset_tzpath([str(root/'scripts/luna/rtc/tzdata')])
lib=ctypes.CDLL(sys.argv[1]);lib.rtc_fields.argtypes=[ctypes.c_int64,ctypes.c_uint16,ctypes.POINTER(ctypes.c_int)]
transitions={int(v) for v in re.findall(r'\{(\d+)LL,',(root/'src/luna_os/rtc/zones.inc').read_text())}
points=sorted({t+d for t in transitions for d in (-7200,-3600,-1,0,1,3600,7200) if 946684800<=t+d<4102444800})
count=0
for row in json.loads((root/'scripts/luna/rtc/zones.json').read_text()):
    z=zoneinfo.ZoneInfo(row['iana'])
    for t in points:
        values=(ctypes.c_int*9)();assert lib.rtc_fields(t,row['id'],values)==0
        d=dt.datetime.fromtimestamp(t,dt.timezone.utc).astimezone(z)
        expected=[d.year,d.month,d.day,d.hour,d.minute,d.second,d.isoweekday(),int(d.utcoffset().total_seconds()),int(d.dst().total_seconds()!=0)]
        assert list(values)==expected,(row['iana'],t,list(values),expected)
        count+=1
print(f'PASS {count} zone/transition observations against ZoneInfo')
