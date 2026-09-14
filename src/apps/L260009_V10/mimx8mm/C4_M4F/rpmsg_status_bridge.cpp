// SPDX-License-Identifier: Apache-2.0

#include "rpmsg_status_bridge.hpp"
#include "apps/L260009_V10/status_wire.hpp"
#include "common/hash.hpp"
#include "luna_os/driver/mcu/vLunaMcu.hpp"

#include <cstring>

#include <zephyr/device.h>
#include <zephyr/drivers/ipm.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <metal/io.h>
#include <metal/sys.h>
#include <openamp/open_amp.h>
#include <resource_table.h>
extern "C" {
#include <addr_translation.h>
#include <fsl_mu.h>
}

LOG_MODULE_REGISTER(l260009_rpmsg, LOG_LEVEL_INF);

extern "C" volatile uint32_t l260009_rpmsg_stage;
volatile uint32_t l260009_rpmsg_stage;
extern "C" volatile uint32_t l260009_rpmsg_notify_count;
volatile uint32_t l260009_rpmsg_notify_count;
extern "C" volatile uint32_t l260009_rpmsg_rx_notify_count;
volatile uint32_t l260009_rpmsg_rx_notify_count;
extern "C" volatile uint32_t l260009_rpmsg_rx_notify_id;
volatile uint32_t l260009_rpmsg_rx_notify_id;
extern "C" volatile uint32_t l260009_rpmsg_rx_notify_data;
volatile uint32_t l260009_rpmsg_rx_notify_data;
extern "C" volatile uint32_t l260009_rpmsg_notify_id;
volatile uint32_t l260009_rpmsg_notify_id;
extern "C" volatile int32_t l260009_rpmsg_notify_result;
volatile int32_t l260009_rpmsg_notify_result;
extern "C" volatile uint32_t l260009_rpmsg_mu_sr_before;
volatile uint32_t l260009_rpmsg_mu_sr_before;
extern "C" volatile uint32_t l260009_rpmsg_mu_sr_after;
volatile uint32_t l260009_rpmsg_mu_sr_after;
extern "C" volatile uint32_t l260009_rpmsg_mu_cr;
volatile uint32_t l260009_rpmsg_mu_cr;

#if !DT_HAS_CHOSEN(zephyr_ipc_shm)
#error "L260009 RPMsg requires zephyr,ipc_shm"
#endif

#if CONFIG_IPM_MAX_DATA_SIZE > 0
#define L260009_IPM_SEND(dev, wait, id, data, size) ipm_send(dev, wait, id, data, size)
#else
#define L260009_IPM_SEND(dev, wait, id, data, size) ipm_send(dev, wait, id, nullptr, 0)
#endif

