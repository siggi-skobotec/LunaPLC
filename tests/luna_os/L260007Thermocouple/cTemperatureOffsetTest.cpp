// SPDX-License-Identifier: Apache-2.0
#include "apps/L260007_V40/MCXA156_0/C0_M33F/cTemperatureOffset.hpp"
#include <array>
#include <cassert>
#include <limits>
using nsThermocouple::TemperatureOffset;
static uint16_t crc(const uint8_t* p, size_t size) {
    uint16_t c=0xffff;
    while(size--){c^=uint16_t(*p++)<<8;for(int i=0;i<8;++i)c=c&0x8000?(c<<1)^0x1021:c<<1;}
    return c;
}
int main() {
    std::array<uint8_t,128> memory;memory.fill(0xff);
    bool failRead=false,failWrite=false,tear=false;int writes=0;
    auto read=[&](int address,uint8_t* p,size_t n){
        if(failRead)return -1;std::memcpy(p,memory.data()+address,n);return 0;
    };
    auto write=[&](int address,const uint8_t* p,size_t n){
        ++writes;assert(address==48||address==64);assert(n==16);
        if(failWrite)return -1;
        std::memcpy(memory.data()+address,p,tear?8:n);return 0;
    };
    TemperatureOffset a;
    assert(a.load(read,crc)&&a.value==0&&a.revision==0&&writes==0);
    assert(!a.save(std::numeric_limits<float>::quiet_NaN(),read,write,crc));
    assert(!a.save(20.01f,read,write,crc)&&writes==0);
    assert(a.save(-5,read,write,crc)&&a.value==-5&&a.revision==1);
    TemperatureOffset b;assert(b.load(read,crc)&&b.value==-5);
    // Electrical-zero pages and legacy float must never be touched.
    for(int i=0;i<48;++i)assert(memory[i]==0xff);
    tear=true;assert(!a.save(3,read,write,crc)&&a.value==-5&&a.revision==1);
    assert(b.load(read,crc)&&b.value==-5);
    tear=false;failWrite=true;assert(!a.save(3,read,write,crc)&&a.value==-5);
    failWrite=false;assert(a.save(3,read,write,crc)&&a.revision==2);
    assert(b.load(read,crc)&&b.value==3&&b.revision==2);
    memory[64+8]^=1;assert(b.load(read,crc)&&b.value==-5&&b.revision==1);
    failRead=true;assert(!a.save(4,read,write,crc)&&a.value==3);
    assert(!b.load(read,crc));failRead=false;
    assert(b.load(read,crc)&&b.value==4); // write succeeded, readback failed: persistence uncertain
    assert(b.save(0,read,write,crc)&&b.value==0);
    // With two invalid records a restart uses zero, never automatic writes.
    memory.fill(0xff);int before=writes;assert(b.load(read,crc)&&b.value==0&&writes==before);
}
