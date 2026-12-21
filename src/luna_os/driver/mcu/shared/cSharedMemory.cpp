// SPDX-License-Identifier: Apache-2.0
#include "cSharedMemory.hpp"
#include <cstring>
#include <new>
#include "common/cMemArena.hpp"
namespace nsLunaPLC {
namespace {
uint32_t get(const uint32_t& v) { return __atomic_load_n(&v,__ATOMIC_ACQUIRE); }
void put(uint32_t& v,uint32_t n) { __atomic_store_n(&v,n,__ATOMIC_RELEASE); }
struct Guard { cSharedMemory::Unlock release; uint32_t key=0; bool held;
 Guard(cSharedMemory::TryLock l,cSharedMemory::Unlock u):release(u),held(l(key)){}
 ~Guard(){if(held)release(key);} };
}
void cSharedMemory::initialize(uint32_t expected) noexcept {
    uint32_t boots=0, fault=0, core=0;uint64_t previousMs=0;
    if(get(s_.magic)==0x4c53484d&&s_.abi==2){
        boots=s_.bootCount;previousMs=(s_.clockSequence&1U)?0:((uint64_t(s_.clockHigh)<<32)|s_.clockLow);
        for(auto& c:s_.cores)if(c.fatal){fault=c.fatal;core=c.present?c.number:UINT32_MAX;break;}
    }
    std::memset(&s_,0,sizeof(s_)); s_.abi=2; s_.expected=expected;
    s_.bootCount=boots+1;s_.previousFault=fault;s_.previousCore=core;s_.previousMs=previousMs;
    put(s_.magic,0x4c53484d);
}
ecSharedResult cSharedMemory::registerCore(sCoreIdentity id,const uint8_t cohort[32]) noexcept {
    if(get(s_.magic)!=0x4c53484d || s_.abi!=2 || !id.name || std::strlen(id.name)>=24 ||
       id.number>=32 || (id.type!=ecCoreType::mainCore && id.type!=ecCoreType::auxiliaryCore)) return ecSharedResult::invalid;
    Guard g(lock_,unlock_); if(!g.held)return ecSharedResult::busy;
    if(s_.sealed){publishFatal(ecCoreFault::restart);return ecSharedResult::sealed;}
    uint32_t free=4; ecCoreFault failure=ecCoreFault::none;
    for(uint32_t i=0;i<4;++i){auto& c=s_.cores[i];
      if(!c.present){if(free==4)free=i;continue;}
      if(c.number==id.number)failure=ecCoreFault::duplicateNumber;
      if(c.type==uint32_t(ecCoreType::mainCore)&&id.type==ecCoreType::mainCore)failure=ecCoreFault::duplicateMain;
      if(std::memcmp(c.cohort,cohort,32))failure=ecCoreFault::version;
    }
    // Even rejected registrants have to publish failure without owning a core slot.
    if(failure!=ecCoreFault::none){put(s_.cores[free<4?free:0].fatal,uint32_t(failure));return ecSharedResult::invalid;}
    if(free==4)return ecSharedResult::full;
    identity_=id; slot_=free; auto& c=s_.cores[free];
    c.number=id.number;c.type=uint32_t(id.type);std::strcpy(c.name,id.name);std::memcpy(c.cohort,cohort,32);put(c.present,1);
    return ecSharedResult::ok;
}
ecSharedResult cSharedMemory::ready() noexcept {if(!attached())return ecSharedResult::invalid;put(s_.cores[slot_].ready,1);return ecSharedResult::ok;}
bool cSharedMemory::allReady() const noexcept {
 uint32_t n=0,m=0;for(auto& c:s_.cores)if(get(c.present)){n++;m+=c.type==uint32_t(ecCoreType::mainCore);if(!get(c.ready))return false;}
 return n==s_.expected&&m==1&&!fatal();
}
ecSharedResult cSharedMemory::seal() noexcept {
 if(!attached()||!isMain())return ecSharedResult::invalid;
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 if(!allReady())return ecSharedResult::invalid;
 uint32_t participants=0;for(auto& c:s_.cores)if(c.present)participants|=1UL<<c.number;
 for(unsigned i=0;i<s_.entryCount;++i)if((s_.entries[i].readers&~participants)||!(participants&(1UL<<s_.entries[i].owner))){
  publishFatal(ecCoreFault::invariant);return ecSharedResult::invalid;}
 put(s_.sealed,1);return ecSharedResult::ok;
}
void cSharedMemory::tick() noexcept {
 if(!attached()||!isMain())return;
 const uint32_t seq=get(s_.clockSequence);put(s_.clockSequence,seq+1);
 uint32_t lo=get(s_.clockLow)+1;put(s_.clockLow,lo);if(!lo)put(s_.clockHigh,get(s_.clockHigh)+1);
 put(s_.clockSequence,seq+2);
}
uint64_t cSharedMemory::time() const noexcept {
 // Serialize the core-local fallback against shell/thread/ISR preemption.
 const uint32_t key = localLock_ ? localLock_() : 0;
 for(unsigned i=0;i<3;++i){auto a=get(s_.clockSequence);if(a&1)continue;
  auto lo=get(s_.clockLow),hi=get(s_.clockHigh);auto b=get(s_.clockSequence);
  if(a==b){cachedTime_=(uint64_t(hi)<<32)|lo;break;}}
 const auto value = cachedTime_;
 if(localUnlock_) localUnlock_(key);
 return value;
}
void cSharedMemory::completed() noexcept {if(attached())put(s_.cores[slot_].progress,get(s_.cores[slot_].progress)+1);}
void cSharedMemory::supervise() noexcept {
 if(!isMain()||!get(s_.running)||get(s_.maintenance))return;
 const uint32_t now=uint32_t(time());
 for(unsigned i=0;i<4;++i)if(get(s_.cores[i].present)&&i!=slot_){auto p=get(s_.cores[i].progress);
  if(!supervised_||p!=observed_[i]){observed_[i]=p;lastProgress_[i]=now;}
  else if(now-lastProgress_[i]>=100)publishFatal(ecCoreFault::subCoreNotWorking);}
 supervised_=true;
}
void cSharedMemory::publishFatal(ecCoreFault r) noexcept {
 const uint32_t key=localLock_?localLock_():0;
 auto& f=s_.cores[attached()?slot_:0].fatal;
 if(!get(f))put(f,uint32_t(r));
 if(localUnlock_)localUnlock_(key);
}
uint32_t cSharedMemory::fatal() const noexcept {for(auto& c:s_.cores){auto f=get(c.fatal);if(f)return f;}return 0;}
void cSharedMemory::maintain() noexcept {if(isMain())put(s_.maintenance,1);}
ecSharedResult cSharedMemory::send(const sSystemMessage& m) noexcept {
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 if(!attached()||m.sender!=number())return ecSharedResult::denied;
 bool recipient=false;for(auto& c:s_.cores)recipient|=c.present&&c.number==m.recipient;
 if(!recipient)return ecSharedResult::invalid;
 for(unsigned i=0;i<10;++i)if(!s_.messageUsed[i]){s_.messages[i]=m;s_.messageUsed[i]=1;
  const auto queued=get(s_.queued)+1;put(s_.queued,queued);
  if(queued>get(s_.highWater))put(s_.highWater,queued);
  return ecSharedResult::ok;}
 put(s_.rejected,get(s_.rejected)+1);return ecSharedResult::full;
}
ecSharedResult cSharedMemory::receive(sSystemMessage& m) noexcept {
 if(!attached())return ecSharedResult::denied;
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 unsigned best=10;for(unsigned i=0;i<10;++i)if(s_.messageUsed[i]&&s_.messages[i].recipient==number()&&
  (best==10||s_.messages[i].priority>s_.messages[best].priority))best=i;
 if(best==10)return ecSharedResult::invalid;
 m=s_.messages[best];
 // Compact to preserve FIFO within priority despite slot reuse.
 for(unsigned i=best;i<9;++i){s_.messages[i]=s_.messages[i+1];s_.messageUsed[i]=s_.messageUsed[i+1];}
 s_.messageUsed[9]=0;put(s_.queued,get(s_.queued)-1);
  return ecSharedResult::ok;
}
bool cSharedMemory::allowed(const sSharedEntry& e) const noexcept {return attached()&&(e.readers&(1UL<<number()));}
ecSharedResult cSharedMemory::reserve(const char* p,uint32_t t,uint32_t owner,uint32_t readers,uint32_t bytes,uint32_t& entry) noexcept {
 if(!p||p[0]!='/'||std::strlen(p)>=64||!bytes||owner>=32)return ecSharedResult::invalid;
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 if(s_.sealed)return ecSharedResult::sealed;
 if(!attached()||!isMain())return ecSharedResult::denied;
 for(unsigned i=0;i<s_.entryCount;++i)if(!std::strcmp(s_.entries[i].path,p))return ecSharedResult::invalid;
 if(s_.entryCount>=24 || s_.used>sizeof(s_.arena))return ecSharedResult::full;
 nsLuna_MemArena::cMemArena arena(s_.arena+s_.used,sizeof(s_.arena)-s_.used);
 auto* block=static_cast<uint8_t*>(arena.allocate(bytes,8));
 if(!block)return ecSharedResult::full;
 const auto off=uint32_t(block-s_.arena);
 entry=s_.entryCount++;auto& e=s_.entries[entry];std::strcpy(e.path,p);e.type=t;e.owner=owner;
 e.readers=readers|(1UL<<owner);e.offset=off;e.size=bytes;s_.used=off+bytes;return ecSharedResult::ok;
}
ecSharedResult cSharedMemory::find(const char* p,uint32_t t,uint32_t& entry) noexcept {
 if(!p)return ecSharedResult::invalid;
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 for(unsigned i=0;i<s_.entryCount;++i)if(!std::strcmp(s_.entries[i].path,p)){
 if(s_.entries[i].type!=t)return ecSharedResult::invalid;
 if(!allowed(s_.entries[i]))return ecSharedResult::denied;
 entry=i;return ecSharedResult::ok;}return ecSharedResult::invalid;
}
ecSharedResult cSharedMemory::read(uint32_t i,void* out,uint32_t bytes,uint32_t* generation) noexcept {
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 if(i>=s_.entryCount||!out||bytes!=s_.entries[i].size)return ecSharedResult::invalid;
 auto& e=s_.entries[i];if(!allowed(e))return ecSharedResult::denied;std::memcpy(out,s_.arena+e.offset,bytes);
 if(generation)*generation=e.generation;
 return ecSharedResult::ok;
}
ecSharedResult cSharedMemory::write(uint32_t i,const void* in,uint32_t bytes) noexcept {
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 if(i>=s_.entryCount||!in||bytes!=s_.entries[i].size)return ecSharedResult::invalid;
 auto& e=s_.entries[i];if(!attached()||e.owner!=number())return ecSharedResult::denied;
 if(std::memcmp(s_.arena+e.offset,in,bytes)){std::memcpy(s_.arena+e.offset,in,bytes);++e.generation;}return ecSharedResult::ok;
}
void* cSharedMemory::delegate(uint32_t i) noexcept {
 if(get(s_.sealed)||i>=s_.entryCount||!allowed(s_.entries[i]))return nullptr;
 return s_.arena+s_.entries[i].offset;
}
ecSharedResult cSharedMemory::request(uint32_t e,const void* p,uint32_t n) noexcept {
 Guard g(lock_,unlock_);if(!g.held)return ecSharedResult::busy;
 auto now=time();if(now%10<6||e>=s_.entryCount||n>24||n!=s_.entries[e].size||!p||!allowed(s_.entries[e]))return ecSharedResult::invalid;
 unsigned free=5;for(unsigned i=0;i<5;++i){if(s_.requestUsed[i]&&s_.requests[i].entry==e){free=i;break;}if(!s_.requestUsed[i])free=i;}
 if(free==5)return ecSharedResult::full;
 auto& r=s_.requests[free];r.entry=e;r.epoch=now/10;r.length=n;
 std::memcpy(r.bytes,p,n);s_.requestUsed[free]=1;return ecSharedResult::ok;
}
void cSharedMemory::applyRequests() noexcept {
 Guard g(lock_,unlock_);if(!g.held)return;auto now=time();if(now%10>=2)return;
 for(unsigned i=0;i<5;++i)if(s_.requestUsed[i]){auto& r=s_.requests[i];auto& e=s_.entries[r.entry];
  if(uint32_t(r.epoch+1)==uint32_t(now/10)&&e.owner==number()){if(std::memcmp(s_.arena+e.offset,r.bytes,r.length)){
   std::memcpy(s_.arena+e.offset,r.bytes,r.length);++e.generation;}s_.requestUsed[i]=0;}}
}
void cSharedMemory::expireRequests() noexcept {
 if(!isMain())return;
 Guard g(lock_,unlock_);if(!g.held)return;auto now=time();
 for(unsigned i=0;i<5;++i)if(s_.requestUsed[i]&&int32_t(uint32_t(now/10)-s_.requests[i].epoch)>0&&now%10>=2){s_.requestUsed[i]=0;put(s_.expired,get(s_.expired)+1);}
}
}
