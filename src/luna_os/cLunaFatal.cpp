// SPDX-License-Identifier: Apache-2.0

#include "cLunaFatal.hpp"
#include "cLunaFatalClock.hpp"
#include "cLuna.hpp"
#include "core/cTaskManager.hpp"
#include "core/cPitDiagnostics.hpp"
#include "driver/zephyr/cUart.hpp"
#include <cstring>
#if defined(LUNA_E31B_PIT_UART)
#include "l260009_build_info.hpp"
#include <zephyr/arch/arm/cortex_m/exception.h>
#endif
#include "driver/zephyr/cLunaLogBackend.hpp"

#include <mcu_parameter.h>

#include <zephyr/fatal.h>
#include <zephyr/kernel.h>
#include <zephyr/linker/section_tags.h>
#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/toolchain.h>

#include <atomic>

#ifndef LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
#define LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART 0
#endif

#ifndef LUNA_FATAL_RECOVERY_COOLDOWN_MS
#define LUNA_FATAL_RECOVERY_COOLDOWN_MS 3000U
#endif

static_assert(LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART == 0 ||
              LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART == 1,
              "LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART must be 0 or 1");
static_assert(LUNA_FATAL_RECOVERY_COOLDOWN_MS <= 5000U,
              "FATAL cooldown must remain a short, bounded interval");

LOG_MODULE_REGISTER(luna_fatal, LOG_LEVEL_INF);

namespace
{
constexpr uint32_t record_magic = 0x4C464154U; /* "LFAT" */

struct sRetainedFatalRecord
{
    uint32_t magic;
    uint32_t boot_sequence;
    uint32_t reason;
    uint32_t luna_code;
    int32_t param1;
    int32_t param2;
    uint64_t uptime_ms;
};

/*
 * NOINIT survives a warm reset on supported targets.  The magic makes an
 * undefined power-on content distinguishable from a Luna record.  This is a
 * diagnostic aid, not persistent or safety-rated storage.
 */
__noinit sRetainedFatalRecord retained_record;
std::atomic<bool> fatal_active{false};
uint32_t fatal_location = 0U;
bool fatal_code_prepared = false;
struct CanRecord { uint32_t rx, drops, tx, errors; };
CanRecord can_records[4][2]{};
std::atomic<uint8_t> can_published[4]{};
std::atomic<uint32_t> can_valid{0U};
}

extern "C" __weak void luna_platform_capture_fatal(
    unsigned int, const struct arch_esf*) {}

extern "C" __weak void luna_platform_enter_failsafe(void) {}

extern "C" __weak void luna_platform_before_reboot(void) {}

namespace nsLunaPLC
{
extern cLuna* sgLuna;
sLunaRetainedFatalSnapshot retainedFatalSnapshot() noexcept
{
    if (retained_record.magic != record_magic) { return {}; }
    return {true, retained_record.boot_sequence, retained_record.reason,
        retained_record.luna_code, retained_record.param1, retained_record.param2,
        retained_record.uptime_ms};
}

void recordFatalSystemMessage(
    uint32_t code, int32_t param1, int32_t param2, uint64_t uptime_ms) noexcept
{
    fatal_code_prepared = true;
    if (retained_record.magic != record_magic)
    {
        retained_record = {record_magic, 0U, 0U, 0U, 0, 0, 0U};
    }
    retained_record.magic = record_magic;
    retained_record.luna_code = code;
    retained_record.param1 = param1;
    retained_record.param2 = param2;
    retained_record.uptime_ms = uptime_ms;
}
}

