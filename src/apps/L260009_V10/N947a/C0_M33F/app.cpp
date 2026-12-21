/* Luna-PLC 0.1.3; Iteration: 1; Created: 2026-09-14
 * SPDX-FileCopyrightText: 2026 SkoBoTec UG
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <fsl_device_registers.h>
#include "boards/luna/L260009_V10/mcxn947/core0/clock_config.h"
#include "luna_os/cLuna.hpp"
#include "luna_os/driver/zephyr/cLunaLogBackend.hpp"
#include "luna_os/driver/zephyr/USBService.hpp"
#include "config/luna_project_ids.hpp"
#include "core_status.hpp"
#include "mcu_parameter.h"
#include "luna_os/driver/mcu/rtc/cN947Rtc.hpp"
#include "luna_os/driver/mcu/rtc/cN947Battery.hpp"
#include "luna_os/driver/mcu/shared/cSharedDevice.hpp"
#include "boards/common/mcuboot/update_service.hpp"
LOG_MODULE_REGISTER(n947_app, LOG_LEVEL_INF);
using namespace nsLunaPLC;

// Read-only debugger evidence; updated exclusively by the scheduler.
volatile uint32_t n947_luna_ms;
volatile uint32_t n947_output_cycles;
volatile uint32_t n947_core1_alive;
nsLunaPLC::sEthernetReport n947_ethernet_report{};
volatile uint32_t n947_ethernet_command_ack;

static bool park_core1() noexcept {
    if (!n947::status().stopped) return false;
#if !LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
    // The normal bring-up halt policy does not disable update recovery.
    static bool maintenance_watchdog = false;
    if (!maintenance_watchdog) {
        if (!platformMcu().configureWatchdog(LUNA_MAINTENANCE_WATCHDOG_TIMEOUT_MS)) return false;
        maintenance_watchdog = true;
    }
#endif
    SYSCON->CPUCTRL = SYSCON->CPUCTRL | 0xc0c40000U | SYSCON_CPUCTRL_CPU1RSTEN_MASK;
    __DSB();
    return (SYSCON->CPUCTRL & SYSCON_CPUCTRL_CPU1RSTEN_MASK) != 0;
}

class Blink final : public cLuna {
public:
    Blink() : cLuna({"plc", 0, ecCoreType::mainCore}) {}
private:
    gpio_dt_spec led = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
    class Output final : public cvCycleCallback {
        Blink& owner;
    public:
        explicit Output(Blink& b) : cvCycleCallback(ecSchedulerTaskId::l260009_n947_application), owner(b) {}
        void onTaskManagerCycle(ecTaskQueue, uint32_t) override { owner.output(); }
    } output_task{*this};
    cSharedDevice* ethernet=nullptr;
    uint32_t markerEntry=0;
    sSystemMessage pendingReply{};
    bool replyPending=false;
    void onCoreMessage(const sSystemMessage& request) noexcept override {
        auto* m=shared::instance();
        if((request.id==1||request.id==6)&&!replyPending){
            pendingReply={};pendingReply.sender=m->number();pendingReply.recipient=request.sender;
            pendingReply.id=request.id==1?2:7;replyPending=true;
        }
        if(request.id==3&&ethernet) {uint32_t command;memcpy(&command,request.payload,4);(void)ethernet->submit(command);}
        if(request.id==4)m->publishFatal(ecCoreFault::localFatal);
        if(request.id==5)for(;;)k_busy_wait(10);
    }
    int64_t heartbeat_ms = 0;
    uint32_t last_heartbeat = 0;
    bool core1_started = false;
    nsCommunicationBuffer::cUART* debug_uart = nullptr;
    bool safe() noexcept {
        if(auto* m=shared::instance())m->maintain();
        scheduleManager.enableHfActions(false);
        n947::status().stop_request = 1;
        return gpio_pin_set_dt(&led, 0) == 0;
    }
    void output() {
        n947_luna_ms = static_cast<uint32_t>(ms());
        ++n947_output_cycles;
        if(ethernet){sEthernetReport report{};if(ethernet->snapshot(report)==ecSharedResult::ok)n947_ethernet_report=report;
            n947_ethernet_command_ack=ethernet->result();}
        if(replyPending){
            if(pendingReply.id==7){memcpy(pendingReply.payload,&n947_ethernet_report.address,4);
                memcpy(pendingReply.payload+4,&n947_ethernet_report.state,4);}
            if(shared::instance()->send(pendingReply)==ecSharedResult::ok)replyPending=false;
        }
        __DMB();
        n947_core1_alive = n947::status().core1_heartbeat;
        const auto now = ms();
        const bool session_matches = n947::status().core1_session == n947::status().core0_session;
        if (session_matches && n947_core1_alive != last_heartbeat) {
            last_heartbeat = n947_core1_alive;
            heartbeat_ms = now;
            core1_started = true;
        }
        // SAFE maintenance may hold Core1 in reset while its flash is written.
        const bool running = operatingProgram() == ecOperatingProgram::main_loop;
        // Shared runtime owns the sole functional-progress/FATAL decision.
        // The legacy session record remains only for coordinated update health.
        luna::update::reportHealthy(running && core1_started && session_matches &&
            now - heartbeat_ms <= LUNA_CORE1_HEARTBEAT_TIMEOUT_MS && n947_output_cycles >= 10);
        if (operatingProgram() == ecOperatingProgram::main_loop &&
            gpio_pin_set_dt(&led, (ms() / 500U) & 1U) != 0) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
                "Status LED write failed", 0, 0);
        }
    }
    void board_setup() override {
        // RTC clock access probe precedes asynchronous external oscillator start.
        BOARD_InitRtcClock();
        nsRTC::cN947Rtc* hardwareRtc=nullptr;
        nsRTC::cN947Battery* battery=nullptr;
        if(!registerUserDevice("/dev/rtc/0",hardwareRtc).succeeded() ||
           !registerUserDevice("/dev/battery/0",battery,*hardwareRtc).succeeded() ||
           !rtc() || rtc()->bind(hardwareRtc,battery,nsRTC::ecTimeZone::Europe_Berlin)!=nsRTC::ecResult::ok) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,"RTC binding failed",0,0);
            return;
        }


        if (!gpio_is_ready_dt(&led) || gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE) != 0) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
                "Status LED setup failed", 0, 0);
            return;
        }
        const auto registration = registerDevice("/dev/uart/0", debug_uart,
            DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0)), 0U);
        if (!registration.succeeded() ||
            debug_uart->book({115200U, 1024U, 4096U, true}, nullptr) != nsCommunicationBuffer::ecUARTResult::ok) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal, "Debug UART setup failed", 0, 0);
            return;
        }
        nsMonitor::sLunaMonitorSystemSetup monitor{};
        monitor.identity = {nsLunaProjectIdentity::l260009_n947, "L260009_V10/N947a", __DATE__ " " __TIME__, "0.1.3+1"};
        monitor.memory_provider = [](void*) noexcept -> nsMonitor::sLunaMonitorMemorySnapshot {
            const auto heap = platformMcu().heapSnapshot();
            return {heap.valid, heap.free_bytes, heap.total_bytes};
        };
        if (sys_csrand_get(&monitor.target_session_id, sizeof(monitor.target_session_id)) != 0) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal, "Boot nonce unavailable", 0, 0);
            return;
        }
        monitor.target_session_id |= 1U;
        if (!configureMonitor(*debug_uart, {}, monitor) ||
            !nsLogging::attach(monitorLoggingService(), *debug_uart)) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal, "Luna logging setup failed", 0, 0);
            return;
        }
        scheduleManager.config_mcu(DEVICE_DT_GET(DT_ALIAS(lunaplc_1khztimer)), ecTimerMode::PERIODIC_RELOAD);
        if (!scheduleManager.createEntry(ecTaskQueue::output, &output_task, 50, 1, 100)) {
            handleSystemMessage(ecSystemMessageCode::memory_out_of_memory_fatal,
                "LED scheduler entry allocation failed", 0, 0);
            return;
        }
        auto* manager=shared::instance();
        uint32_t report,control;
        if(manager->reserve("/dev/ethernet/0/report",1,1,3,sizeof(sEthernetReport),report)!=ecSharedResult::ok ||
           manager->reserve("/dev/ethernet/0/control",2,1,3,sizeof(sDeviceChannel),control)!=ecSharedResult::ok ||
           manager->reserve("/test/marker",3,0,3,sizeof(cMarker),markerEntry)!=ecSharedResult::ok) {
            handleSystemMessage(ecSystemMessageCode::memory_out_of_memory_fatal,"Shared reservation failed",0,0);
        }
        auto* channel=static_cast<sDeviceChannel*>(manager->delegate(control));
        auto* initial=static_cast<sEthernetReport*>(manager->delegate(report));
        initial->schema=1;initial->dhcp=1;
        __atomic_store_n(&channel->configurationReady,1U,__ATOMIC_RELEASE);
        if(!registerDevice("/dev/ethernet/0",ethernet,*manager,report,*channel).succeeded())
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,"Shared Ethernet binding failed",0,0);
        auto& shared = n947::status();
        shared.core0_session = monitor.target_session_id;
        shared.core1_session = 0;
        shared.core1_heartbeat = 0;
        shared.stop_request = 0;
        shared.stopped = 0;
        __DMB();
        AHBSC->MASTER_SEC_LEVEL |= AHBSC_MASTER_SEC_LEVEL_CPU1(3);
        AHBSC->MASTER_SEC_ANTI_POL_REG =
            (~AHBSC->MASTER_SEC_LEVEL & ~AHBSC_MASTER_SEC_ANTI_POL_REG_MASTER_SEC_LEVEL_ANTIPOL_LOCK_MASK) |
            AHBSC_MASTER_SEC_ANTI_POL_REG_MASTER_SEC_LEVEL_ANTIPOL_LOCK(2);
        SYSCON->CPBOOT = (DT_REG_ADDR(DT_NODELABEL(slot2_partition)) + CONFIG_ROM_START_OFFSET) & SYSCON_CPBOOT_CPBOOT_MASK;
        uint32_t ctrl = SYSCON->CPUCTRL | 0xc0c40000U;
        SYSCON->CPUCTRL = ctrl | SYSCON_CPUCTRL_CPU1RSTEN_MASK | SYSCON_CPUCTRL_CPU1CLKEN_MASK;
        SYSCON->CPUCTRL = (ctrl | SYSCON_CPUCTRL_CPU1CLKEN_MASK) & ~SYSCON_CPUCTRL_CPU1RSTEN_MASK;
        if (!luna::update::setup(*this, monitor.target_session_id, LUNA_UPDATE_TRIAL_TIMEOUT_MS, park_core1) ||
            !setupUSBService()) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal,
                "USB service setup failed", 0, 0);
            return;
        }
#if LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
        if (!configureWatchdog(LUNA_WATCHDOG_TIMEOUT_MS)) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal, "Watchdog setup failed", 0, 0);
            return;
        }
#endif
#if !LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
        // The inherited boot watchdog must remain active throughout a trial.
        // Accepted/rolled-back bring-up firmware retains the configured halt
        // policy; a later maintenance transaction explicitly arms it again.
        if (!luna::update::trialPending() && !platformMcu().stopInheritedWatchdog()) {
            handleSystemMessage(ecSystemMessageCode::device_required_setup_fatal, "Watchdog policy setup failed", 0, 0);
        }
#endif
    }
    ecShutdownResult Shutdown() noexcept override {
        if (!safe()) { return ecShutdownResult::failed; }
        return n947::status().stopped ? ecShutdownResult::complete : ecShutdownResult::in_progress;
    }
    ecShutdownResult EmergencyStop() noexcept override { return Shutdown(); }
    bool MaintainSafe() noexcept override { return safe(); }
};
static Blink application;
int main() { application.start(); k_oops(); return 0; }
