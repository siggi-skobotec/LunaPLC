// SPDX-License-Identifier: Apache-2.0

#include "cLunaLogBackend.hpp"
#include "cUart.hpp"
#include "luna_os/monitor/cLunaMonitorServices.hpp"

#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_backend_std.h>
#include <zephyr/logging/log_ctrl.h>
#include <zephyr/logging/log_output.h>

#include <atomic>
#include <zephyr/sys/libc-hooks.h>
#include <zephyr/sys/printk.h>
extern "C" {
#include <zephyr/sys/printk-hooks.h>
}

namespace
{
using nsLunaPLC::nsCommunicationBuffer::cUART;

std::atomic<cUART*> attached_uart{nullptr};
std::atomic<nsLunaPLC::nsMonitor::cLunaMonitorLoggingService*> attached_service{nullptr};
std::atomic<uint32_t> dropped_chunks{0U};
std::atomic<uint32_t> dropped_bytes{0U};
std::atomic<uint32_t> panic_dropped_bytes{0U};
uint32_t current_format = LOG_OUTPUT_TEXT;
uint8_t format_buffer[128U];

int outputBytes(uint8_t* data, size_t size, void*)
{
    cUART* const uart = attached_uart.load(std::memory_order_acquire);
    if (uart == nullptr) { return static_cast<int>(size); }

    if (uart->panicMode())
    {
        const size_t written = uart->panicWrite(data, size);
        panic_dropped_bytes.fetch_add(static_cast<uint32_t>(size - written),
                                      std::memory_order_relaxed);
        return static_cast<int>(size);
    }

    auto* const service = attached_service.load(std::memory_order_acquire);
    if (service == nullptr || service->publishText(data, size) !=
        nsLunaPLC::nsMonitor::ecLunaMonitorTxResult::accepted)
    {
        dropped_chunks.fetch_add(1U, std::memory_order_relaxed);
        dropped_bytes.fetch_add(static_cast<uint32_t>(size),
                                std::memory_order_relaxed);
    }
    /* The formatter must always make progress, including on backpressure. */
    return static_cast<int>(size);
}

LOG_OUTPUT_DEFINE(luna_log_output, outputBytes, format_buffer, sizeof(format_buffer));

void process(const struct log_backend*, union log_msg_generic* msg)
{
    if (auto formatter = log_format_func_t_get(current_format))
    { formatter(&luna_log_output, &msg->log, log_backend_std_get_flags()); }
    else { dropped_chunks.fetch_add(1U, std::memory_order_relaxed); }
}

void panic(const struct log_backend*)
{
    log_backend_std_panic(&luna_log_output);
}

void dropped(const struct log_backend*, uint32_t count)
{
    /* Logger-pool exhaustion is separate from UART-ring backpressure. */
    dropped_chunks.fetch_add(count, std::memory_order_relaxed);
}

int formatSet(const struct log_backend*, uint32_t format)
{
    if (format != LOG_OUTPUT_TEXT || log_format_func_t_get(format) == nullptr)
    { return -ENOTSUP; }
    current_format = format;
    return 0;
}

const struct log_backend_api api = {
    .process = process,
    .dropped = dropped,
    .panic = panic,
    .init = nullptr,
    .is_ready = nullptr,
    .format_set = formatSet,
    .notify = nullptr,
};

LOG_BACKEND_DEFINE(luna_cuart, api, false);
}

namespace nsLunaPLC::nsLogging
{
bool attach(
    nsMonitor::cLunaMonitorLoggingService& service,
    nsCommunicationBuffer::cUART& uart) noexcept
{
    if (!uart.isBooked()) { return false; }
    attached_uart.store(&uart, std::memory_order_release);
    attached_service.store(&service, std::memory_order_release);
    log_output_ctx_set(&luna_log_output, nullptr);

    if (const struct log_backend* stock =
            log_backend_get_by_name("log_backend_uart"); stock != nullptr)
    { log_backend_disable(stock); }
    log_backend_enable(&luna_cuart, nullptr, CONFIG_LOG_MAX_LEVEL);
#if defined(LUNA_E31B_PIT_UART) || defined(CONFIG_SOC_MIMX8MM6_M4)
    // stdout's console hook otherwise bypasses LOG_PRINTK and the Luna ring.
    __stdout_hook_install([](int c) -> int { printk("%c", c); return c; });
    __printk_hook_install([](int c) -> int { return c; });
#endif
    return true;
}

sLunaLogDiagnostics diagnostics() noexcept
{
    return {dropped_chunks.load(std::memory_order_relaxed),
            dropped_bytes.load(std::memory_order_relaxed),
            panic_dropped_bytes.load(std::memory_order_relaxed)};
}

void preparePanic(uint32_t deadline_cycles) noexcept
{
    if (cUART* const uart = attached_uart.load(std::memory_order_acquire);
        uart != nullptr)
    { uart->enterPanicMode(deadline_cycles); }
}
}