extern "C" FUNC_NORETURN void k_sys_fatal_error_handler(
    unsigned int reason, const struct arch_esf* esf)
{
#if defined(LUNA_E31B_PIT_UART)
    nsLunaPLC::enterBinaryPanic(reason, esf);
#endif
    /*
     * Zephyr reaches this hook with interrupts locked.  Only bounded, polling
     * or plain-memory operations are allowed: no mutex, semaphore, allocation,
     * sleep or reliance on a worker thread is valid here.
     */
    if (fatal_active.exchange(true, std::memory_order_acq_rel))
    {
#if LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
        sys_reboot(SYS_REBOOT_COLD);
#else
        k_fatal_halt(reason);
#endif
    }

    if (retained_record.magic != record_magic)
    {
        retained_record = {record_magic, 0U, 0U, 0U, 0, 0, 0U};
    }
    retained_record.magic = record_magic;
    ++retained_record.boot_sequence;
    retained_record.reason = reason;
    if (!fatal_code_prepared) {
        retained_record.luna_code = 0U;
        retained_record.param1 = 0; retained_record.param2 = 0;
        retained_record.uptime_ms = static_cast<uint64_t>(k_uptime_get());
    }
    luna_platform_capture_fatal(reason, esf);
    nsLunaPLC::shared::fatal(reason);
    luna_platform_enter_failsafe();

#if defined(LUNA_FATAL_RECOVERY_HOST_SUPERVISED) && LUNA_FATAL_RECOVERY_HOST_SUPERVISED
    // Host saves this record before reload; no UART/RPMsg or local reset.
    nsLunaPLC::platformMcu().publishFatal(reason, retained_record.luna_code,
        retained_record.param1, retained_record.param2, retained_record.uptime_ms);
    for (;;) { __WFI(); } // Independent host deadline, not permanent halt policy.
#endif

    nsLunaPLC::nsFatalClock::start();
    const uint32_t deadline = nsLunaPLC::nsFatalClock::deadlineAfterMs(
        LUNA_FATAL_RECOVERY_COOLDOWN_MS);
    nsLunaPLC::nsLogging::preparePanic(deadline);

    /* Flush both the originating Luna message and Zephyr's own fatal report. */
    LOG_PANIC();
    LOG_ERR("FATAL policy reason=%u luna=0x%08x p1=%d p2=%d recovery=%s",
            reason, retained_record.luna_code, retained_record.param1,
            retained_record.param2,
#if LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
            "restart"
#else
            "permanent-halt"
#endif
    );
	nsLunaPLC::logSchedulerFatalDiagnostics();
	nsLunaPLC::cLuna::logInterruptFatalDiagnostics();

#if LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
    /* A busy cooldown is intentional: interrupts are already locked and sleep
     * APIs are not safe. The watchdog remains an independent reset fallback. */
    while (!nsLunaPLC::nsFatalClock::expired(deadline)) {}
    luna_platform_before_reboot();
    sys_reboot(SYS_REBOOT_COLD);
#else
    k_fatal_halt(reason);
#endif
    CODE_UNREACHABLE;
}

bool nsLunaPLC::binaryPanicActive() noexcept
{ return fatal_active.load(std::memory_order_acquire); }

void nsLunaPLC::recordFatalLocation(uint32_t pc) noexcept { fatal_location = pc; }
void nsLunaPLC::cacheFatalCan(unsigned bus, uint32_t rx, uint32_t drops,
                            uint32_t tx, uint32_t errors) noexcept
{
    if (bus >= 4U) { return; }
    const auto next = static_cast<uint8_t>(can_published[bus].load(std::memory_order_relaxed) ^ 1U);
    can_records[bus][next] = {rx, drops, tx, errors};
    can_published[bus].store(next, std::memory_order_release);
    can_valid.store(can_valid.load(std::memory_order_relaxed) | (1U << bus), std::memory_order_release);
}