namespace
{
constexpr std::size_t queue_depth = 8U;
constexpr std::size_t manager_stack_size = 4096U;
constexpr uint32_t linux_mu_message_channel = 1U;

struct sQueuedPayload
{
    uint32_t received_ms = 0U;
    uint8_t size = 0U;
    uint8_t bytes[nsL260009Status::max_payload_size]{};
};

K_MSGQ_DEFINE(status_queue, sizeof(sQueuedPayload), queue_depth, alignof(uint32_t));
K_SEM_DEFINE(ipm_notification, 0, 1);
K_THREAD_STACK_DEFINE(manager_stack, manager_stack_size);
struct k_thread manager_thread;

const struct device* const ipm_device = DEVICE_DT_GET(DT_CHOSEN(zephyr_ipc));
constexpr uintptr_t shm_start = DT_REG_ADDR(DT_CHOSEN(zephyr_ipc_shm));
constexpr std::size_t shm_size = DT_REG_SIZE(DT_CHOSEN(zephyr_ipc_shm));

metal_phys_addr_t shm_physmap = shm_start;
metal_phys_addr_t resource_physmap = 0U;
struct metal_io_region shm_io_data;
struct metal_io_region resource_io_data;
struct rpmsg_virtio_device rpmsg_virtio;
struct rpmsg_endpoint status_endpoint;
void* resource_table = nullptr;

atomic_t diag_enqueued;
atomic_t diag_sent;
atomic_t diag_queue_drops;
atomic_t diag_unavailable_drops;
atomic_t diag_send_drops;
atomic_t endpoint_ready;
atomic_t started;

void ipmCallback(const struct device*, void*, uint32_t id, volatile void* data)
{
    l260009_rpmsg_rx_notify_id = id;
    if (data != nullptr)
    {
        l260009_rpmsg_rx_notify_data =
            *static_cast<volatile uint32_t*>(data);
    }
    ++l260009_rpmsg_rx_notify_count;
    k_sem_give(&ipm_notification);
}

int endpointReceive(struct rpmsg_endpoint*, void*, size_t, uint32_t, void*)
{
    return RPMSG_SUCCESS;
}

void newService(struct rpmsg_device*, const char*, uint32_t)
{
}

int mailboxNotify(void*, uint32_t id)
{
    l260009_rpmsg_notify_id = id;
    l260009_rpmsg_mu_sr_before = MUB->SR;
    l260009_rpmsg_mu_cr = MUB->CR;
    /*
     * The OpenAMP notify ID identifies a virtqueue.  It is not the i.MX MU
     * message-register number.  Torizon's imx-rproc node binds both Linux
     * directions to MU message channel 1, so keep that transport endpoint
     * outside the logical RPMsg addressing.
     */
    l260009_rpmsg_notify_result = L260009_IPM_SEND(
        ipm_device, 0, linux_mu_message_channel, &id, sizeof(id));
    l260009_rpmsg_mu_sr_after = MUB->SR;
    ++l260009_rpmsg_notify_count;
    return l260009_rpmsg_notify_result;
}

bool initializePlatform() noexcept
{
	l260009_rpmsg_stage = 2U;
    struct metal_init_params metal_params = METAL_INIT_DEFAULTS;
    if (metal_init(&metal_params) != 0)
    {
        LOG_ERR("metal_init failed");
        return false;
    }
	l260009_rpmsg_stage = 3U;

    metal_io_init(&shm_io_data, reinterpret_cast<void*>(shm_start), &shm_physmap,
        shm_size, -1, 0, addr_translation_get_ops(shm_physmap));

    int resource_size = 0;
    rsc_table_get(&resource_table, &resource_size);
    resource_physmap = reinterpret_cast<uintptr_t>(resource_table);
    metal_io_init(&resource_io_data, resource_table, &resource_physmap,
        resource_size, -1, 0, nullptr);

    if (!device_is_ready(ipm_device))
    {
        LOG_ERR("IPM device is not ready");
        return false;
    }
	l260009_rpmsg_stage = 4U;
    ipm_register_callback(ipm_device, ipmCallback, nullptr);
    if (ipm_set_enabled(ipm_device, 1) != 0)
    {
        LOG_ERR("IPM enable failed");
        return false;
    }
	l260009_rpmsg_stage = 5U;
    return true;
}

struct rpmsg_device* createRpmsgDevice() noexcept
{
	l260009_rpmsg_stage = 6U;
    struct virtio_device* const vdev = rproc_virtio_create_vdev(
        VIRTIO_DEV_DEVICE, VDEV_ID, rsc_table_to_vdev(resource_table),
        &resource_io_data, nullptr, mailboxNotify, nullptr);
    if (vdev == nullptr)
    {
        LOG_ERR("rproc_virtio_create_vdev failed");
        return nullptr;
    }
	l260009_rpmsg_stage = 7U;

