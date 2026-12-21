/* Luna-PLC 0.1.3
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/mdio.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/dns_resolve.h>
#include <zephyr/net/ethernet.h>
#include <zephyr/net/net_stats.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/shell/shell.h>
#include <zephyr/logging/log.h>
#include <fsl_device_registers.h>
#include "core_status.hpp"

LOG_MODULE_REGISTER(n947_net, LOG_LEVEL_INF);
static net_mgmt_event_callback address_cb;

static void address_event(net_mgmt_event_callback*, uint64_t event, net_if* iface)
{
    if (event != NET_EVENT_IPV4_DHCP_BOUND || iface->config.ip.ipv4 == nullptr) return;
    char address[NET_IPV4_ADDR_LEN];
    char gateway[NET_IPV4_ADDR_LEN];
    LOG_INF("DHCP bound: %s; router %s",
        net_addr_ntop(NET_AF_INET, &iface->config.dhcpv4.requested_ip, address, sizeof(address)),
        net_addr_ntop(NET_AF_INET, &iface->config.ip.ipv4->gw, gateway, sizeof(gateway)));
}

/* Diagnostic work stays in the shell thread; never stalls the heartbeat.
 * Fixed iteration count exercises the PCB's internal MDIO pull-up workaround. */
static int phy_check(const shell* sh, size_t, char**)
{
    const device* mdio = DEVICE_DT_GET(DT_NODELABEL(enet_mdio));
    if (!device_is_ready(mdio)) return -ENODEV;
    unsigned failures = 0;
    uint16_t id1 = 0, id2 = 0;
    for (unsigned i = 0; i < 100; ++i) {
        const int a = mdio_read(mdio, 0, 2, &id1);
        const int b = mdio_read(mdio, 0, 3, &id2);
        if (a || b || id1 != 0x0007 || (id2 & 0xfff0) != 0xc0f0) ++failures;
        k_msleep(1);
    }
    uint16_t status=0; (void)mdio_read(mdio,0,1,&status); (void)mdio_read(mdio,0,1,&status);
    shell_print(sh, "LAN8720 ID %04x:%04x; %u/100 failed reads; BMSR=%04x", id1, id2, failures,status);
    return failures ? -EIO : 0;
}
SHELL_CMD_REGISTER(phycheck, NULL, "Read LAN8720 PHY ID 100 times", phy_check);