[[noreturn]] void nsLunaPLC::enterBinaryPanic(unsigned int reason, const void* raw_esf) noexcept
{
#if defined(LUNA_E31B_PIT_UART)
    using nsCommunicationBuffer::cUART;
    const uint32_t context = __get_IPSR();
    const bool timer = context == 0U && __get_PRIMASK() == 0U &&
        __get_BASEPRI() == 0U && pitReady();
    (void)irq_lock();
    if (fatal_active.exchange(true, std::memory_order_acq_rel))
    {
#if LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
        sys_reboot(SYS_REBOOT_COLD);
#else
        k_fatal_halt(reason);
#endif
    }
    if (retained_record.magic != record_magic)
    { retained_record = {record_magic, 0U, 0U, 0U, 0, 0, 0U}; }
    retained_record.reason = reason;
    ++retained_record.boot_sequence;
    if (!fatal_code_prepared)
    {
        retained_record.luna_code = 0U;
        retained_record.param1 = 0; retained_record.param2 = 0;
        retained_record.uptime_ms = sgLuna ? sgLuna->ms() : 0U;
    }
    luna_platform_capture_fatal(reason, static_cast<const arch_esf*>(raw_esf));
    luna_platform_enter_failsafe();
    nsFatalClock::start();
    const uint32_t deadline = nsFatalClock::deadlineAfterMs(LUNA_FATAL_RECOVERY_COOLDOWN_MS);
    const bool ready = cUART::beginBinaryPanic(timer);
    // Fixed frame: process 0 / sub-ID 0x0a, independent of Monitor service/gates.
    static uint8_t frame[522];
    size_t n = 8U;
    auto u32 = [&](uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) { frame[n++] = static_cast<uint8_t>(value >> (i * 8U)); }
    };
    u32(1U); u32(timer ? 1U : 0U); u32(raw_esf ? 1U : 0U);
    u32(reason); u32(retained_record.luna_code);
    u32(static_cast<uint32_t>(retained_record.param1)); u32(static_cast<uint32_t>(retained_record.param2));
    u32(static_cast<uint32_t>(retained_record.uptime_ms));
    u32(static_cast<uint32_t>(retained_record.uptime_ms >> 32U)); u32(context);
    const auto* esf = static_cast<const arch_esf*>(raw_esf);
    u32(esf ? esf->basic.pc : 0U); u32(esf ? esf->basic.lr : 0U);
    u32(esf ? esf->basic.xpsr : 0U); u32(esf ? esf->basic.r0 : 0U);
    u32(esf ? esf->basic.r1 : 0U); u32(esf ? esf->basic.r2 : 0U);
    u32(esf ? esf->basic.r3 : 0U); u32(esf ? esf->basic.r12 : 0U);
    u32(SCB->CFSR); u32(SCB->HFSR); u32(SCB->BFAR); u32(SCB->MMFAR);
    const auto pit = pitDiagnostics();
    u32(pit.count); u32(pit.gaps); u32(pit.maximum_gap_cycles);
    u32(pit.maximum_cycles); u32(pit.overruns); u32(pit.maximum_tenth_cycles); u32(pit.frequency);
    static sSchedulerRuntimeSnapshot sched{};
    if (sgLuna) { sgLuna->scheduleManager.runtimeSnapshot(sched); }
    u32(sched.valid); u32(sched.dropped_fast_run_count); u32(sched.dropped_main_frame_count);
    u32(sched.extended_main_cycle_count); u32(sched.third_main_frame_task_count);
    u32(sched.fourth_main_frame_task_count); u32(sched.last_budget_overrun_callback_id);
    u32(static_cast<uint32_t>(sched.last_budget_overrun_task_id));
    // Fixed build identity of the compiled target; unused bytes zero filled.
    std::memset(frame + n, 0, 32U);
    std::memcpy(frame + n, nsL260009BuildInfo::build_id, 32U);
    n += 32U;
    u32(fatal_location);
    const size_t uart_count_offset = n; u32(0U);
    uint8_t uart_count = 0U;
    for (unsigned i = 0; i < 16U; ++i)
    {
        nsCommunicationBuffer::sUARTDiagnostics uart;
        if (!cUART::fatalUartDiagnostics(i, uart)) { continue; }
        u32(i); u32(uart.rx_overruns); u32(uart.hardware_errors); ++uart_count;
    }
    frame[uart_count_offset] = uart_count;
    u32(can_valid.load(std::memory_order_acquire));
    for (unsigned i = 0; i < 4U; ++i)
    {
        const auto can = can_records[i][can_published[i].load(std::memory_order_acquire)];
        u32(can.rx); u32(can.drops); u32(can.tx); u32(can.errors);
    }
    static sLunaInterruptDiagnostics interrupts{};
    cLuna::interruptDiagnostics(interrupts);
    // Four longest ISR observations, chosen from the fixed published inventory.
    uint32_t chosen[4]{};
    const unsigned irq_count = interrupts.entry_count < 4U ? interrupts.entry_count : 4U;
    u32(irq_count);
    for (unsigned j = 0; j < irq_count; ++j)
    {
        unsigned best = 0U; bool found = false;
        for (unsigned i = 0; i < interrupts.entry_count; ++i)
        {
            bool used = false;
            for (unsigned k = 0; k < j; ++k) { if (chosen[k] == i) { used = true; } }
            if (!used && (!found || interrupts.entries[i].maximum_cycles > interrupts.entries[best].maximum_cycles))
            { best = i; found = true; }
        }
        chosen[j] = best;
        const auto& irq = interrupts.entries[best];
        u32(irq.vector); u32(irq.count); u32(irq.maximum_cycles);
    }
    const auto length = n - 8U;
    frame[0] = 0xA5U; frame[1] = 0x5AU; frame[2] = 0U; frame[3] = 0x0AU;
    frame[4] = 0; frame[5] = 0;
    frame[6] = static_cast<uint8_t>(length); frame[7] = static_cast<uint8_t>(length >> 8U);
    uint16_t crc = 0xFFFFU;
    for (size_t i = 2; i < n; ++i)
    {
        crc ^= static_cast<uint16_t>(frame[i]) << 8U;
        for (unsigned b = 0; b < 8; ++b)
        { crc = static_cast<uint16_t>((crc << 1U) ^ ((crc & 0x8000U) ? 0x1021U : 0U)); }
    }
    frame[n++] = static_cast<uint8_t>(crc); frame[n++] = static_cast<uint8_t>(crc >> 8U);
    if (ready)
    {
        // Complete any abandoned maximum-size normal frame on the receiver.
        // No magic occurs in this guard; the following panic can resynchronize
        // even when no reboot/further UART traffic follows.
        static const uint8_t resync_guard[522]{};
        cUART::sendBinaryPanic(resync_guard, sizeof(resync_guard), deadline);
        cUART::sendBinaryPanic(frame, n, deadline);
    }
    if (timer && ready)
    {
        // Terminal state: only PIT may interrupt. No kernel wakeups, no PendSV.
        for (unsigned irq = 0; irq < CONFIG_NUM_IRQS; ++irq)
        { if (irq != 96U) { NVIC_DisableIRQ(static_cast<IRQn_Type>(irq)); } }
        SysTick->CTRL &= ~SysTick_CTRL_TICKINT_Msk;
        __set_BASEPRI(Z_EXC_PRIO(_IRQ_PRIO_OFFSET + 1));
        __DSB(); __ISB();
    }
    uint32_t progress = cUART::panicProgress();
    uint32_t progress_time = nsFatalClock::now();
    while (!nsFatalClock::expired(deadline))
    {
        if (timer && ready)
        {
            const uint32_t current = cUART::panicProgress();
            if (current != progress) { progress = current; progress_time = nsFatalClock::now(); }
            else if (nsFatalClock::now() - progress_time > sys_clock_hw_cycles_per_sec() / 200U)
            { cUART::drainPanicFallback(deadline); }
        }
    }
    (void)irq_lock();
    cUART::selectPanicTimer(false);
#if LUNA_FATAL_RECOVERY_AUTOMATIC_RESTART
    luna_platform_before_reboot();
    sys_reboot(SYS_REBOOT_COLD);
#else
    k_fatal_halt(reason);
#endif
#else
    k_panic();
#endif
    CODE_UNREACHABLE;
}
