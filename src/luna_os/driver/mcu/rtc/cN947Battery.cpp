// SPDX-License-Identifier: Apache-2.0
#include "cN947Battery.hpp"
#include "luna_os/rtc/cBatteryEvaluation.hpp"
#include <fsl_device_registers.h>
#include <fsl_port.h>
#include <fsl_clock.h>
namespace nsLunaPLC::nsRTC {
namespace {bool claimed=false;}
void cN947Battery::cutoff(k_timer* timer) noexcept {
    auto* self=static_cast<cN947Battery*>(k_timer_user_data_get(timer));
    GPIO0->PCOR=(1UL<<31)|(1UL<<21);
    self->cut_.store(true,std::memory_order_relaxed);
}
ecResult cN947Battery::book() noexcept {
    if(booked_ || claimed)return ecResult::invalid;
    adc_=DEVICE_DT_GET(DT_NODELABEL(lpadc0));
    if(!device_is_ready(adc_))return ecResult::io_error;
    CLOCK_EnableClock(kCLOCK_Gpio0);CLOCK_EnableClock(kCLOCK_Port0);
    GPIO0->PCOR=(1UL<<31)|(1UL<<21);
    GPIO0->PDDR|=(1UL<<31)|(1UL<<21);
    PORT_SetPinMux(PORT0,21,kPORT_MuxAlt0);PORT_SetPinMux(PORT0,31,kPORT_MuxAlt0);
    adc_channel_cfg cfg{};cfg.gain=ADC_GAIN_1;cfg.reference=ADC_REF_EXTERNAL0;
    cfg.acquisition_time=ADC_ACQ_TIME(ADC_ACQ_TIME_TICKS,131);cfg.channel_id=0;cfg.input_positive=14;
    if(adc_channel_setup(adc_,&cfg))return ecResult::io_error;
    sequence_.channels=1;sequence_.buffer=&raw_;sequence_.buffer_size=sizeof(raw_);sequence_.resolution=12;
    k_poll_signal_init(&signal_);k_timer_init(&cutoff_,cutoff,nullptr);k_timer_user_data_set(&cutoff_,this);
    claimed=true;booked_=true;return ecResult::ok;
}
ecResult cN947Battery::start(bool load,uint64_t now) noexcept {
    if(!booked_ || phase_)return ecResult::invalid;
    if(adc_pending_){unsigned signaled;int result;k_poll_signal_check(&signal_,&signaled,&result);
        if(!signaled)return ecResult::busy;
        adc_pending_=false;}
    load_=load;cut_.store(false,std::memory_order_relaxed);unloaded_=0;
    GPIO0->PCOR=1UL<<31;GPIO0->PSOR=1UL<<21;due_=now+50;phase_=1;return ecResult::ok;
}
ecResult cN947Battery::sample(uint16_t& mv) noexcept {
    if(!adc_pending_){k_poll_signal_reset(&signal_);
        if(adc_read_async(adc_,&sequence_,&signal_))return ecResult::io_error;
        adc_pending_=true;return ecResult::busy;}
    unsigned signaled;int result;k_poll_signal_check(&signal_,&signaled,&result);
    if(!signaled)return ecResult::busy;
    adc_pending_=false;
    if(result || raw_<0 || raw_>=4095)return ecResult::io_error;
    mv=(uint32_t(raw_)*6600U+2048U)/4096U;return ecResult::ok;
}
void cN947Battery::abort() noexcept {
    GPIO0->PCOR=(1UL<<31)|(1UL<<21);k_timer_stop(&cutoff_);phase_=0;
    // An outstanding Zephyr ADC owns its buffer until signal completion; never
    // start a second conversion while it remains outstanding after timeout.
}
ecResult cN947Battery::poll(uint64_t now,sBatteryReport& report) noexcept {
    if(!phase_)return ecResult::invalid;
    if(cut_.load(std::memory_order_relaxed) || now>due_+100){
        abort();report.measured_ms=now;report.reason=ecBatteryReason::technical_error;return ecResult::timeout;}
    if(now<due_)return ecResult::busy;
    uint16_t mv=0;const auto result=sample(mv);
    if(result==ecResult::busy)return result;
    if(result!=ecResult::ok){abort();report.measured_ms=now;report.reason=ecBatteryReason::technical_error;return result;}
    if(phase_==1){unloaded_=mv;
        if(load_ && mv>=2700){
            k_timer_start(&cutoff_,K_MSEC(200),K_NO_WAIT);GPIO0->PSOR=1UL<<31;
            due_=now+100;phase_=2;return ecResult::busy;
        }
    }
    report.measured_ms=now;report.unloaded_mv=unloaded_;report.voltage_valid=true;
    report.reason=ecBatteryReason::voltage;
    report.state=evaluateCr2032(unloaded_,phase_==2,mv);
    if(unloaded_<500)report.reason=ecBatteryReason::absent_or_depleted;
    if(phase_==2){report.loaded_mv=mv;report.load_valid=true;report.reason=ecBatteryReason::loaded;
}
    abort();return ecResult::ok;
}
}
