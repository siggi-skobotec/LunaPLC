// SPDX-License-Identifier: Apache-2.0
#include "cSharedMemory.hpp"
#include <zephyr/kernel.h>
#if defined(CONFIG_SOC_MCXN947_CPU0) || defined(CONFIG_SOC_MCXN947_CPU1)
#include <fsl_clock.h>
#include <fsl_device_registers.h>
#include <zephyr/irq.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/hwinfo.h>
#include <cstring>
#include "common/firmware/image_set.h"
namespace nsLunaPLC::shared {
static bool take(uint32_t& key) {
 key=irq_lock();if(!(MAILBOX->MUTEX&1U)){irq_unlock(key);return false;}__DMB();return true;
}
static void release(uint32_t key){__DMB();MAILBOX->MUTEX=1;irq_unlock(key);}
extern "C" { __attribute__((section(".luna_shared"),used)) sSharedState luna_shared_state; }
static_assert(sizeof(sSharedState)<=0x8000);
static uint32_t lockLocal(){return irq_lock();}
static void unlockLocal(uint32_t key){irq_unlock(key);}
static cSharedMemory manager(luna_shared_state,take,release,lockLocal,unlockLocal);
static bool active=false;
static void (*wake)(void*);static void* wakeContext;
cSharedMemory* instance() noexcept{return active?&manager:nullptr;}
static int readImage(void*,uint32_t off,void* out,size_t n){
 constexpr uintptr_t base=DT_REG_ADDR(DT_CHOSEN(zephyr_code_partition));
 constexpr size_t size=DT_REG_SIZE(DT_CHOSEN(zephyr_code_partition));
 if(off>size||n>size-off)return -1;
 std::memcpy(out,reinterpret_cast<void*>(base+off),n);return 0;
}
bool initialize(sCoreIdentity id) noexcept {
 CLOCK_EnableClock(kCLOCK_Mailbox);
#if defined(CONFIG_SOC_MCXN947_CPU0)
 // Physical bootstrap processor initializes while its peer is still in reset.
 MAILBOX->MUTEX=1;manager.initialize(2);
 (void)hwinfo_get_reset_cause(&manager.state().resetCause);
#endif
 uint8_t cohort[32];if(luna_image_cohort(readImage,nullptr,DT_REG_SIZE(DT_CHOSEN(zephyr_code_partition)),cohort))return false;
 ecSharedResult r=ecSharedResult::busy;
 for(unsigned i=0;i<100&&r==ecSharedResult::busy;++i){r=manager.registerCore(id,cohort);if(r==ecSharedResult::busy)k_msleep(1);}
 active=true;return r==ecSharedResult::ok;
}
bool awaitReady() noexcept {
 if(!active)return true;
 manager.ready();
 for(unsigned i=0;i<30000;++i){if(manager.fatal())return false;
  if(manager.isMain()&&manager.allReady()) {if(manager.seal()==ecSharedResult::ok)return true;}
  if(!manager.isMain()&&__atomic_load_n(&manager.state().sealed,__ATOMIC_ACQUIRE))return true;
  k_msleep(1);}
 manager.publishFatal(ecCoreFault::missingCore);return false;
}
#if defined(CONFIG_SOC_MCXN947_CPU1)
static void mailboxIsr(const void*) {
 MAILBOX->MBOXIRQ[1].IRQCLR=1;__DMB();if(wake)wake(wakeContext);
}
#endif
void startTick(void (*callback)(void*),void* ctx) noexcept {
 wake=callback;wakeContext=ctx;
#if defined(CONFIG_SOC_MCXN947_CPU1)
 IRQ_CONNECT(MAILBOX_IRQn,2,mailboxIsr,nullptr,0);
 MAILBOX->MBOXIRQ[1].IRQCLR=0xffffffffU;irq_enable(MAILBOX_IRQn);
#endif
 __atomic_store_n(&manager.state().running,1U,__ATOMIC_RELEASE);
}
void signalTick() noexcept {
#if defined(CONFIG_SOC_MCXN947_CPU0)
 __DMB();MAILBOX->MBOXIRQ[1].IRQSET=1;
#endif
}
void fatal(uint32_t) noexcept {
#if defined(CONFIG_SOC_MCXN947_CPU1)
 // Driver assertions can precede C++ constructors and core registration.
 // CPU0 initializes this plain shared storage before releasing CPU1.
 if(!active){
  if(__atomic_load_n(&luna_shared_state.magic,__ATOMIC_ACQUIRE)==0x4c53484d)
   __atomic_store_n(&luna_shared_state.cores[1].fatal,uint32_t(ecCoreFault::localFatal),__ATOMIC_RELEASE);
  __DSB();for(;;)__WFI();
 }
#else
 if(!active)return;
#endif
 if(!manager.fatal()) {
  manager.publishFatal(ecCoreFault::localFatal);
 }
 __DSB();
 if(manager.isMain())signalTick(); // Wake the peer even if the normal timer stops in FATAL.
 if(!manager.isMain()){
  SYSCON->PRESETCTRL2 |= SYSCON_PRESETCTRL2_ENET_RST_MASK;__DSB();
  for(;;)__WFI(); // Main sees latch or watchdog restarts the complete system.
 }
}
}
#else
namespace nsLunaPLC::shared {
cSharedMemory* instance() noexcept{return nullptr;}
bool initialize(sCoreIdentity) noexcept{return false;}
bool awaitReady() noexcept{return true;}
void startTick(void (*)(void*),void*) noexcept{}
void signalTick() noexcept{}
void fatal(uint32_t) noexcept{}
}
#endif

#include "common/cMemArena.hpp"
namespace nsLunaPLC::shared {
namespace {
bool userStorageSealed=false;
#if !defined(CONFIG_SOC_MCXN947_CPU0) && !defined(CONFIG_SOC_MCXN947_CPU1)
alignas(8) uint8_t localUserStorage[CONFIG_LUNA_LOCAL_USER_MEMORY_SIZE]{};
nsLuna_MemArena::cMemArena localUserArena(localUserStorage,sizeof(localUserStorage));
#endif
}
void* allocateUserStorage(const char* path,uint32_t type,uint32_t bytes) noexcept {
    if(userStorageSealed)return nullptr;
    if(auto* m=instance()) {
        uint32_t entry;
        if(m->reserve(path,type,m->number(),1UL<<m->number(),bytes,entry)!=ecSharedResult::ok)return nullptr;
        return m->delegate(entry);
    }
#if !defined(CONFIG_SOC_MCXN947_CPU0) && !defined(CONFIG_SOC_MCXN947_CPU1)
    return localUserArena.allocate(bytes,8);
#else
    return nullptr;
#endif
}
uint32_t configuredCoreMask() noexcept {
#if defined(CONFIG_SOC_MCXN947_CPU0) || defined(CONFIG_SOC_MCXN947_CPU1)
    return (1UL<<0)|(1UL<<1); // N947 target configuration: Core0 and Core1.
#else
    return 1U;
#endif
}
void sealUserStorage() noexcept {userStorageSealed=true;}
}