    rproc_virtio_wait_remote_ready(vdev);
	l260009_rpmsg_stage = 8U;
    struct fw_rsc_vdev_vring* vring = rsc_table_get_vring0(resource_table);
    if (rproc_virtio_init_vring(vdev, 0, vring->notifyid,
            reinterpret_cast<void*>(static_cast<uintptr_t>(vring->da)),
            &resource_io_data, vring->num, vring->align) != 0)
    {
        LOG_ERR("RPMsg vring0 init failed");
        return nullptr;
    }
	l260009_rpmsg_stage = 9U;
    vring = rsc_table_get_vring1(resource_table);
    if (rproc_virtio_init_vring(vdev, 1, vring->notifyid,
            reinterpret_cast<void*>(static_cast<uintptr_t>(vring->da)),
            &resource_io_data, vring->num, vring->align) != 0)
    {
        LOG_ERR("RPMsg vring1 init failed");
        return nullptr;
    }
	l260009_rpmsg_stage = 10U;
    if (rpmsg_init_vdev(&rpmsg_virtio, vdev, newService, &shm_io_data, nullptr) != 0)
    {
        LOG_ERR("rpmsg_init_vdev failed");
        return nullptr;
    }
	l260009_rpmsg_stage = 11U;
    return rpmsg_virtio_get_rpmsg_device(&rpmsg_virtio);
}

void manager(void*, void*, void*)
{
	l260009_rpmsg_stage = 1U;
    if (!initializePlatform())
    {
        return;
    }
    struct rpmsg_device* const rpdev = createRpmsgDevice();
    if (rpdev == nullptr)
    {
        return;
    }
    if (rpmsg_create_ept(&status_endpoint, rpdev, "rpmsg-tty",
            RPMSG_ADDR_ANY, RPMSG_ADDR_ANY, endpointReceive, nullptr) != 0)
    {
        LOG_ERR("RPMsg TTY endpoint creation failed");
        return;
    }
	l260009_rpmsg_stage = 12U;
    LOG_INF("RPMsg status endpoint announced");

    while (true)
    {
        if (k_sem_take(&ipm_notification, K_MSEC(10)) == 0)
        {
            /*
             * Linux transports the logical virtqueue ID in the MU payload,
             * while the Zephyr IPM callback exposes the physical MU register
             * as its id.  Process both RPMsg rings after a transport kick so
             * those two address spaces cannot be confused.
             */
            rproc_virtio_notified(rpmsg_virtio.vdev, RSC_NOTIFY_ID_ANY);
        }
        const bool ready = status_endpoint.dest_addr != RPMSG_ADDR_ANY;
        atomic_set(&endpoint_ready, ready ? 1 : 0);
        nsLunaPLC::platformMcu().communicationProgress();

        sQueuedPayload payload;
        while (k_msgq_get(&status_queue, &payload, K_NO_WAIT) == 0)
        {
            if (!ready)
            {
                atomic_inc(&diag_unavailable_drops);
                continue;
            }
            // RPMsg TTY is a byte stream on Linux: preserve framing and RX time.
            // This envelope is local to M4/Linux; E31B/DeSAB stays unchanged.
            uint8_t frame[13U + nsL260009Status::max_payload_size] = {'L','9','B','1'};
            for (unsigned i = 0; i < 4U; ++i)
            { frame[4U + i] = static_cast<uint8_t>(payload.received_ms >> (8U * i)); }
            frame[8] = payload.size;
            std::memcpy(frame + 9U, payload.bytes, payload.size);
            const auto crc = nsCommon::crc32c(frame, 9U + payload.size);
            for (unsigned i = 0; i < 4U; ++i)
            { frame[9U + payload.size + i] = static_cast<uint8_t>(crc >> (8U * i)); }
            if (rpmsg_trysend(&status_endpoint, frame, 13U + payload.size) < 0)
            {
                atomic_inc(&diag_send_drops);
                continue;
            }
            atomic_inc(&diag_sent);
        }
    }
}
} // namespace

namespace nsL260009Rpmsg
{
void start() noexcept
{
    if (!atomic_cas(&started, 0, 1))
    {
        return;
    }
    k_thread_create(&manager_thread, manager_stack, K_THREAD_STACK_SIZEOF(manager_stack),
        manager, nullptr, nullptr, nullptr, K_PRIO_PREEMPT(10), 0, K_NO_WAIT);
    k_thread_name_set(&manager_thread, "l260009_rpmsg");
}

bool enqueue(const uint8_t* payload, std::size_t size) noexcept
{
    if (payload == nullptr || !nsL260009Status::validPayloadSize(size))
    {
        return false;
    }
    sQueuedPayload queued;
    queued.received_ms = k_uptime_get_32();
    queued.size = static_cast<uint8_t>(size);
    std::memcpy(queued.bytes, payload, size);
    if (k_msgq_put(&status_queue, &queued, K_NO_WAIT) != 0)
    {
        atomic_inc(&diag_queue_drops);
        return false;
    }
    atomic_inc(&diag_enqueued);
    return true;
}

sDiagnostics diagnostics() noexcept
{
    return {
        static_cast<uint32_t>(atomic_get(&diag_enqueued)),
        static_cast<uint32_t>(atomic_get(&diag_sent)),
        static_cast<uint32_t>(atomic_get(&diag_queue_drops)),
        static_cast<uint32_t>(atomic_get(&diag_unavailable_drops)),
        static_cast<uint32_t>(atomic_get(&diag_send_drops)),
        atomic_get(&endpoint_ready) != 0};
}
} // namespace nsL260009Rpmsg
