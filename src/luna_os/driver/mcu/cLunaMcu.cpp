// SPDX-License-Identifier: Apache-2.0
#include "vLunaMcu.hpp"
#include "supervision_mailbox.h"
#include <zephyr/device.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/watchdog.h>
#include <cmsis_core.h>
#include <sys_malloc.h>
#if defined(CONFIG_SOC_MCXN947_CPU0)
#include <fsl_clock.h>
#endif

#if defined(CONFIG_SOC_MIMX8MM6_M4)
extern "C" {
// In M4 data TCM; no data cache. Linux validates ELF address and maps read-only.
volatile luna_supervision_mailbox luna_supervision_mailbox_v1{};
}
#endif
namespace nsLunaPLC {
namespace {
class cZephyrMcu : public vLunaMcu {
    const device* watchdog_ = nullptr;
    int channel_ = -1;
    uint64_t last_feed_ = 0;
    uint32_t feeds_ = 0, failures_ = 0;
public:
    const char* name() const noexcept override { return CONFIG_SOC; }
    std::size_t uniqueId(uint8_t* output, std::size_t capacity) const noexcept override {
#if defined(CONFIG_SOC_MCXE31B)
        // MCXE31x RM Rev.2, Table159: NXP Unique Chip Identifier 0, 8 bytes.
        if (!output || capacity < 8U) { return 0U; }
        const auto* uid = reinterpret_cast<const volatile uint8_t*>(0x1B000040UL);
        uint8_t any = 0U, all = 0xFFU;
        for (std::size_t i = 0; i < 8U; ++i) {
            output[i] = uid[i]; any |= output[i]; all &= output[i];
        }
        return any != 0U && all != 0xFFU ? 8U : 0U;
#else
        (void)output; (void)capacity; return 0U;
#endif
    }
    sMcuMemorySnapshot heapSnapshot() const noexcept override {
#if defined(CONFIG_SYS_HEAP_RUNTIME_STATS)
        struct sys_memory_stats stats{};
        if (malloc_runtime_stats_get(&stats) == 0) {
            return {true, static_cast<uint32_t>(stats.free_bytes),
                static_cast<uint32_t>(stats.free_bytes + stats.allocated_bytes)};
        }
#endif
        return {false, 0U, 0U};
    }
    bool configureWatchdog(uint32_t timeout) noexcept override {
        const device* dev = DEVICE_DT_GET_OR_NULL(DT_ALIAS(watchdog0));
        if (!dev || !device_is_ready(dev) || !timeout || watchdog_) { return false; }
        const wdt_timeout_cfg cfg = {
            .window = {.min = 0U, .max = timeout}, .callback = nullptr,
            .flags = WDT_FLAG_RESET_SOC};
        const int channel = wdt_install_timeout(dev, &cfg);
        if (channel < 0) { ++failures_; return false; }
#if defined(CONFIG_SOC_MCXN947_CPU0)
        if (WWDT0->MOD & WWDT_MOD_WDEN_MASK) {
            // MCUboot leaves a running 60-s window. The SDK writes the shorter
            // WINDOW before feeding in WWDT_Init: the old TV can then exceed
            // that window and cause an immediate reset. Reload the new TC with
            // the window open first; the Zephyr driver installs the final window.
            if (WWDT0->MOD & WWDT_MOD_WDPROTECT_MASK) { ++failures_; return false; }
            const uint32_t ticks = ((CLOCK_GetWdtClkFreq(0) / 1000U) * timeout) / 4U;
            const auto key = irq_lock();
            WWDT0->WINDOW = WWDT_WINDOW_WINDOW_MASK;
            WWDT0->TC = ticks;
            // Register writes and reload cross the independent watchdog clock.
            k_busy_wait(100);
            WWDT0->FEED = 0xaaU;
            WWDT0->FEED = 0x55U;
            __DSB();
            irq_unlock(key);
            k_busy_wait(100);
            if (WWDT0->TV > ticks) { ++failures_; return false; }
        }
#endif
        if (wdt_setup(dev, WDT_OPT_PAUSE_HALTED_BY_DBG) != 0) {
            ++failures_; return false;
        }
        watchdog_ = dev; channel_ = channel; return true;
    }
    bool feedWatchdog(uint64_t now) noexcept override {
        if (!watchdog_ || now - last_feed_ < 100U) { return true; }
        last_feed_ = now;
        if (wdt_feed(watchdog_, channel_) != 0) { ++failures_; return false; }
        ++feeds_; return true;
    }
    bool stopInheritedWatchdog() noexcept override {
#if defined(CONFIG_SOC_MCXN947_CPU0)
        const device* dev = DEVICE_DT_GET_OR_NULL(DT_ALIAS(watchdog0));
        if (watchdog_ || !dev || !device_is_ready(dev) || wdt_disable(dev) != 0) return false;
        // MCUX WWDT Deinit gates its register interface, not the independent
        // functional clock. Hardware test still reset at 60 s without this.
        CLOCK_HaltClkDiv(kCLOCK_DivWdt0Clk);
        __DSB();
        return true;
#else
        return false;
#endif
    }
    void completedMainCycle(uint64_t) noexcept override {}
    void communicationProgress() noexcept override {}
    void publishFatal(uint32_t, uint32_t, int32_t, int32_t, uint64_t) noexcept override {}
    sMcuWatchdogSnapshot watchdogSnapshot() const noexcept override {
        return {ecMcuRecovery::local_soc_reset, watchdog_ != nullptr, feeds_, failures_};
    }
};
#if defined(CONFIG_SOC_MIMX8MM6_M4)
class cImx8mmM4 final : public cZephyrMcu {
public:
    // Linux owns the SoC watchdog. Never install a second register-level owner.
    bool configureWatchdog(uint32_t) noexcept override { return false; }
    bool feedWatchdog(uint64_t) noexcept override { return true; }
    void completedMainCycle(uint64_t) noexcept override {
        auto& m = luna_supervision_mailbox_v1;
        m.version = 1U; __DMB(); m.magic = LUNA_SUPERVISION_MAGIC;
        m.main_count = m.main_count + 1U;
    }
    void communicationProgress() noexcept override {
        auto& m = luna_supervision_mailbox_v1;
        m.communication_count = m.communication_count + 1U;
    }
    void publishFatal(uint32_t reason, uint32_t code, int32_t p1,
                      int32_t p2, uint64_t uptime) noexcept override {
        auto& m = luna_supervision_mailbox_v1;
        if (m.fatal == LUNA_SUPERVISION_FATAL) { return; }
        m.magic = LUNA_SUPERVISION_MAGIC; m.version = 1U;
        m.reason = reason; m.code = code; m.param1 = static_cast<uint32_t>(p1);
        m.param2 = static_cast<uint32_t>(p2);
        m.uptime_low = static_cast<uint32_t>(uptime);
        m.uptime_high = static_cast<uint32_t>(uptime >> 32U);
        __DMB(); m.fatal = LUNA_SUPERVISION_FATAL; __DSB();
    }
    sMcuWatchdogSnapshot watchdogSnapshot() const noexcept override {
        // Host arming cannot be inferred from firmware-side progress.
        return {ecMcuRecovery::host_supervised, false, 0U, 0U};
    }
};
cImx8mmM4 instance;
#elif defined(CONFIG_SOC_MCXA156) || defined(CONFIG_SOC_MCXA346) || defined(CONFIG_SOC_MCXN947)
/** MCX inventory; common adapter owns WWDT0 and heap statistics.
 * CPU load remains owned by the scheduler, no duplicate time accounting. */
class cMcx final : public cZephyrMcu {
public:
#if defined(CONFIG_SOC_MCXN947)
    const char* name() const noexcept override { return "NXP MCXN947 / dual Cortex-M33"; }
#elif defined(CONFIG_SOC_MCXA346)
    const char* name() const noexcept override { return "NXP MCXA346 / Cortex-M33"; }
#else
    const char* name() const noexcept override { return "NXP MCXA156 / Cortex-M33"; }
#endif
    sMcuHardwareSnapshot hardwareSnapshot() const noexcept override {
        return {SystemCoreClock, DT_REG_SIZE(DT_CHOSEN(zephyr_sram)),
                DT_REG_SIZE(DT_CHOSEN(zephyr_flash)),
#if defined(CONFIG_SOC_MCXN947)
                2U};
#else
                1U};
#endif
    }
    std::size_t uniqueId(uint8_t* output, std::size_t capacity) const noexcept override {
        constexpr std::size_t size = DT_REG_SIZE(DT_NODELABEL(uuid));
        static_assert(size == 16U, "MCX factory UID must have 16 bytes");
        if (!output || capacity < size) return 0U;
        const auto* uid = reinterpret_cast<const volatile uint8_t*>(DT_REG_ADDR(DT_NODELABEL(uuid)));
        uint8_t any = 0U, all = 0xFFU;
        for (std::size_t i = 0; i < size; ++i) {
            output[i] = uid[i]; any |= output[i]; all &= output[i];
        }
        return any != 0U && all != 0xFFU ? size : 0U;
    }
};
cMcx instance;
#else
cZephyrMcu instance;
#endif
}
vLunaMcu& platformMcu() noexcept { return instance; }
}
