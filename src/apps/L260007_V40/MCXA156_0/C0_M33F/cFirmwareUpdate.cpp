// SPDX-License-Identifier: Apache-2.0
#include "cFirmwareUpdate.hpp"
#if defined(CONFIG_LUNA_USB_UPDATE)
#include "luna_os/cLuna.hpp"
#include "luna-update-identity.h"
#include "luna_os/driver/zephyr/USBTrace.hpp"
#include <zephyr/dfu/flash_img.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/mgmt/mcumgr/mgmt/callbacks.h>
#include <zephyr/mgmt/mcumgr/mgmt/handlers.h>
#include <zephyr/mgmt/mcumgr/smp/smp.h>
#include <zephyr/mgmt/mcumgr/grp/img_mgmt/img_mgmt.h>
#include <mgmt/mcumgr/util/zcbor_bulk.h>
#include <zcbor_encode.h>
#include <zcbor_decode.h>
#include <cstring>
#include <atomic>

namespace {
using namespace nsLunaPLC;
BUILD_ASSERT(IS_ENABLED(CONFIG_MCUBOOT_BOOTLOADER_MODE_SWAP_USING_OFFSET));
BUILD_ASSERT(!IS_ENABLED(CONFIG_MCUMGR_GRP_IMG_DIRECT_UPLOAD));
constexpr uint16_t group_id = 64; // Luna SMP v1, documented in usb-firmware-update.md
cLuna* plc;
char serial[33]{};
uint32_t session;
uint32_t boot_reset_cause;
std::atomic_flag transaction = ATOMIC_FLAG_INIT;
bool command_locked, prepared, complete, restarting;
uint32_t image_size, received, image_capacity;
uint8_t expected_hash[32]{};
int64_t last_progress, safe_since, restart_at;
k_work_delayable deadline_work;
uint8_t check_buffer[512]{};

bool safe() { return plc && plc->operatingProgram() == ecOperatingProgram::safe; }
bool key_u32(zcbor_state_t* z, const char* key, uint32_t value) {
    return zcbor_tstr_encode_ptr(z, key, strlen(key)) && zcbor_uint32_put(z, value);
}
bool key_text(zcbor_state_t* z, const char* key, const char* value) {
    return zcbor_tstr_encode_ptr(z, key, strlen(key)) &&
        zcbor_tstr_encode_ptr(z, value, strlen(value));
}
int status(smp_streamer* ctxt) {
    auto* z = ctxt->writer->zs;
    const bool ok = key_u32(z, "protocol", 1) && key_text(z, "serial", serial) &&
        key_u32(z, "session", session) && key_u32(z, "state", static_cast<uint8_t>(plc->operatingProgram())) &&
        key_u32(z, "received", received) && key_u32(z, "size", image_size) &&
        key_u32(z, "complete", complete) && key_u32(z, "prepared", prepared) &&
        key_u32(z, "image_capacity", image_capacity) &&
        key_u32(z, "uptime_ms", static_cast<uint32_t>(k_uptime_get())) &&
        key_u32(z, "plc_ms", static_cast<uint32_t>(plc->ms())) &&
        key_u32(z, "watchdog_feeds", plc->mcu().watchdogSnapshot().feeds) &&
        key_u32(z, "idle_ms", safe_since ? static_cast<uint32_t>(k_uptime_get() - last_progress) : 0) &&
        key_u32(z, "reset_cause", boot_reset_cause) &&
        key_text(z, "identity", luna_update_identity_json) &&
        key_text(z, "version", CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION);
    return ok ? MGMT_ERR_EOK : MGMT_ERR_EMSGSIZE;
}
int prepare(smp_streamer* ctxt) {
    zcbor_string id{}, hash{};
    uint32_t nonce = 0, size = 0;
    static constexpr uint8_t serial_key[] = "serial", session_key[] = "session",
        size_key[] = "size", sha_key[] = "sha";
    zcbor_map_decode_key_val fields[] = {
        ZCBOR_MAP_DECODE_KEY_DECODER(serial_key, zcbor_tstr_decode, &id),
        ZCBOR_MAP_DECODE_KEY_DECODER(session_key, zcbor_uint32_decode, &nonce),
        ZCBOR_MAP_DECODE_KEY_DECODER(size_key, zcbor_uint32_decode, &size),
        ZCBOR_MAP_DECODE_KEY_DECODER(sha_key, zcbor_bstr_decode, &hash),
    };
    size_t found = 0;
    if (zcbor_map_decode_bulk(ctxt->reader->zs, fields, ARRAY_SIZE(fields), &found) || found != 4 ||
        id.len != strlen(serial) || memcmp(id.value, serial, id.len) || nonce != session ||
        hash.len != sizeof(expected_hash) || size < 32 ||
        size > image_capacity)
        return MGMT_ERR_EINVAL;
    if (restarting || (prepared && (size != image_size || memcmp(hash.value, expected_hash, 32))))
        return MGMT_ERR_EBUSY;
    if (!prepared) {
        memcpy(expected_hash, hash.value, 32);
        image_size = size; received = 0; complete = false; prepared = true;
        plc->requestShutdown();
    }
    // Polling must not keep an abandoned update alive indefinitely.
    return status(ctxt);
}

#if defined(CONFIG_LUNA_USB_TRACE)
int usb_trace(smp_streamer* ctxt) {
    uint32_t ep=18, offset=0;
    static constexpr uint8_t ep_key[]="ep", offset_key[]="offset";
    zcbor_map_decode_key_val fields[] = {
        ZCBOR_MAP_DECODE_KEY_DECODER(ep_key, zcbor_uint32_decode, &ep),
        ZCBOR_MAP_DECODE_KEY_DECODER(offset_key, zcbor_uint32_decode, &offset),
    };
    size_t found=0;
    if (zcbor_map_decode_bulk(ctxt->reader->zs, fields, ARRAY_SIZE(fields), &found) ||
        ep>=32 || offset>=64) return MGMT_ERR_EINVAL;
    USBTraceSnapshot snapshot{};
    snapshotUSBTrace(ep, offset, snapshot);
    auto* z=ctxt->writer->zs;
    bool ok=key_u32(z,"version",snapshot.version) && key_u32(z,"frozen",snapshot.frozen) &&
        key_u32(z,"reason",snapshot.reason) && key_u32(z,"event_count",snapshot.event_count) &&
        key_u32(z,"ep",ep) && key_u32(z,"submitted",snapshot.submitted) &&
        key_u32(z,"completed",snapshot.completed) && key_u32(z,"enqueue_errors",snapshot.enqueue_errors) &&
        key_u32(z,"completion_errors",snapshot.completion_errors) &&
        key_u32(z,"last_submit_ms",snapshot.last_submit_ms) &&
        key_u32(z,"last_complete_ms",snapshot.last_complete_ms) &&
        zcbor_tstr_encode_ptr(z,"hardware",8) && zcbor_list_start_encode(z,8);
    for (auto word:snapshot.hardware) ok=ok && zcbor_uint32_put(z,word);
    ok=ok && zcbor_list_end_encode(z,8) &&
        zcbor_tstr_encode_ptr(z,"events",6) && zcbor_list_start_encode(z,8);
    for (const auto& event:snapshot.events) {
        ok=ok && zcbor_list_start_encode(z,5);
        for (auto word:event) ok=ok && zcbor_uint32_put(z,word);
        ok=ok && zcbor_list_end_encode(z,5);
    }
    ok=ok && zcbor_list_end_encode(z,8) && zcbor_tstr_encode_ptr(z,"live",4) && zcbor_list_start_encode(z,12);
    for (auto word:snapshot.live) ok=ok && zcbor_uint32_put(z,word);
    ok=ok && zcbor_list_end_encode(z,12) && zcbor_tstr_encode_ptr(z,"lifecycle",9) && zcbor_list_start_encode(z,8);
    for (const auto& event:snapshot.lifecycle) {
        ok=ok && zcbor_list_start_encode(z,5);
        for (auto word:event) ok=ok && zcbor_uint32_put(z,word);
        ok=ok && zcbor_list_end_encode(z,5);
    }
    ok=ok && zcbor_list_end_encode(z,8);
    return ok ? MGMT_ERR_EOK : MGMT_ERR_EMSGSIZE;
}
#endif

bool matching_class() {
    const flash_area* area = nullptr;
    if (flash_area_open(PARTITION_ID(slot1_partition), &area)) return false;
    const size_t base = boot_get_image_start_offset(area->fa_id);
    uint8_t header[32], entry[4], cid[16];
    bool match = false;
    if (!flash_area_read(area, base, header, sizeof(header)) && sys_get_le32(header) == 0x96f3b83d) {
        const uint32_t hsize = sys_get_le16(header + 8), psize = sys_get_le16(header + 10);
        const uint32_t body = sys_get_le32(header + 12);
        if (hsize >= 32 && hsize <= image_size && body <= image_size - hsize &&
            psize >= 4 && psize <= image_size - hsize - body && psize <= 4096) {
            uint32_t pos = hsize + body, end = pos + psize;
            if (!flash_area_read(area, base + pos, entry, 4) &&
                sys_get_le16(entry) == 0x6908 && sys_get_le16(entry + 2) == psize) {
                pos += 4;
                unsigned count = 0;
                while (pos + 4 <= end && count++ < 32) {
                    if (flash_area_read(area, base + pos, entry, 4)) break;
                    const uint16_t tag = sys_get_le16(entry), len = sys_get_le16(entry + 2);
                    pos += 4;
                    if (len > end - pos) { match = false; break; }
                    if (tag == 0x75) {
                        if (match || len != 16 || flash_area_read(area, base + pos, cid, 16) ||
                            memcmp(cid, luna_update_cid, 16)) { match = false; break; }
                        match = true;
                    }
                    pos += len;
                }
                if (pos != end) match = false;
            }
        }
    }
    flash_area_close(area);
    return match;
}
int activate(smp_streamer* ctxt) {
    if (!safe() || !prepared || !complete || received != image_size || restarting)
        return MGMT_ERR_EBUSY;
    const flash_area* area = nullptr;
    if (flash_area_open(PARTITION_ID(slot1_partition), &area)) return MGMT_ERR_EUNKNOWN;
    const flash_area_check check{expected_hash, image_size,
        boot_get_image_start_offset(area->fa_id), check_buffer, sizeof(check_buffer)};
    const int checked = flash_area_check_int_sha256(area, &check);
    flash_area_close(area);
    if (checked || !matching_class()) return MGMT_ERR_EINVAL;
    // MCUboot performs the authoritative signature check before activation.
    if (boot_request_upgrade(BOOT_UPGRADE_TEST)) return MGMT_ERR_EUNKNOWN;
    restarting = true;
    restart_at = k_uptime_get() + 1000;
    return status(ctxt);
}

mgmt_cb_return command_event(uint32_t event, mgmt_cb_return previous, int32_t* rc,
    uint16_t*, bool*, void* data, size_t) {
    if (event == MGMT_EVT_OP_CMD_DONE) {
        if (command_locked) { command_locked = false; transaction.clear(std::memory_order_release); }
        return MGMT_CB_OK;
    }
    if (previous != MGMT_CB_OK) return previous;
    const auto* command = static_cast<mgmt_evt_op_cmd_arg*>(data);
    if (transaction.test_and_set(std::memory_order_acquire)) {
        *rc = MGMT_ERR_EBUSY; return MGMT_CB_ERROR_RC;
    }
    command_locked = true;
    // No generic erase/confirm/reset commands: activation has a separate gate.
    const bool allowed = (command->group == group_id &&
        (command->id == 0 || command->id == 3) && command->op == MGMT_OP_READ) ||
        (!restarting && (command->group == group_id ||
        (command->group == MGMT_GROUP_ID_IMAGE &&
         (command->op == MGMT_OP_READ ||
          (command->id == IMG_MGMT_ID_UPLOAD && prepared && safe())))));
    if (!allowed) { *rc = MGMT_ERR_EACCESSDENIED; return MGMT_CB_ERROR_RC; }
    return MGMT_CB_OK;
}
mgmt_cb_return image_event(uint32_t event, mgmt_cb_return previous, int32_t* rc,
    uint16_t*, bool*, void* data, size_t) {
    if (previous != MGMT_CB_OK) return previous;
    if (event == MGMT_EVT_OP_IMG_MGMT_DFU_CHUNK) {
        const auto* check = static_cast<img_mgmt_upload_check*>(data);
        if (!safe() || !prepared || restarting || check->req->image != 0 ||
            check->action->area_id != PARTITION_ID(slot1_partition) ||
            check->action->size != image_size || check->req->off > image_size ||
            check->req->img_data.len > image_size - check->req->off ||
            (check->req->off == 0 && (check->req->data_sha.len != 32 ||
             memcmp(check->req->data_sha.value, expected_hash, 32)))) {
            *rc = MGMT_ERR_EACCESSDENIED; return MGMT_CB_ERROR_RC;
        }
        complete = false;
    } else if (event == MGMT_EVT_OP_IMG_MGMT_DFU_PENDING ||
               event == MGMT_EVT_OP_IMG_MGMT_DFU_CHUNK_WRITE_COMPLETE) {
        const uint32_t next = g_img_mgmt_state.off;
        if (next > received) { received = next; last_progress = k_uptime_get(); }
        complete = event == MGMT_EVT_OP_IMG_MGMT_DFU_PENDING && received == image_size;
    } else if (event == MGMT_EVT_OP_IMG_MGMT_DFU_STOPPED) complete = false;
    return MGMT_CB_OK;
}
void deadline(k_work*) {
    if (!transaction.test_and_set(std::memory_order_acquire)) {
        const auto now = k_uptime_get();
        if (safe()) {
            if (!safe_since) { safe_since = now; last_progress = now; }
            if ((restarting && now >= restart_at) ||
                now - last_progress >= CONFIG_LUNA_UPDATE_IDLE_TIMEOUT_MS)
                sys_reboot(SYS_REBOOT_COLD);
        }
        transaction.clear(std::memory_order_release);
    }
    k_work_reschedule(&deadline_work, K_MSEC(250));
}
const mgmt_handler handlers[] = {{status, nullptr}, {nullptr, prepare}, {nullptr, activate},
#if defined(CONFIG_LUNA_USB_TRACE)
    {usb_trace, nullptr}
#endif
};
mgmt_group group{};
mgmt_callback commands{}, images{};
}
bool setupFirmwareUpdate(nsLunaPLC::cLuna& luna) noexcept {
    if (plc) return false;
    // Reserve complete first (swap offset) and last (trailer/status) sectors.
    // boot_get_trailer_status_offset() covers flags, NOT the entire swap area.
    constexpr size_t reserved = 2U * DT_PROP(DT_NODELABEL(flash), erase_block_size);
    BUILD_ASSERT(CONFIG_ROM_END_OFFSET <= reserved);
    constexpr auto capacity = PARTITION_SIZE(slot1_partition) - reserved;
    BUILD_ASSERT(capacity >= 32 && capacity < PARTITION_SIZE(slot1_partition));
    image_capacity = capacity;
    uint8_t uid[16];
    const auto length = luna.mcu().uniqueId(uid, sizeof(uid));
    if (length != 16) return false;
    constexpr char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < length; ++i) { serial[2*i] = hex[uid[i] >> 4]; serial[2*i+1] = hex[uid[i] & 15]; }
    plc = &luna;
    (void)hwinfo_get_reset_cause(&boot_reset_cause);
    (void)hwinfo_clear_reset_cause();
    session = k_cycle_get_32();
    group.mg_group_id = group_id; group.mg_handlers = handlers; group.mg_handlers_count = ARRAY_SIZE(handlers);
    commands.callback = command_event; commands.event_id = MGMT_EVT_OP_CMD_RECV | MGMT_EVT_OP_CMD_DONE;
    images.callback = image_event; images.event_id = MGMT_EVT_OP_IMG_MGMT_ALL;
    mgmt_register_group(&group); mgmt_callback_register(&commands); mgmt_callback_register(&images);
    k_work_init_delayable(&deadline_work, deadline);
    k_work_reschedule(&deadline_work, K_MSEC(250));
    return true;
}
#endif