#include "luna_os/cLuna.hpp"
#include "luna_os/driver/mcu/shared/cSharedDevice.hpp"
using namespace nsLunaPLC;
static volatile bool stallAuxiliary=false;
static uint32_t receivedReplies=0, markerAttempts=0, mainReportAddress=0, mainReportState=0;
static sDeviceChannel* diagnosticChannel=nullptr;
K_THREAD_STACK_DEFINE(networkWorkStack,2048);
static k_thread networkWorkThread;
static uint32_t observed(const uint32_t& value){return __atomic_load_n(&value,__ATOMIC_ACQUIRE);}
static int multicoreCommand(const shell* sh,size_t argc,char** argv) {
 auto* m=shared::instance();if(!m){shell_error(sh,"No shared runtime");return -ENODEV;}
 if(argc>=2&&!strcmp(argv[1],"stall")){stallAuxiliary=true;return 0;}
 if(argc>=2&&!strcmp(argv[1],"fatal")){m->publishFatal(ecCoreFault::localFatal);return 0;}
 if(argc>=2&&(!strcmp(argv[1],"report")||!strcmp(argv[1],"send")||!strcmp(argv[1],"command")||!strcmp(argv[1],"mainfatal")||!strcmp(argv[1],"mainstall"))){
  sSystemMessage msg{};msg.sender=m->number();msg.recipient=0;msg.priority=1;
  msg.id=!strcmp(argv[1],"report")?6:!strcmp(argv[1],"send")?1:!strcmp(argv[1],"command")?3:!strcmp(argv[1],"mainfatal")?4:5;
  uint32_t command=argc>2?strtoul(argv[2],nullptr,0):0;memcpy(msg.payload,&command,4);
  shell_print(sh,"send result=%u",unsigned(m->send(msg)));return 0;
 }
 auto& s=m->state();shell_print(sh,"ms=%llu sealed=%u fatal=%u shared=%u/%u queue=%u max=%u rejected=%u expired=%u",
   (unsigned long long)m->time(),s.sealed,m->fatal(),s.used,unsigned(sizeof(s.arena)),observed(s.queued),observed(s.highWater),observed(s.rejected),observed(s.expired));
 shell_print(sh,"boot=%u reset=0x%x previous-fault=%u core=%u ms=%llu",s.bootCount,s.resetCause,s.previousFault,s.previousCore,(unsigned long long)s.previousMs);
 for(auto& c:s.cores)if(observed(c.present))shell_print(sh,"core %u %s type=%u ready=%u progress=%u fatal=%u",c.number,c.name,c.type,observed(c.ready),observed(c.progress),observed(c.fatal));
 shell_print(sh,"replies=%u marker-attempts=%u",__atomic_load_n(&receivedReplies,__ATOMIC_RELAXED),__atomic_load_n(&markerAttempts,__ATOMIC_RELAXED));
 shell_print(sh,"main-report address=%08x state=%u",__atomic_load_n(&mainReportAddress,__ATOMIC_RELAXED),__atomic_load_n(&mainReportState,__ATOMIC_RELAXED));
 if(diagnosticChannel)shell_print(sh,"command=%u requested=%u ack=%u",__atomic_load_n(&diagnosticChannel->command,__ATOMIC_ACQUIRE),__atomic_load_n(&diagnosticChannel->requestedCommand,__ATOMIC_ACQUIRE),__atomic_load_n(&diagnosticChannel->acknowledgement,__ATOMIC_ACQUIRE));
 uint32_t id;if(m->find("/dev/ethernet/0/report",1,id)==ecSharedResult::ok){sEthernetReport r{};
  if(m->read(id,&r,sizeof(r))==ecSharedResult::ok)shell_print(sh,"report state=%u dhcp=%u address=%08x gateway=%08x dns=%08x age=%u rx=%u tx=%u",r.state,r.dhcp,r.address,r.gateway,r.dns[0],uint32_t(m->time())-r.updatedMs,r.rxBytes,r.txBytes);}
 if(m->find("/test/marker",3,id)==ecSharedResult::ok){cMarker v{};if(m->read(id,&v,sizeof(v))==ecSharedResult::ok)shell_print(sh,"dummy=%u",v.reserved[0]);}
 return 0;
}
SHELL_CMD_REGISTER(multicore,NULL,"status | send | report | command <1/2/3/unknown> | fatal | mainfatal | stall | mainstall",multicoreCommand);
class NetworkCore final : public cLuna {
    gpio_dt_spec info_led=GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
    cSharedDevice* ethernet=nullptr;
    net_if* network=nullptr;
    uint32_t reportNext=0,markerEntry=0,retrySince=0,attempts=0;
    void onCoreMessage(const sSystemMessage& message) noexcept override {
        if(message.id==2)__atomic_add_fetch(&receivedReplies,1U,__ATOMIC_RELAXED);
        if(message.id==7){uint32_t address,state;memcpy(&address,message.payload,4);memcpy(&state,message.payload+4,4);
            __atomic_store_n(&mainReportAddress,address,__ATOMIC_RELAXED);__atomic_store_n(&mainReportState,state,__ATOMIC_RELAXED);}
    }
    bool markerConfirmed=false;
    bool led_ready=false; int led_state=0;
    class Output final : public cvCycleCallback {
        NetworkCore& app;
    public:
        explicit Output(NetworkCore& a):cvCycleCallback(ecSchedulerTaskId::l260009_n947_application),app(a){}
        void onTaskManagerCycle(ecTaskQueue,uint32_t) override {app.output();}
    } outputTask{*this};
    void board_setup() override {
    led_ready = gpio_is_ready_dt(&info_led) &&
        gpio_pin_configure_dt(&info_led, GPIO_OUTPUT_INACTIVE) == 0;
    if (!led_ready) LOG_ERR("Core1 INFO LED initialization failed");
    auto& shared = n947::status();
    shared.core1_heartbeat = 1;
    __DMB();
    shared.core1_session = shared.core0_session;

    auto* manager=shared::instance();uint32_t report,control;
    if(manager->find("/dev/ethernet/0/report",1,report)!=ecSharedResult::ok ||
       manager->find("/dev/ethernet/0/control",2,control)!=ecSharedResult::ok ||
       manager->find("/test/marker",3,markerEntry)!=ecSharedResult::ok)
        handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,"Shared endpoint missing",0,0);
    auto* channel=static_cast<sDeviceChannel*>(manager->delegate(control));
    if(!channel||!__atomic_load_n(&channel->configurationReady,__ATOMIC_ACQUIRE)||
       !registerDevice("/dev/ethernet/0",ethernet,*manager,report,*channel).succeeded())
        handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,"Shared endpoint not ready",0,0);
    diagnosticChannel=channel;
    sEthernetReport config{};
    if(ethernet->snapshot(config)!=ecSharedResult::ok)
        handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,"Ethernet configuration unavailable",0,0);
    net_mgmt_init_event_callback(&address_cb, address_event, NET_EVENT_IPV4_DHCP_BOUND);
    net_mgmt_add_event_callback(&address_cb);
    const device* mac = DEVICE_DT_GET(DT_NODELABEL(enet_mac));
    net_if* iface = device_is_ready(mac) ? net_if_lookup_by_dev(mac) : nullptr;
    network=iface;
    if (iface) {
        if(config.dhcp)net_dhcpv4_start(iface);
        else { in_addr addr{},mask{},gw{};addr.s_addr=config.address;mask.s_addr=config.netmask;gw.s_addr=config.gateway;
            net_if_ipv4_addr_add(iface,&addr,NET_ADDR_MANUAL,0);
            net_if_ipv4_set_netmask_by_addr(iface,&addr,&mask);net_if_ipv4_set_gw(iface,&gw); }
        LOG_INF("Core1 Ethernet ready; DHCP/DNS automatic, no Internet required");
        LOG_INF("Commands: net iface, net ping <IP>, net dns query <name>, net tcp, phycheck");
    } else {
        LOG_ERR("Ethernet initialization failed; shell and heartbeat remain available");
    }

        k_thread_create(&networkWorkThread,networkWorkStack,K_THREAD_STACK_SIZEOF(networkWorkStack),
            [](void* p,void*,void*) {auto* app=static_cast<NetworkCore*>(p);for(;;){app->networkWork();k_msleep(10);}},
            this,nullptr,nullptr,5,0,K_NO_WAIT);
        if(!scheduleManager.createEntry(ecTaskQueue::output,&outputTask,50,1,100))
            handleSystemMessage(ecSystemMessageCode::memory_out_of_memory_fatal,"Network cycle allocation",0,0);
    }
    void networkWork() {
        if(network&&ethernet){
            const auto cmd=ethernet->accept();
            if(cmd){int rc=0;auto ack=ecDeviceAck::success;
                switch(cmd){case 1:rc=net_if_down(network);break;
                case 2:rc=net_if_up(network);break;
                case 3:net_dhcpv4_stop(network);net_dhcpv4_start(network);break;
                default:ack=ecDeviceAck::illegal;break;}
                if(rc&&rc!=-EALREADY)ack=ecDeviceAck::failed;
                ethernet->acknowledge(ack);
            }
            if(uint32_t(ms())-reportNext>=100){reportNext=uint32_t(ms());sEthernetReport r{};
                r.schema=1;r.state=(net_if_is_admin_up(network)?1U:0U)|(net_if_is_carrier_ok(network)?2U:0U);r.updatedMs=reportNext;
                net_if_lock(network);
                r.dhcp=network->config.dhcpv4.state;
                if(auto* ip=network->config.ip.ipv4){r.gateway=ip->gw.s_addr;
                    for(auto& a:ip->unicast)if(a.ipv4.is_used){r.address=a.ipv4.address.in_addr.s_addr;r.netmask=a.netmask.s_addr;break;}}
                net_if_unlock(network);
                if(r.address)r.state|=4U;
                auto* dns=dns_resolve_get_default();
                if(k_mutex_lock(&dns->lock,K_NO_WAIT)==0){
                for(unsigned i=0;i<2&&i<DNS_RESOLVER_MAX_POLL;++i)
                    if(dns->servers[i].dns_server.sa_family==AF_INET)r.dns[i]=net_sin(&dns->servers[i].dns_server)->sin_addr.s_addr;
                k_mutex_unlock(&dns->lock);}
                const device* dev=DEVICE_DT_GET(DT_NODELABEL(enet_mac));
                const auto* api=static_cast<const ethernet_api*>(dev->api);
                if(api->get_stats){if(auto* stats=api->get_stats(dev)){
                    r.trafficLayer=2;
                    r.rxBytes=stats->bytes.received;r.txBytes=stats->bytes.sent;
                    r.rxPackets=stats->pkts.rx;r.txPackets=stats->pkts.tx;
                    r.errors=stats->errors.rx+stats->errors.tx;}}
                if(!r.trafficLayer){
                    // This Zephyr ENET-QOS version exposes no MAC stats provider.
                    // Use interface/IP statistics and label their counting layer.
                    const auto key=irq_lock();
                    r.trafficLayer=1;r.rxBytes=network->stats.bytes.received;r.txBytes=network->stats.bytes.sent;
                    r.rxPackets=network->stats.ipv4.recv;r.txPackets=network->stats.ipv4.sent;
                    r.errors=network->stats.processing_error;irq_unlock(key);
                }
                (void)ethernet->publish(r);
            }
        }
    }
    void output() {
        while(stallAuxiliary) { k_busy_wait(10); }
        auto& shared=n947::status();
        if (shared.stop_request) {
            /* Terminal maintenance handoff. No thread/ISR may restart DMA after
             * acknowledgement. Peripheral reset also stops the AHB master;
             * Core0 subsequently holds CPU1 in reset before writing flash.
             * Pending network traffic is deliberately discarded on shutdown. */
            (void)irq_lock();
            SYSCON->PRESETCTRL2 |= SYSCON_PRESETCTRL2_ENET_RST_MASK;
            __DSB();
            if ((SYSCON->PRESETCTRL2 & SYSCON_PRESETCTRL2_ENET_RST_MASK) != 0) {
                shared.stopped = 1;
                __DSB();
            }
            for (;;) __WFI();
        }
        const int next_led_state = (ms() / 500) & 1;
        if (led_ready && next_led_state != led_state) {
            (void)gpio_pin_set_dt(&info_led, next_led_state);
            led_state = next_led_state;
        }
        // Only fixture bytes are exercised; cMarker has no production semantics.
        auto* manager=nsLunaPLC::shared::instance();
        if(!markerConfirmed){
            cMarker value{};
            const auto result=manager->read(markerEntry,&value,sizeof(value));
            if(result==ecSharedResult::ok&&value.reserved[0]==42){markerConfirmed=true;}
            else {
                if(!retrySince)retrySince=uint32_t(ms());
                value={};value.reserved[0]=42;
                (void)manager->request(markerEntry,&value,sizeof(value));
                ++attempts;__atomic_store_n(&markerAttempts,attempts,__ATOMIC_RELAXED);
                if(uint32_t(ms())-retrySince>=1000)manager->publishFatal(ecCoreFault::updateTimeout);
            }
        }
        ++shared.core1_heartbeat;
        __DMB();

    }
    ecShutdownResult Shutdown() noexcept override { return ecShutdownResult::complete; }
    ecShutdownResult EmergencyStop() noexcept override { return ecShutdownResult::complete; }
    bool MaintainSafe() noexcept override { return true; }
public:
    NetworkCore():cLuna({"network",1,ecCoreType::auxiliaryCore}){}
};
static NetworkCore application;
int main(){application.start();return 0;}
