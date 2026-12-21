// SPDX-License-Identifier: Apache-2.0
#include "luna_os/driver/device/bq32000/cBq32000.hpp"
#include <cassert>
#include <cerrno>
#include <cstring>

using namespace nsLunaPLC::nsRTC;
namespace {
uint8_t calendar[]={0x00,0x00,0x12,0x02,0x21,0x12,0x26};
uint8_t cfg;
unsigned reads,writes,fail_read;
bool reject,ignore;
}

int i2c_burst_read_dt(const i2c_dt_spec*,uint8_t reg,uint8_t* data,size_t n)
{
    assert(reg==0 && n==sizeof(calendar));
    std::memcpy(data,calendar,n);
    return 0;
}
int i2c_reg_read_byte_dt(const i2c_dt_spec*,uint8_t reg,uint8_t* data)
{
    if (!reg) { *data=calendar[0]; return 0; }
    assert(reg==7);
    if (++reads==fail_read) return -ETIMEDOUT;
    *data=cfg;
    return 0;
}
int i2c_reg_write_byte_dt(const i2c_dt_spec*,uint8_t reg,uint8_t data)
{
    assert(reg==7);
    ++writes;
    if (reject) return -EIO;
    if (!ignore) cfg=data;
    return 0;
}
int i2c_write_dt(const i2c_dt_spec*,const uint8_t* data,size_t n)
{
    assert(data[0]==0 && n==1+sizeof(calendar));
    std::memcpy(calendar,data+1,sizeof(calendar));
    return 0;
}

static void sample(cBq32000& rtc)
{
    sTimeSample s{};
    assert(rtc.read(test_uptime,s)==ecResult::busy);
    assert(rtc.read(test_uptime+10,s)==ecResult::ok);
    assert(!s.oscillator_failed && s.timestamp>0);
}

int main()
{
    cBq32000 untouched({});
    cfg=0x9a;
    assert(untouched.book()==ecResult::ok);
    test_uptime+=1100;
    sample(untouched);
    assert(!reads && !writes && cfg==0x9a);
    for (int step=-32;step<=32;++step) {
        for (unsigned flags=0;flags<=0xc0;flags+=0x40) {
            cBq32000 rtc({},{true,step});
            if (step < -31 || step > 31) {
                assert(rtc.book()==ecResult::out_of_range);
                continue;
            }
            assert(rtc.book()==ecResult::ok);
            test_uptime+=1100;
            reads=writes=0;
            cfg=flags | 0x03;
            sample(rtc);
            const unsigned expected=flags | unsigned(step>0 ? 32+step : -step);
            assert(cfg==expected && rtc.calibration().result==ecResult::ok);
            assert(rtc.calibration().before==(flags|3) && rtc.calibration().after==expected);
            if (step==21 && flags==0x80) assert(cfg==0xb5);
            sample(rtc);
            assert(writes==unsigned(step!=-3) && reads==2+writes);
            assert(rtc.write(1797880481)==ecResult::busy);
            assert(rtc.write(1797880481)==ecResult::ok);
            assert(cfg==expected && reads==2+writes);
        }
    }
    for (int failure=0;failure<4;++failure) {
        cBq32000 rtc({},{true,21});
        assert(rtc.book()==ecResult::ok);
        test_uptime+=1100;
        cfg=0x80;
        reads=writes=0;
        fail_read=failure<2 ? failure+1 : 0;
        reject=failure==2;
        ignore=failure==3;
        sample(rtc);
        assert(rtc.calibration().result==(failure<2 ? ecResult::timeout : ecResult::io_error));
        assert(writes==unsigned(failure!=0));
        reject=ignore=false;
        fail_read=0;
        sample(rtc);
        assert(cfg==0xb5 && rtc.calibration().result==ecResult::ok);
    }
}
