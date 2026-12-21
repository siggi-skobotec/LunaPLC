/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "update_service.hpp"
#include "transaction_storage.h"
#include "image_set.h"
#include "luna_os/cLuna.hpp"
#include <zephyr/dfu/flash_img.h>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/mgmt/mcumgr/mgmt/callbacks.h>
#include <zephyr/mgmt/mcumgr/mgmt/handlers.h>
#include <zephyr/mgmt/mcumgr/smp/smp.h>
#include <mgmt/mcumgr/util/zcbor_bulk.h>
#include <zcbor_encode.h>
#include <zcbor_decode.h>
#include <atomic>
#include <cstring>

namespace luna::update {
namespace {
using namespace nsLunaPLC;
constexpr unsigned count = CONFIG_UPDATEABLE_IMAGE_NUMBER;
static_assert(count > 0 && count <= LUNA_UPDATE_MAX_IMAGES);
BUILD_ASSERT(IS_ENABLED(CONFIG_MCUBOOT_BOOTLOADER_MODE_SWAP_USING_OFFSET));
constexpr uint16_t group_id = 64;
constexpr uint32_t all = (1U << count) - 1U;
cLuna* plc;
bool (*park)() noexcept;
std::atomic<bool> healthy{false};
std::atomic_flag lock = ATOMIC_FLAG_INIT;
bool command_locked, prepared, failed, restarting, parked, trial, deciding;
char serial[33]{};
uint32_t session, capacities[count], bases[count], current, received, completed;
uint32_t reset_cause;
uint32_t previous_offset, previous_size;
uint8_t previous_data[512], cohort[32];
uint8_t active_hashes[count][32];
luna_update_record record{};
flash_img_context stream{};
int64_t trial_end, safe_since, progress_at, restart_at;
k_work_delayable work;

bool safe() { return plc->operatingProgram() == ecOperatingProgram::safe; }
bool quiesce() {
    if (!safe()) return false;
    if (!parked) parked = !park || park();
    return parked;
}
void close_stream() {
    if (stream.flash_area) flash_area_close(stream.flash_area);
    stream.flash_area = nullptr;
}
int fail() { failed = true; close_stream(); return MGMT_ERR_EUNKNOWN; }
bool number(zcbor_state_t* z, const char* key, uint32_t n) {
    return zcbor_tstr_encode_ptr(z, key, strlen(key)) && zcbor_uint32_put(z, n);
}
bool text(zcbor_state_t* z, const char* key, const char* value) {
    return zcbor_tstr_encode_ptr(z, key, strlen(key)) && zcbor_tstr_encode_ptr(z, value, strlen(value));
}
bool bytes(zcbor_state_t* z, const char* key, const void* value, size_t n) {
    return zcbor_tstr_encode_ptr(z, key, strlen(key)) &&
        zcbor_bstr_encode_ptr(z, static_cast<const char*>(value), n);
}
int status(smp_streamer* ctxt) {
    auto* z = ctxt->writer->zs;
    return number(z, "protocol", 2) && text(z, "serial", serial) &&
        number(z, "session", session) && number(z, "count", count) &&
        number(z, "reset_cause", reset_cause) &&
        number(z, "state", static_cast<unsigned>(plc->operatingProgram())) &&
        number(z, "transaction", record.state) && number(z, "prepared", prepared) &&
        number(z, "failed", failed) && number(z, "image", current) &&
        number(z, "received", received) && number(z, "completed", completed) &&
        number(z, "restarting", restarting) ? MGMT_ERR_EOK : MGMT_ERR_EMSGSIZE;
}
struct AreaReader { const flash_area* area; uint32_t base; };
int read(void* ctx, uint32_t offset, void* data, size_t size) {
    auto* r = static_cast<AreaReader*>(ctx);
    return flash_area_read(r->area, r->base + offset, data, size);
}
int field(unsigned image, bool secondary, uint16_t tag, void* out, size_t size) {
    const flash_area* area;
    if (flash_area_open(luna_tx_area_id(image, secondary), &area)) return -1;
    AreaReader reader{area, secondary ? bases[image] : 0U};
    int result = luna_image_field(read, &reader, area->fa_size - reader.base, tag, out, size);
    flash_area_close(area); return result;
}
bool staged(unsigned i) {
    uint8_t hash[32], active_cid[16], new_cid[16], actual_cohort[32];
    uint32_t size;
    return !luna_tx_image_size(i, 1, bases[i], &size) && size == record.images[i].new_size &&
        !luna_tx_image_hash(i, 1, bases[i], size, hash) &&
        !memcmp(hash, record.images[i].new_hash, 32) &&
        field(i, false, 0x75, active_cid, 16) == 16 &&
        field(i, true, 0x75, new_cid, 16) == 16 && !memcmp(active_cid, new_cid, 16) &&
        field(i, true, 0xa1, actual_cohort, 32) == 32 && !memcmp(cohort, actual_cohort, 32);
}
int component(smp_streamer* ctxt) {
    uint32_t image = count;
    static constexpr uint8_t key[] = "image";
    zcbor_map_decode_key_val fields[] = {ZCBOR_MAP_DECODE_KEY_DECODER(key, zcbor_uint32_decode, &image)};
    size_t found = 0;
    if (zcbor_map_decode_bulk(ctxt->reader->zs, fields, 1, &found) || found != 1 || image >= count)
        return MGMT_ERR_EINVAL;
    char identity[512]{}; uint8_t active_cohort[32];
    const int n = field(image, false, 0xa0, identity, sizeof(identity) - 1);
    if (n < 1 || field(image, false, 0xa1, active_cohort, 32) != 32) return MGMT_ERR_EUNKNOWN;
    // ACCEPTED points at new, FAILED at old. Both were checked by MCUboot.
    const auto* hash = active_hashes[image];
    auto* z = ctxt->writer->zs;
    return number(z, "image", image) && number(z, "capacity", capacities[image]) &&
        text(z, "identity", identity) && text(z, "version", CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION) &&
        bytes(z, "cohort", active_cohort, 32) &&
        bytes(z, "sha", hash, 32) ? MGMT_ERR_EOK : MGMT_ERR_EMSGSIZE;
}
int prepare(smp_streamer* ctxt) {
    zcbor_string id{}, descriptors{}, set{}; uint32_t nonce = 0;
    static constexpr uint8_t k_id[]="serial", k_nonce[]="session", k_images[]="images", k_set[]="cohort";
    zcbor_map_decode_key_val fields[] = {
        ZCBOR_MAP_DECODE_KEY_DECODER(k_id, zcbor_tstr_decode, &id),
        ZCBOR_MAP_DECODE_KEY_DECODER(k_nonce, zcbor_uint32_decode, &nonce),
        ZCBOR_MAP_DECODE_KEY_DECODER(k_images, zcbor_bstr_decode, &descriptors),
        ZCBOR_MAP_DECODE_KEY_DECODER(k_set, zcbor_bstr_decode, &set)};
    size_t found = 0;
    if (zcbor_map_decode_bulk(ctxt->reader->zs, fields, 4, &found) || found != 4 ||
        id.len != 32 || memcmp(id.value, serial, 32) || nonce != session ||
        descriptors.len != count * 36 || set.len != 32) return MGMT_ERR_EINVAL;
    if (failed || restarting || trial || deciding) return MGMT_ERR_EBUSY;
    for (unsigned i = 0; i < 32; ++i)
        if (!((set.value[i] >= '0' && set.value[i] <= '9') ||
              (set.value[i] >= 'a' && set.value[i] <= 'f'))) return MGMT_ERR_EINVAL;
    for (unsigned i = 0; i < count; ++i) {
        const auto size = sys_get_le32(descriptors.value + i * 36);
        if (size < 32 || size > capacities[i]) return MGMT_ERR_EINVAL;
        if (prepared && (record.images[i].new_size != size ||
            memcmp(record.images[i].new_hash, descriptors.value + i * 36 + 4, 32))) return MGMT_ERR_EBUSY;
    }
    if (prepared) return memcmp(cohort, set.value, 32) ? MGMT_ERR_EBUSY : status(ctxt);
    // RAM preparation alone never arms a slot. A broken upload boots the old set.
    for (unsigned i = 0; i < count; ++i) {
        auto& image = record.images[i];
        if (luna_tx_image_size(i, 0, 0, &image.old_size) ||
            luna_tx_image_hash(i, 0, 0, image.old_size, image.old_hash)) return fail();
        image.new_size = sys_get_le32(descriptors.value + i * 36);
        memcpy(image.new_hash, descriptors.value + i * 36 + 4, 32);
    }
    memcpy(cohort, set.value, 32);
    prepared = true; plc->requestShutdown();
    return status(ctxt);
}
int chunk(smp_streamer* ctxt) {
    uint32_t image = count, off = UINT32_MAX; zcbor_string data{};
    static constexpr uint8_t k_image[]="image", k_off[]="off", k_data[]="data";
    zcbor_map_decode_key_val fields[] = {
        ZCBOR_MAP_DECODE_KEY_DECODER(k_image, zcbor_uint32_decode, &image),
        ZCBOR_MAP_DECODE_KEY_DECODER(k_off, zcbor_uint32_decode, &off),
        ZCBOR_MAP_DECODE_KEY_DECODER(k_data, zcbor_bstr_decode, &data)};
    size_t found = 0;
    if (zcbor_map_decode_bulk(ctxt->reader->zs, fields, 3, &found) || found != 3 ||
        image >= count || !data.len || data.len > sizeof(previous_data)) return MGMT_ERR_EINVAL;
    if (!prepared || failed || restarting || !quiesce()) return MGMT_ERR_EBUSY;
    if (image == current && previous_size && off == previous_offset && data.len == previous_size &&
        !memcmp(data.value, previous_data, data.len)) return status(ctxt);
    if (image == current + 1 && (completed & (1U << current)) && off == 0) {
        current = image; received = 0; previous_size = 0;
    }
    if (image != current || (completed & (1U << image)) || off != received ||
        off > record.images[image].new_size || data.len > record.images[image].new_size - off)
        return MGMT_ERR_EINVAL;
    if (!received && flash_img_init_id(&stream, luna_tx_area_id(image, 1))) return fail();
    const bool last = off + data.len == record.images[image].new_size;
    if (flash_img_buffered_write(&stream, data.value, data.len, last)) return fail();
    previous_offset = off; previous_size = data.len;
    memcpy(previous_data, data.value, data.len);
    received += data.len; progress_at = k_uptime_get();
    if (last) {
        if (!staged(image)) return fail();
        completed |= 1U << image;
    }
    return status(ctxt);
}
int activate(smp_streamer* ctxt) {
    if (restarting) return status(ctxt);
    if (!prepared || failed || completed != all || !quiesce()) return MGMT_ERR_EBUSY;
    for (unsigned i = 0; i < count; ++i) if (!staged(i)) return fail();
    record.state = LUNA_UPDATE_PREPARED;
    if (luna_tx_append(&record)) return fail();
    restarting = true; restart_at = k_uptime_get() + 1000;
    return status(ctxt);
}
mgmt_cb_return command(uint32_t event, mgmt_cb_return previous, int32_t* rc,
                      uint16_t*, bool*, void* data, size_t) {
    if (event == MGMT_EVT_OP_CMD_DONE) {
        if (command_locked) { command_locked = false; lock.clear(std::memory_order_release); }
        return MGMT_CB_OK;
    }
    if (previous != MGMT_CB_OK) return previous;
    const auto* cmd = static_cast<mgmt_evt_op_cmd_arg*>(data);
    const bool allowed = cmd->group == group_id &&
        (((cmd->id == 0 || cmd->id == 3) && cmd->op == MGMT_OP_READ) ||
         ((cmd->id == 1 || cmd->id == 2 || cmd->id == 4) && cmd->op == MGMT_OP_WRITE));
    if (!allowed) { *rc = MGMT_ERR_EACCESSDENIED; return MGMT_CB_ERROR_RC; }
    if (lock.test_and_set(std::memory_order_acquire)) { *rc = MGMT_ERR_EBUSY; return MGMT_CB_ERROR_RC; }
    command_locked = true;
    return MGMT_CB_OK;
}
void deadline(k_work*) {
    if (!lock.test_and_set(std::memory_order_acquire)) {
        const auto now = k_uptime_get();
        if (trial && now >= trial_end) sys_reboot(SYS_REBOOT_COLD);
        if (trial && healthy.load(std::memory_order_acquire) && !deciding) {
            deciding = true; plc->requestShutdown();
        }
        if (deciding && quiesce()) {
            record.state = LUNA_UPDATE_ACCEPTED;
            if (luna_tx_append(&record)) sys_reboot(SYS_REBOOT_COLD);
            // Boot completes native confirmations from this durable decision.
            sys_reboot(SYS_REBOOT_COLD);
        }
        if (safe()) {
            if (!safe_since) { safe_since = now; progress_at = now; }
            if ((restarting && now >= restart_at) || now - progress_at >= CONFIG_LUNA_UPDATE_IDLE_TIMEOUT_MS)
                sys_reboot(SYS_REBOOT_COLD);
        }
        lock.clear(std::memory_order_release);
    }
    k_work_reschedule(&work, K_MSEC(100));
}
const mgmt_handler handlers[] = {{status, nullptr}, {nullptr, prepare}, {nullptr, activate},
                                 {component, nullptr}, {nullptr, chunk}};
mgmt_group group{};
mgmt_callback commands{};
}
void reportHealthy(bool value) noexcept { healthy.store(value, std::memory_order_release); }
bool trialPending() noexcept { return trial; }
bool setup(cLuna& luna, uint32_t nonce, uint32_t trial_ms, bool (*quiesce_peer)() noexcept) noexcept {
    if (plc || !nonce || !trial_ms || luna_tx_read(&record) || record.count != count ||
        (record.state != LUNA_UPDATE_ACCEPTED && record.state != LUNA_UPDATE_FAILED &&
         record.state != LUNA_UPDATE_TESTING)) return false;
    for (unsigned i = 0; i < count; ++i) {
        memcpy(active_hashes[i], record.state == LUNA_UPDATE_FAILED ?
            record.images[i].old_hash : record.images[i].new_hash, 32);
        const flash_area* area; flash_pages_info page;
        if (flash_area_open(luna_tx_area_id(i, 1), &area)) return false;
        const int result = flash_get_page_info_by_offs(area->fa_dev, area->fa_off, &page);
        if (result || page.start_offset != area->fa_off || area->fa_size <= 2 * page.size) {
            flash_area_close(area); return false;
        }
        bases[i] = page.size; capacities[i] = area->fa_size - 2 * page.size;
        flash_area_close(area);
    }
    uint8_t uid[16];
    if (luna.mcu().uniqueId(uid, sizeof(uid)) != 16) return false;
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 16; ++i) { serial[2*i] = hex[uid[i] >> 4]; serial[2*i+1] = hex[uid[i] & 15]; }
    plc = &luna; park = quiesce_peer; session = nonce;
    if (hwinfo_get_reset_cause(&reset_cause)) reset_cause = 0;
    (void)hwinfo_clear_reset_cause();
    trial = record.state == LUNA_UPDATE_TESTING;
    trial_end = k_uptime_get() + trial_ms;
    group.mg_group_id = group_id; group.mg_handlers = handlers; group.mg_handlers_count = ARRAY_SIZE(handlers);
    commands.callback = command; commands.event_id = MGMT_EVT_OP_CMD_RECV | MGMT_EVT_OP_CMD_DONE;
    mgmt_register_group(&group); mgmt_callback_register(&commands);
    k_work_init_delayable(&work, deadline); k_work_reschedule(&work, K_MSEC(100));
    return true;
}
}
