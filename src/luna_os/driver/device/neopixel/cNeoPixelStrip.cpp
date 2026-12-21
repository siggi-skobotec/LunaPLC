// SPDX-License-Identifier: Apache-2.0

#include <algorithm>

#include "cNeoPixelStrip.hpp"
#include "luna_os/cLuna.hpp"

namespace nsLunaPLC::nsNeoPixel {
namespace {
bool isLit(const led_rgb& pixel) noexcept
{
    return pixel.r != 0 || pixel.g != 0 || pixel.b != 0;
}
}

bool cNeoPixelStrip::book(uint32_t maxCurrentMa, led_rgb* first, led_rgb* second, uint8_t* lit,
                          size_t count, k_thread_stack_t* stack, size_t stackSize, int priority,
                          uint32_t currentPerPixelMa) noexcept
{
    if (count_ != 0 || !currentPerPixelMa || !strip_ || !device_is_ready(strip_) ||
        led_strip_length(strip_) != count) {
        return false;
    }
    count_ = count;
    currentPerPixelMa_ = currentPerPixelMa;
    maxLit_ = maxCurrentMa / currentPerPixelMa_;
    frames_[0] = first;
    frames_[1] = second;
    lit_ = lit;
    std::fill_n(lit_, (count_ + 7) / 8, 0);
    k_sem_init(&wake_, 0, 1);
    blackout();
    k_thread_create(&thread_, stack, stackSize, workerEntry, this, nullptr, nullptr,
                    priority, 0, K_NO_WAIT);
    return true;
}

led_rgb* cNeoPixelStrip::reserveFrame() noexcept
{
    const auto key = k_spin_lock(&lock_);
    auto* frame = sending_ == frames_[0] ? frames_[1] : frames_[0];
    if (pending_) {
        frame = pending_;
        pending_ = nullptr;
    }
    k_spin_unlock(&lock_, key);
    return frame;
}

void cNeoPixelStrip::publish(led_rgb* frame) noexcept
{
    const auto key = k_spin_lock(&lock_);
    pending_ = frame;
    k_spin_unlock(&lock_, key);
    k_sem_give(&wake_);
}

bool cNeoPixelStrip::submit(const sNeoPixel* head) noexcept
{
    if (!count_) {
        return false;
    }
    const auto key = k_spin_lock(&lock_);
    const bool reserved = wireFault_ || writing_ >= 0 || queue_.busy();
    k_spin_unlock(&lock_, key);
    if (reserved) return false;
    auto* pixel = head;
    for (size_t i = 0; i < count_; ++i) {
        if (!pixel) {
            return false;
        }
        pixel = pixel->next;
    }
    if (pixel) {
        return false;
    }

    auto* frame = reserveFrame();
    pixel = head;
    for (size_t i = 0; i < count_; ++i, pixel = pixel->next) {
        frame[i] = {};
        frame[i].r = pixel->r;
        frame[i].g = pixel->g;
        frame[i].b = pixel->b;
    }
    publish(frame);
    return true;
}

bool cNeoPixelStrip::configureWire(const sWireOutput& output) noexcept
{
    if (!count_ || maxLit_ < count_ || wire_ || !spi_is_ready_dt(&output.spi) ||
        !output.bytes || !output.buffers[0] || !output.buffers[1] || !output.buffers[2])
        return false;
    const auto key = k_spin_lock(&lock_);
    wire_ = &output;
    k_spin_unlock(&lock_, key);
    return true;
}

int cNeoPixelStrip::beginWire() noexcept
{
    const auto key = k_spin_lock(&lock_);
    int slot = -1;
    if (wire_ && !wireFault_ && writing_ < 0 && !sending_ && !pending_) {
        slot = writing_ = queue_.begin();
    }
    k_spin_unlock(&lock_, key);
    return slot;
}

void cNeoPixelStrip::cancelWire() noexcept
{
    const auto key = k_spin_lock(&lock_);
    queue_.cancel();
    writing_ = -1;
    k_spin_unlock(&lock_, key);
}

bool cNeoPixelStrip::publishWire(bool lit) noexcept
{
    const auto key = k_spin_lock(&lock_);
    const bool valid = writing_ >= 0 && !wireFault_ && !pending_ && !sending_;
    if (valid) {
        litWire_[writing_] = lit;
        if (queue_.transmitting()) ++transfers_.late;
        if (queue_.ready()) ++transfers_.replaced;
        queue_.publish();
    } else {
        queue_.cancel();
    }
    writing_ = -1;
    k_spin_unlock(&lock_, key);
    if (valid) k_sem_give(&wake_);
    return valid;
}

sTransfers cNeoPixelStrip::transfers() noexcept
{
    const auto key = k_spin_lock(&lock_);
    const auto result = transfers_;
    k_spin_unlock(&lock_, key);
    return result;
}

void cNeoPixelStrip::blackout() noexcept
{
    if (count_) {
        cancelWire();
        const auto key = k_spin_lock(&lock_);
        queue_.discardReady();
        const bool fault = wireFault_;
        k_spin_unlock(&lock_, key);
        if (fault) return;
        auto* frame = reserveFrame();
        std::fill_n(frame, count_, led_rgb{});
        publish(frame);
    }
}

ecOutputState cNeoPixelStrip::outputState() noexcept
{
    const auto key = k_spin_lock(&lock_);
    const auto state = wireFault_ ? ecOutputState::failed :
        (sending_ || pending_ || queue_.busy() ? ecOutputState::pending : state_);
    k_spin_unlock(&lock_, key);
    return state;
}

void cNeoPixelStrip::reportErrors(cLuna& luna) noexcept
{
    if (atomic_set(&overBudgetEvent_, 0)) {
        luna.handleSystemMessage(ecSystemMessageCode::neopixel_current_budget_error,
                                 "NeoPixel current budget exceeded", maxLit_, currentPerPixelMa_);
    }
    if (const auto error = atomic_set(&transferError_, 0)) {
        luna.handleSystemMessage(ecSystemMessageCode::neopixel_transfer_error,
                                 "NeoPixel strip transfer failed", error, 0);
    }
}

void cNeoPixelStrip::workerEntry(void* context, void*, void*) noexcept
{
    static_cast<cNeoPixelStrip*>(context)->run();
}

size_t cNeoPixelStrip::applyBudget(led_rgb* frame) noexcept
{
    size_t litCount = 0;
    for (size_t i = 0; i < count_; ++i) {
        if (isLit(frame[i]) && (lit_[i / 8] & BIT(i % 8))) {
            ++litCount;
        }
    }

    bool rejected = false;
    for (size_t i = 0; i < count_; ++i) {
        if (!isLit(frame[i]) || (lit_[i / 8] & BIT(i % 8))) {
            continue;
        }
        if (litCount < maxLit_) {
            ++litCount;
        } else {
            frame[i] = {};
            rejected = true;
        }
    }
    if (rejected && !overBudget_) {
        atomic_set(&overBudgetEvent_, 1);
    }
    overBudget_ = rejected;
    return litCount;
}

void cNeoPixelStrip::rememberLit(const led_rgb* frame) noexcept
{
    std::fill_n(lit_, (count_ + 7) / 8, 0);
    for (size_t i = 0; i < count_; ++i) {
        if (isLit(frame[i])) {
            lit_[i / 8] |= BIT(i % 8);
        }
    }
}

void cNeoPixelStrip::run() noexcept
{
    // The first successful transfer, and the first after a failed transfer,
    // must clear the physical chain before new activations can be admitted.
    bool synchronized = false;
    int previousError = 0;
    for (;;) {
        k_sem_take(&wake_, K_FOREVER);
        auto key = k_spin_lock(&lock_);
        auto* frame = pending_;
        pending_ = nullptr;
        sending_ = frame;
        const int slot = frame ? -1 : queue_.take();
        k_spin_unlock(&lock_, key);
        if (slot >= 0) {
            // The producer runs independently. This worker alone waits for
            // both LPSPI DMA channels and holds the slot through the latch.
            spi_buf buf{wire_->buffers[slot], wire_->bytes};
            const spi_buf_set tx{&buf, 1};
            const uint32_t start = wire_->measure ? k_cycle_get_32() : 0;
            const int error = spi_write_dt(&wire_->spi, &tx);
            const uint32_t elapsed = wire_->measure ? k_cycle_get_32() - start : 0;
            k_usleep(wire_->resetUs);
            key = k_spin_lock(&lock_);
            if (error) {
                // A timeout does not guarantee DMA stopped. Quarantine the
                // front slot and bus until reset, including test handoff.
                wireFault_ = true;
                queue_.discardReady();
                atomic_set(&transferError_, error);
                k_spin_unlock(&lock_, key);
                return;
            }
            state_ = litWire_[slot] ? ecOutputState::lit : ecOutputState::dark;
            ++transfers_.completed;
            transfers_.cycles += elapsed;
            transfers_.last = elapsed;
            transfers_.maximum = std::max(transfers_.maximum, elapsed);
            queue_.complete();
            k_spin_unlock(&lock_, key);
            continue;
        }
        if (!frame) {
            continue;
        }

        if (!synchronized) {
            std::fill_n(frame, count_, led_rgb{});
        }
        const size_t litCount = applyBudget(frame);
        // Zephyr permits the backend to overwrite the input frame.
        rememberLit(frame);
        const int error = led_strip_update_rgb(strip_, frame, count_);
        if (error && error != previousError) {
            atomic_set(&transferError_, error);
        }
        previousError = error;
        synchronized = error == 0;

        key = k_spin_lock(&lock_);
        sending_ = nullptr;
        state_ = error ? ecOutputState::failed : (litCount ? ecOutputState::lit : ecOutputState::dark);
        k_spin_unlock(&lock_, key);
    }
}

} // namespace nsLunaPLC::nsNeoPixel
