// SPDX-License-Identifier: Apache-2.0
#include "luna_os/driver/mcu/shared/cSharedMemory.hpp"
#include <cassert>
#include "luna_os/rtc/cLunaRtc.hpp"
#include <cstring>
#include "common/cMemArena.hpp"
using namespace nsLunaPLC;
static bool locked;
static bool lock(uint32_t& k){k=0;if(locked)return false;locked=true;return true;}
static void unlock(uint32_t){locked=false;}
static sSharedState state;
int main(){
 // RTC owner data stays private; only its fixed snapshot is shared with Core1.
 {sSharedState rtcState{};cSharedMemory owner(rtcState,lock,unlock),peer(rtcState,lock,unlock);
  uint8_t cohort[32]{};owner.initialize(2);
  assert(owner.registerCore({"Core0",0,ecCoreType::mainCore},cohort)==ecSharedResult::ok);
  uint32_t privateEntry,reportEntry;
  assert(owner.reserve("/system/rtc/state",0x52544302,0,1,sizeof(nsRTC::sRtcState),privateEntry)==ecSharedResult::ok);
  assert(owner.reserve("/system/rtc/report",0x52544301,0,3,sizeof(nsRTC::sRtcSnapshot),reportEntry)==ecSharedResult::ok);
  assert(peer.registerCore({"Core1",1,ecCoreType::auxiliaryCore},cohort)==ecSharedResult::ok);
  owner.ready();peer.ready();assert(owner.seal()==ecSharedResult::ok);
  uint32_t found;assert(peer.find("/system/rtc/state",0x52544302,found)==ecSharedResult::denied);
  assert(peer.find("/system/rtc/report",0x52544301,found)==ecSharedResult::ok && found==reportEntry);
  nsRTC::sRtcSnapshot report{},copy{};report.timestamp=2147483648LL;report.correction=-7;
  assert(owner.write(reportEntry,&report,sizeof(report))==ecSharedResult::ok);
  assert(peer.read(reportEntry,&copy,sizeof(copy))==ecSharedResult::ok);
  assert(copy.timestamp==report.timestamp && copy.correction==-7);
  assert(peer.write(reportEntry,&report,sizeof(report))==ecSharedResult::denied);
 }
 alignas(8) uint8_t storage[40]{};
 nsLuna_MemArena::cMemArena arena(storage+1,31);
 auto* aligned=arena.allocate(8,8);assert(aligned&&reinterpret_cast<uintptr_t>(aligned)%8==0);
 auto used=arena.get_used();assert(!arena.allocate(SIZE_MAX,8)&&arena.get_used()==used);
 assert(!arena.allocate(1,3));
 uint8_t version[32]{}; cSharedMemory main(state,lock,unlock),aux(state,lock,unlock);
 main.initialize(2);
 assert(main.registerCore({"plc",3,ecCoreType::mainCore},version)==ecSharedResult::ok);
 assert(aux.registerCore({"net",7,ecCoreType::auxiliaryCore},version)==ecSharedResult::ok);
 uint32_t entry;
 assert(main.reserve("/test/value",1,3,(1<<3)|(1<<7),4,entry)==ecSharedResult::ok);
 uint32_t v=23,out=0;
 assert(aux.write(entry,&v,4)==ecSharedResult::denied);
 assert(main.write(entry,&v,4)==ecSharedResult::ok);
 assert(aux.read(entry,&out,4)==ecSharedResult::ok&&out==23);
 uint32_t generation=0;assert(aux.read(entry,&out,4,&generation)==ecSharedResult::ok&&generation==1);
 assert(state.entries[entry].generation==1);
 assert(main.write(entry,&v,4)==ecSharedResult::ok&&state.entries[entry].generation==1);
 main.ready();aux.ready();assert(main.allReady());assert(main.seal()==ecSharedResult::ok);
 assert(main.reserve("/late",1,3,0,4,entry)==ecSharedResult::sealed);
 for(unsigned i=0;i<10;++i){sSystemMessage m{7,3,uint8_t(i==5?9:1),0,i,{}};assert(main.send(m)==ecSharedResult::ok);}
 sSystemMessage m{7,3,0,0,99,{}};assert(main.send(m)==ecSharedResult::full);
 assert(aux.receive(m)==ecSharedResult::ok&&m.id==5);
 assert(aux.receive(m)==ecSharedResult::ok&&m.id==0);
 assert(state.highWater==10&&state.rejected==1);
 state.clockLow=0xffffffff;main.tick();assert(main.time()==0x100000000ULL&&aux.time()==main.time());
 const auto coherent=aux.time();state.clockSequence|=1U;state.clockLow=123;
 assert(aux.time()==coherent);++state.clockSequence;
 state.clockLow=6;state.clockHigh=0;v=55;
 assert(aux.request(entry,&v,4)==ecSharedResult::ok);state.clockLow=10;main.applyRequests();
 assert(main.read(entry,&out,4)==ecSharedResult::ok&&out==55);
 state.clockLow=16;v=88;assert(aux.request(entry,&v,4)==ecSharedResult::ok);
 state.clockLow=22;main.expireRequests();main.applyRequests();
 assert(main.read(entry,&out,4)==ecSharedResult::ok&&out==55&&state.expired==1);
 // Last published request wins; expiry is valid across the 32-bit-ms boundary.
 state.clockLow=26;v=90;assert(aux.request(entry,&v,4)==ecSharedResult::ok);
 v=91;assert(aux.request(entry,&v,4)==ecSharedResult::ok);state.clockLow=30;main.applyRequests();
 assert(main.read(entry,&out,4)==ecSharedResult::ok&&out==91);
 state.clockHigh=1;state.clockLow=0;v=99;
 assert(aux.request(entry,&v,4)==ecSharedResult::ok);
 state.clockHigh=1;state.clockLow=4;main.applyRequests();
 assert(main.read(entry,&out,4)==ecSharedResult::ok&&out==99);
 state.running=1;main.supervise();state.clockLow+=99;main.supervise();assert(!main.fatal());
 state.clockLow+=1;main.supervise();assert(main.fatal()==uint32_t(ecCoreFault::subCoreNotWorking));
 main.initialize(2);cSharedMemory a(state,lock,unlock),b(state,lock,unlock);
 assert(a.registerCore({"a",0,ecCoreType::mainCore},version)==ecSharedResult::ok);
 assert(b.registerCore({"b",0,ecCoreType::auxiliaryCore},version)==ecSharedResult::invalid);assert(a.fatal());
 main.initialize(2);cSharedMemory c(state,lock,unlock),d(state,lock,unlock);
 c.registerCore({"a",0,ecCoreType::mainCore},version);
 assert(d.registerCore({"b",1,ecCoreType::mainCore},version)==ecSharedResult::invalid);assert(c.fatal());
 main.initialize(2);cSharedMemory e(state,lock,unlock),f(state,lock,unlock);
 e.registerCore({"a",0,ecCoreType::mainCore},version);version[0]=1;
 assert(f.registerCore({"b",1,ecCoreType::auxiliaryCore},version)==ecSharedResult::invalid);assert(e.fatal());
 for(auto& core:state.cores)core.fatal=0;
 locked=true;assert(e.send(m)==ecSharedResult::busy);e.publishFatal(ecCoreFault::localFatal);assert(e.fatal());locked=false;
}
