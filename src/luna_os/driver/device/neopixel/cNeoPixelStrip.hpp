// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <zephyr/drivers/led_strip.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/spi.h>
#include "pixel.hpp"
#include "common/graphics/frame_queue.hpp"
#include <zephyr/sys/atomic.h>

#include "luna_os/core/cLunaNamespace/cLunaNamespace.hpp"

namespace nsLunaPLC {
class cLuna;

namespace nsNeoPixel {

template <size_t Count>
struct sStripBuffers {
    static_assert(Count > 0);
    led_rgb frames[2][Count]{};
    uint8_t lit[(Count + 7) / 8]{};
};

struct sWireOutput {
    spi_dt_spec spi;
    uint8_t* buffers[3];
    size_t bytes;
    uint32_t resetUs;
    bool measure;
};

struct sTransfers {
    uint64_t cycles = 0;
    uint32_t maximum = 0, last = 0, completed = 0, late = 0, replaced = 0;
};

enum class ecOutputState { pending, dark, lit, failed };

/** Exclusive Luna device over a Zephyr NeoPixel-compatible strip backend.
 * Book once in setup. The stack and buffers must live until firmware reset.
 * A single Luna thread owns submit(), blackout() and reportErrors(). The output
 * worker never reads PLC objects. Frame handoff takes no SPI wait or allocation.
 */
class cNeoPixelStrip final {
public:
    static constexpr uint32_t milliampsPerPixel = 50;

    explicit cNeoPixelStrip(const device* strip) noexcept : strip_(strip) {}

    template <size_t Count>
    bool book(uint32_t maxCurrentMa, sStripBuffers<Count>& buffers,
              k_thread_stack_t* stack, size_t stackSize, int priority,
              uint32_t currentPerPixelMa = milliampsPerPixel) noexcept
    {
        return book(maxCurrentMa, buffers.frames[0], buffers.frames[1], buffers.lit, Count,
                    stack, stackSize, priority, currentPerPixelMa);
    }

    /** Snapshot exactly the booked number of linked pixels. A newer snapshot
     * replaces an unsent one. Malformed lists are rejected before publication.
     * After booking or a failed transfer, wait for a successful blackout
     * before submitting a snapshot that should light pixels. */
    [[nodiscard]] bool submit(const sNeoPixel* head) noexcept;
    // Optional pre-encoded path for strips with budget for every pixel.
    // Configure once during setup, same SPI device and lifetime as the strip.
    // One producer writes only the returned slot until publish/cancel.
    bool configureWire(const sWireOutput& output) noexcept;
    int beginWire() noexcept;
    void cancelWire() noexcept;
    bool publishWire(bool lit) noexcept;
    sTransfers transfers() noexcept;
    void blackout() noexcept;
    ecOutputState outputState() noexcept;
    void reportErrors(cLuna& luna) noexcept;

private:
    bool book(uint32_t maxCurrentMa, led_rgb* first, led_rgb* second, uint8_t* lit,
              size_t count, k_thread_stack_t* stack, size_t stackSize, int priority,
              uint32_t currentPerPixelMa) noexcept;
    led_rgb* reserveFrame() noexcept;
    void publish(led_rgb* frame) noexcept;
    static void workerEntry(void* context, void*, void*) noexcept;
    void run() noexcept;
    size_t applyBudget(led_rgb* frame) noexcept;
    void rememberLit(const led_rgb* frame) noexcept;

    const device* const strip_;
    k_thread thread_{};
    k_sem wake_{};
    k_spinlock lock_{};
    const sWireOutput* wire_ = nullptr;
    nsGraphics::cFrameQueue<3> queue_;
    int writing_ = -1;
    bool litWire_[3]{};
    bool wireFault_ = false;
    sTransfers transfers_;
    led_rgb* frames_[2]{};
    led_rgb* sending_ = nullptr;
    led_rgb* pending_ = nullptr;
    uint8_t* lit_ = nullptr;
    size_t count_ = 0;
    size_t maxLit_ = 0;
    uint32_t currentPerPixelMa_ = milliampsPerPixel;
    ecOutputState state_ = ecOutputState::failed;
    bool overBudget_ = false;
    atomic_t overBudgetEvent_{};
    atomic_t transferError_{};
};

} // namespace nsNeoPixel

template <>
struct sLunaNamespaceObjectTraits<nsNeoPixel::cNeoPixelStrip> {
    static constexpr bool supported = true;
    static const sLunaNamespaceObjectTypeInfo& typeInfo() noexcept
    {
        static const sLunaNamespaceObjectTypeInfo info{"neopixel-strip", nullptr};
        return info;
    }
};

} // namespace nsLunaPLC
