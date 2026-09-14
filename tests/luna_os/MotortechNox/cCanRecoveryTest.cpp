// SPDX-License-Identifier: Apache-2.0
#include <cassert>
#include <cerrno>
#include <luna_os/driver/device/motortech_nox/cMotortechNox.hpp>
#include <luna_os/driver/device/motortech_nox/cCanProbePolicy.hpp>
using namespace nsLunaPLC::nsDevice;
device dev;
TxCallback tx=nullptr;
void* tx_arg=nullptr;
RxCallback rx=nullptr;
void* rx_arg=nullptr;
unsigned sends=0, stops=0, starts=0, ack=0;
int send_error=0, stop_error=0, start_error=0;
bool immediate=false;
can_state state=CAN_STATE_ERROR_ACTIVE;
can_frame last_frame;
int can_stop(const device*) {
    ++stops;
    if(tx) { auto cb=tx; tx=nullptr; cb(&dev,-ENETDOWN,tx_arg); }
    return stop_error;
}
int can_start(const device*) { ++starts; ack=0; return start_error; }
int can_set_mode(const device*,int) { return 0; }
int can_set_bitrate(const device*,unsigned) { return 0; }
int can_add_rx_filter(const device*,RxCallback cb,void* arg,const can_filter*) { rx=cb;rx_arg=arg;return 0; }
void can_remove_rx_filter(const device*,int) {}
int can_send(const device*,const can_frame* f,int,TxCallback cb,void* arg) {
    ++sends;last_frame=*f;
    if(send_error) return send_error;
    if(immediate) cb(&dev,0,arg); else { assert(!tx);tx=cb;tx_arg=arg; }
    return 0;
}
int can_get_state(const device*,can_state* s,can_bus_err_cnt*) { *s=state;return 0; }
uint32_t can_stats_get_ack_errors(const device*) { return ack; }
struct Fixture {
    cMotortechNoxSensor a,b;
    cMotortechNoxCanBus bus;
    explicit Fixture(unsigned offset=0) {
        tx=nullptr; sends=stops=starts=ack=0; send_error=stop_error=start_error=0;
        immediate=false;state=CAN_STATE_ERROR_ACTIVE;
        assert(a.setup(3,0x51));assert(b.setup(2,0x52));
        assert(bus.setup(dev,a,b,offset));stops=starts=0;
    }
};
int main() {
    {
        Fixture f(500);
        f.bus.process(100);f.bus.process(599);assert(sends==0);
        f.bus.process(600);assert(sends==1);
        assert(last_frame.id==0x18FEDF00 && last_frame.data[7]==0xF0); // no heat permission
        f.bus.process(849);assert(sends==1&&stops==0);
        ack=15;f.bus.process(850);assert(stops==0&&jobs.size()==1);
        assert(f.bus.diagnostics().recovery_state==1);
        run_jobs();assert(stops==1&&tx==nullptr);
        assert(f.bus.diagnostics().ack_errors==15);
        f.bus.process(3349);assert(starts==0);
        f.bus.process(3350);run_jobs();assert(starts==1);
        f.bus.process(3360);assert(sends==2);
        assert(f.bus.diagnostics().recovery_count==1);
        assert(f.bus.diagnostics().ack_errors==15);
    }
    {
        Fixture f;immediate=true;
        f.bus.process(0);assert(!f.bus.diagnostics().tx_pending);
        f.bus.process(1999);assert(sends==1);
        f.bus.process(2000);assert(sends==2&&stops==0);
    }
    {
        Fixture f;send_error=-EAGAIN;
        f.bus.process(0);assert(!f.bus.diagnostics().tx_pending);
        f.bus.process(250);assert(jobs.empty());
        assert(f.bus.diagnostics().last_tx_error==-EAGAIN);
    }
    {
        Fixture f;f.bus.process(0);
        can_frame frame{};frame.id=0x18F00E51;frame.dlc=8;frame.flags=CAN_FRAME_IDE;
        rx(&dev,&frame,rx_arg);f.bus.process(250);
        assert(jobs.empty()); // even unpowered/raw recent RX protects a live peer
        f.bus.process(749);assert(jobs.empty());
        f.bus.process(750);assert(jobs.size()==1);run_jobs();
    }
    {
        Fixture f;state=CAN_STATE_BUS_OFF;
        f.bus.process(0);assert(jobs.size()==1);stop_error=-ETIMEDOUT;run_jobs();
        f.bus.process(5000);assert(f.bus.diagnostics().recovery_state==4);
        assert(f.bus.diagnostics().recovery_errors==1&&sends==0);
        f.bus.process(10000);assert(jobs.empty()&&stops==1);
    }
    assert(!sCanProbePolicy::recover(true,true,10000,true));
    assert(sCanProbePolicy::due(5,UINT32_MAX-1));
}
