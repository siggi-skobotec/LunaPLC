// SPDX-License-Identifier: Apache-2.0
#include "cN947Rtc.hpp"
#include <fsl_device_registers.h>
#include "cN947RtcClock.h"
#include <zephyr/irq.h>
#include <zephyr/devicetree.h>
namespace nsLunaPLC::nsRTC {
namespace {
cN947Rtc* owner=nullptr;
void rtcIsr(const void* p){cN947Rtc::interrupt(p);}
// RM 57.3.7: unlock ONLY when locked. Two attempts, never hardware-state loop.
bool unlock() {
    for(unsigned i=0;i<2;++i){
        if(!(RTC0->STATUS&RTC_STATUS_WRITE_PROT_EN_MASK))return true;
        auto* status=reinterpret_cast<volatile uint8_t*>(&RTC0->STATUS);
        *status=0;*status=0x40;*status=0xc0;*status=0x80;
    }
    return !(RTC0->STATUS&RTC_STATUS_WRITE_PROT_EN_MASK);
}
void lock(){*reinterpret_cast<volatile uint8_t*>(&RTC0->STATUS)=0x80;}
bool marked(){return RTC0->DST_HOUR==0x1513 && RTC0->DST_MONTH==0x090b && (RTC0->DST_DAY&0xfff8)==0x1710 && (RTC0->DST_DAY&7)<=4;}
cDateTime decode(uint16_t ym,uint16_t days,uint16_t hm,uint16_t seconds) {
    return {static_cast<uint16_t>(2112+static_cast<int8_t>(ym>>8)),static_cast<uint8_t>(ym&15),
        static_cast<uint8_t>(days&31),static_cast<uint8_t>((hm>>8)&31),static_cast<uint8_t>(hm&63),static_cast<uint8_t>(seconds&63)};
}
}
ecResult cN947Rtc::book() noexcept {
    if(booked_ || owner)return ecResult::invalid;
    if(!N947_EnableRtcAccessClock())return ecResult::io_error;
    (void)RTC0->STATUS; // Safe access probe, no mux/calendar mutation.
    owner=this;booked_=true;
    IRQ_CONNECT(RTC_IRQn,3,rtcIsr,nullptr,0);
    return ecResult::ok;
}
ecResult cN947Rtc::activate() noexcept {
    if(!N947_RtcAccessClockReady())return ecResult::io_error;
    if(active_)return ecResult::ok;
    if(!(VBAT0->STATUSA&VBAT_STATUSA_OSC_RDY_MASK))return ecResult::io_error;
    const auto key=irq_lock();
    if(!unlock()){irq_unlock(key);return ecResult::io_error;}
    RTC0->CTRL=(RTC0->CTRL|RTC_CTRL_CLK_SEL_MASK)&~RTC_CTRL_DST_EN_MASK;
    RTC0->IER=RTC_IER_IE_1HZ_MASK;RTC0->ISR=0xfffc;
    lock();active_=true;
    irq_enable(RTC_IRQn);irq_unlock(key);return ecResult::ok;
}

void cN947Rtc::interrupt(const void*) noexcept {
    if(!owner)return;
    if(!N947_RtcAccessClockReady()){irq_disable(RTC_IRQn);owner->irq_fault_.store(true,std::memory_order_relaxed);return;}
    const auto key=irq_lock();
    if(!unlock()) {irq_disable(RTC_IRQn);owner->irq_fault_.store(true,std::memory_order_relaxed);irq_unlock(key);return;}
    if(RTC0->ISR&RTC_ISR_IS_1HZ_MASK){RTC0->ISR=RTC_ISR_IS_1HZ_MASK;owner->ticks_.fetch_add(1,std::memory_order_relaxed);}
    lock();irq_unlock(key);
}
ecResult cN947Rtc::read(uint64_t now,sTimeSample& out) noexcept {
    if(!booked_)return ecResult::invalid;
    if(!(VBAT0->STATUSA&VBAT_STATUSA_OSC_RDY_MASK))return ecResult::io_error;
    const auto activation=activate();if(activation!=ecResult::ok)return activation;
    if(!marked())return ecResult::invalid;
    uint16_t ym,days,hm,sec;bool stable;
    const auto key=irq_lock();
    if(RTC0->STATUS&RTC_STATUS_INVAL_BIT_MASK){irq_unlock(key);return ecResult::busy;}
    sec=RTC0->SECONDS;hm=RTC0->HOURMIN;days=RTC0->DAYS;ym=RTC0->YEARMON;
    stable=!(RTC0->STATUS&RTC_STATUS_INVAL_BIT_MASK) && sec==RTC0->SECONDS;
    irq_unlock(key);
    if(!stable)return ecResult::busy;
    int64_t timestamp;const auto result=toTimestamp(decode(ym,days,hm,sec),ecTimeZone::UTC,timestamp);
    if(result!=ecResult::ok)return result;
    if(irq_fault_.load(std::memory_order_relaxed)) {
        const auto irqkey=irq_lock();
        if(unlock()){RTC0->ISR=RTC_ISR_IS_1HZ_MASK;lock();irq_fault_.store(false,std::memory_order_relaxed);irq_enable(RTC_IRQn);}
        irq_unlock(irqkey);
    }
    out={timestamp,now};return ecResult::ok;
}
ecResult cN947Rtc::write(int64_t t) noexcept {
    cDateTime d;auto r=fromTimestamp(t,ecTimeZone::UTC,d);
    if(r!=ecResult::ok)return r;
    if(d.year<1984 || d.year>2239)return ecResult::out_of_range;
    if(!booked_ || !(VBAT0->STATUSA&VBAT_STATUSA_OSC_RDY_MASK))return ecResult::io_error;
    const auto activation=activate();if(activation!=ecResult::ok)return activation;
    const auto key=irq_lock();
    if(RTC0->STATUS&RTC_STATUS_INVAL_BIT_MASK){irq_unlock(key);return ecResult::busy;}
    if(!unlock()){irq_unlock(key);return ecResult::io_error;}
    const uint16_t retained=marked()?RTC0->DST_DAY:0x1710;
    RTC0->DST_HOUR=0; // Invalidate before changing any calendar field.
    RTC0->YEARMON=RTC_YEARMON_YROFST(static_cast<uint8_t>(d.year-2112))|RTC_YEARMON_MON_CNT(d.month);
    RTC0->DAYS=RTC_DAYS_DOW(d.weekday%7)|RTC_DAYS_DAY_CNT(d.day);
    RTC0->HOURMIN=RTC_HOURMIN_HOUR_CNT(d.hour)|RTC_HOURMIN_MIN_CNT(d.minute);
    RTC0->SECONDS=RTC_SECONDS_SEC_CNT(d.second);
    RTC0->DST_MONTH=0x090b;RTC0->DST_DAY=retained;RTC0->DST_HOUR=0x1513;
    lock();irq_unlock(key);
    sTimeSample verification{};
    const auto result=read(0,verification);
    if(result!=ecResult::ok)return result;
    return verification.timestamp>=t && verification.timestamp<=t+1?ecResult::ok:ecResult::io_error;
}
bool cN947Rtc::lastLoad(int64_t& t,ecBatteryState& state) noexcept {
    if(!booked_ || !N947_RtcAccessClockReady() || !marked())return false;
    state=static_cast<ecBatteryState>(RTC0->DST_DAY&7);
    if(state==ecBatteryState::unknown)return false;
    return toTimestamp(decode(RTC0->ALM_YEARMON,RTC0->ALM_DAYS,RTC0->ALM_HOURMIN,RTC0->ALM_SECONDS),ecTimeZone::UTC,t)==ecResult::ok;
}
ecResult cN947Rtc::storeLastLoad(int64_t t,ecBatteryState state) noexcept {
    if(!booked_ || !N947_RtcAccessClockReady())return ecResult::io_error;
    if(!marked() || state==ecBatteryState::unknown || state>ecBatteryState::prefail)return ecResult::invalid;
    cDateTime d;if(fromTimestamp(t,ecTimeZone::UTC,d)!=ecResult::ok || d.year<1984 || d.year>2239)return ecResult::out_of_range;
    auto key=irq_lock();if(!unlock()){irq_unlock(key);return ecResult::io_error;}
    RTC0->ALM_DAYS=0;
    RTC0->ALM_YEARMON=RTC_ALM_YEARMON_ALM_YEAR(static_cast<uint8_t>(d.year-2112))|RTC_ALM_YEARMON_ALM_MON(d.month);
    RTC0->ALM_HOURMIN=RTC_ALM_HOURMIN_ALM_HOUR(d.hour)|RTC_ALM_HOURMIN_ALM_MIN(d.minute);
    RTC0->ALM_SECONDS=RTC_ALM_SECONDS_ALM_SEC(d.second);
    RTC0->DST_DAY=0x1710|static_cast<uint8_t>(state);
    RTC0->ALM_DAYS=RTC_ALM_DAYS_ALM_DAY(d.day);
    lock();irq_unlock(key);
    int64_t retained=0;ecBatteryState retained_state=ecBatteryState::unknown;
    return lastLoad(retained,retained_state) && retained==t && retained_state==state?ecResult::ok:ecResult::io_error;
}
}
