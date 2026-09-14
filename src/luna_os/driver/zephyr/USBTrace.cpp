// SPDX-License-Identifier: Apache-2.0
#include "USBTrace.hpp"
#if defined(CONFIG_LUNA_USB_TRACE)
#include <zephyr/kernel.h>
#include <zephyr/usb/usbd.h>
#include <zephyr/drivers/usb/udc.h>
#include <zephyr/drivers/uart.h>
#include <cstring>
#include <soc.h>
extern "C" void luna_usb_trace_driver(uint32_t*);
extern "C" void luna_usb_trace_cdc(uint32_t*);
namespace {
struct Endpoint { uint32_t submitted, completed, enqueue_errors, completion_errors,
    last_submit_ms, last_complete_ms; } endpoints[32]{};
struct Event { uint32_t sequence, ms, kind, ep, value; } events[64]{};
Event lifecycle[8]{};
uint32_t lifecycle_count{};
k_spinlock lock{};
k_work_delayable sample;
uint32_t count{}, reason{};
uint32_t hardware[8]{};
unsigned index(uint8_t ep) { return (ep & 15U) + ((ep & 128U) ? 16U : 0U); }
void life(unsigned kind, unsigned ep, uint32_t value, uint32_t now) {
    lifecycle[lifecycle_count % 8] = {lifecycle_count, now, kind, ep, value};
    ++lifecycle_count;
}
void record(unsigned kind, unsigned ep, uint32_t value, uint32_t now) {
    if (reason) return;
    events[count % 64] = {count, now, kind, ep, value}; ++count;
}
void tick(k_work*) {
    uint32_t dtr = 0;
    const auto* dev = DEVICE_DT_GET(DT_ALIAS(luna_debug_usb_uart0));
    const bool open = uart_line_ctrl_get(dev, UART_LINE_CTRL_DTR, &dtr) == 0 && dtr;
    const uint32_t now = k_uptime_get_32();
    auto* usb = reinterpret_cast<USB_Type*>(DT_REG_ADDR(DT_NODELABEL(zephyr_udc0)));
    const uintptr_t address = (static_cast<uintptr_t>(usb->BDTPAGE1) << 8) |
        (static_cast<uintptr_t>(usb->BDTPAGE2) << 16) |
        (static_cast<uintptr_t>(usb->BDTPAGE3) << 24);
    uint32_t raw[8] = {now, usb->ISTAT, usb->ERRSTAT, usb->CTL, usb->STAT,
        usb->ENDPOINT[2].ENDPT, 0, 0};
    // Validate SRAM before following the controller's descriptor-table pointer.
    if (address >= 0x20000000U && address <= 0x2001de00U) {
        auto* bdt = reinterpret_cast<volatile uint32_t*>(address);
        raw[6] = bdt[20]; raw[7] = bdt[22];
    }
    const auto key = k_spin_lock(&lock);
    if (!reason) {
        if (raw[2] && raw[2] != hardware[2]) record(7, raw[1], raw[2], now);
        std::memcpy(hardware, raw, sizeof(raw));
    }
    const auto& ep = endpoints[18]; // L260007 debug bulk IN 0x82
    if (open && !reason && ep.submitted != ep.completed + ep.enqueue_errors &&
        now - ep.last_submit_ms >= 5000U) {
        record(5, 0x82, ep.submitted - ep.completed - ep.enqueue_errors, now);
        reason = 2;
    }
    k_spin_unlock(&lock, key);
    k_work_reschedule(&sample, K_MSEC(250));
}
}
extern "C" void luna_usb_trace_marker(unsigned kind, unsigned ep, uint32_t value) {
    if (ep != 0x82 && kind != 13) return;
    const uint32_t now = k_uptime_get_32();
    const auto key = k_spin_lock(&lock);
    record(kind, ep, value, now);
    if ((kind >= 13 && kind <= 15) || (kind == 16 && value)) life(kind, ep, value, now);
    k_spin_unlock(&lock, key);
}
extern "C" int __real_usbd_ep_enqueue(const usbd_class_data*, net_buf*);
extern "C" int __wrap_usbd_ep_enqueue(const usbd_class_data* cls, net_buf* buf) {
    const uint8_t ep = udc_get_buf_info(buf)->ep;
    const uint32_t now = k_uptime_get_32();
    auto key = k_spin_lock(&lock);
    auto& s = endpoints[index(ep)]; ++s.submitted; s.last_submit_ms = now;
    record(1, ep, buf->len, now);
    k_spin_unlock(&lock, key);
    const int rc = __real_usbd_ep_enqueue(cls, buf);
    if (rc) {
        key = k_spin_lock(&lock); ++s.enqueue_errors;
        record(3, ep, static_cast<uint32_t>(rc), k_uptime_get_32());
        k_spin_unlock(&lock, key);
    }
    return rc;
}
extern "C" int __real_udc_submit_ep_event(const device*, net_buf*, int);
extern "C" int __wrap_udc_submit_ep_event(const device* dev, net_buf* buf, int err) {
    const uint8_t ep = udc_get_buf_info(buf)->ep;
    const uint32_t now = k_uptime_get_32();
    auto key = k_spin_lock(&lock);
    auto& s = endpoints[index(ep)]; ++s.completed; s.last_complete_ms = now;
    if (err) ++s.completion_errors;
    if (err && ep == 0x82) life(2, ep, static_cast<uint32_t>(err), now);
    record(2, ep, static_cast<uint32_t>(err), now);
    k_spin_unlock(&lock, key);
    const int rc = __real_udc_submit_ep_event(dev, buf, err);
    if (rc) {
        key = k_spin_lock(&lock); record(6, ep, static_cast<uint32_t>(rc), now);
        if (!reason) reason = 3;
        k_spin_unlock(&lock, key);
    }
    return rc;
}
extern "C" int __real_udc_submit_event(const device*, udc_event_type, int);
extern "C" int __wrap_udc_submit_event(const device* dev, udc_event_type type, int status) {
    if (type != UDC_EVT_SOF) {
        const auto key = k_spin_lock(&lock);
        record(4, static_cast<unsigned>(type), static_cast<uint32_t>(status), k_uptime_get_32());
        if (type == UDC_EVT_ERROR && !reason) reason = 1;
        k_spin_unlock(&lock, key);
    }
    return __real_udc_submit_event(dev, type, status);
}
void setupUSBTrace() noexcept {
    k_work_init_delayable(&sample, tick);
    k_work_reschedule(&sample, K_MSEC(250));
}
void snapshotUSBTrace(unsigned ep, unsigned offset, USBTraceSnapshot& out) noexcept {
    out = {};
    if (ep >= 32 || offset >= 64) return;
    // Fixed short critical sections: never copy the whole history with IRQs masked.
    auto key = k_spin_lock(&lock);
    const auto s = endpoints[ep];
    const uint32_t end = count, start = end > 64 ? end - 64 : 0;
    out.version = 2; out.frozen = reason != 0; out.reason = reason; out.event_count = end;
    const uint32_t life_end = lifecycle_count;
    std::memcpy(out.hardware, hardware, sizeof(hardware));
    k_spin_unlock(&lock, key);
    out.live[0] = k_uptime_get_32();
    luna_usb_trace_driver(&out.live[1]);
    luna_usb_trace_cdc(&out.live[9]);
    for (unsigned i=0; i<8 && i<life_end; ++i) {
        const uint32_t seq = (life_end > 8 ? life_end - 8 : 0) + i;
        key = k_spin_lock(&lock);
        const Event event = lifecycle[seq % 8];
        k_spin_unlock(&lock, key);
        if (event.sequence == seq) std::memcpy(out.lifecycle[i], &event, sizeof(event));
    }
    out.submitted=s.submitted; out.completed=s.completed;
    out.enqueue_errors=s.enqueue_errors; out.completion_errors=s.completion_errors;
    out.last_submit_ms=s.last_submit_ms; out.last_complete_ms=s.last_complete_ms;
    for (unsigned i=0; i<8; ++i) {
        const uint32_t seq = start + offset + i;
        if (seq >= end) break;
        key = k_spin_lock(&lock);
        const Event event = events[seq % 64];
        k_spin_unlock(&lock, key);
        if (event.sequence == seq) std::memcpy(out.events[i], &event, sizeof(event));
    }
}
#endif
