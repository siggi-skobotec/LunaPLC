// SPDX-License-Identifier: Apache-2.0
#include "apps/L260007_V40/MCXA156_0/C0_M33F/cThermocoupleMonitor.hpp"
#include <zephyr/drivers/eeprom.h>
#include <zephyr/sys/byteorder.h>
#include <array>
#include <cassert>
#include <cstring>

namespace nsLunaPLC::nsMonitor {
// Same friend harness used by cLunaMonitorTest: establish the Core-owned host
// context, leaving the actual app handler and persistence implementation intact.
class cLunaMonitorCoreService {
public:
    static void connect(cLunaMonitorManager& manager) {
        manager.updateClientInterest(7,0,ecLunaMonitorProcessId::l260009,0);
    }
};
}
namespace {
std::array<uint8_t,2048> memory{};
int writes=0;
bool torn=false, fail_read=false;
}
int eeprom_read(const device*, off_t offset, void* data, std::size_t size) {
    assert(offset>=0 && offset+size<=memory.size());
    if(fail_read)return -1;
    std::memcpy(data,memory.data()+offset,size);return 0;
}
int eeprom_write(const device*, off_t offset,const void* data,std::size_t size) {
    assert(offset>=0 && offset+size<=memory.size());++writes;
    std::memcpy(memory.data()+offset,data,torn?size/2:size);
    return torn?-1:0;
}
int main() {
    using namespace nsLunaPLC::nsMonitor;
    memory.fill(0xff);
    const float legacy=280;
    std::memcpy(memory.data(),&legacy,4);
    device dev;
    cLunaMonitorManager manager;
    cLunaMonitorCoreService::connect(manager);
    nsThermocouple::Monitor monitor;
    float zero=0;
    assert(monitor.setup(manager,&dev,zero));
    assert(zero==280 && writes==0);
    monitor.history.sample(600,320,25,true);
    uint8_t payload[16]{};
    auto send=[&](uint16_t seq,uint32_t rev,uint32_t second,float proposed) {
        sys_put_le32(rev,payload);sys_put_le32(second,payload+4);sys_put_le32(seq,payload+8);
        uint32_t bits;std::memcpy(&bits,&proposed,4);sys_put_le32(bits,payload+12);
        const int before=writes;
        monitor.handlePacket({ecLunaMonitorProcessId::l260009,0x10,seq,7,{payload,16}});
        assert(writes==before); // handler alone never writes
        monitor.process(600);
    };
    send(1,0,600,281);
    assert(writes==1 && zero==281);
    send(1,0,600,299); // duplicate
    send(2,0,600,299); // stale revision
    send(3,1,590,299); // stale reference
    assert(writes==1 && zero==281);
    torn=true;
    send(4,1,600,282);
    assert(writes==2 && zero==281);
    nsThermocouple::Monitor after_cut;
    float recovered=0;
    assert(after_cut.setup(manager,&dev,recovered));
    assert(recovered==281); // partial inactive page cannot replace good page
    torn=false;
    send(5,1,600,282);
    assert(writes==3 && zero==282);
    nsThermocouple::Monitor reboot;
    assert(reboot.setup(manager,&dev,recovered));
    assert(recovered==282);
    float retained_legacy;std::memcpy(&retained_legacy,memory.data(),4);
    assert(retained_legacy==280);
    fail_read=true;
    nsThermocouple::Monitor broken;
    assert(!broken.setup(manager,&dev,recovered));
}
