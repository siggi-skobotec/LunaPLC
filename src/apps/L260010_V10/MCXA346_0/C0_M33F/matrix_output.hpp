// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "matrix.hpp"
#include "luna_os/driver/device/neopixel/cNeoPixelStrip.hpp"
#include <zephyr/dt-bindings/led/led.h>

namespace nsWordClock {
#define WORD_STRIP DT_NODELABEL(neopixel_strip)
static_assert(DT_PROP_LEN(WORD_STRIP,color_mapping) == 3 &&
              DT_PROP_BY_IDX(WORD_STRIP,color_mapping,0) == LED_COLOR_ID_GREEN &&
              DT_PROP_BY_IDX(WORD_STRIP,color_mapping,1) == LED_COLOR_ID_RED &&
              DT_PROP_BY_IDX(WORD_STRIP,color_mapping,2) == LED_COLOR_ID_BLUE);
using Matrix = cMatrix<DT_PROP(WORD_STRIP,bits_per_symbol),
                       DT_PROP(WORD_STRIP,spi_zero_frame),DT_PROP(WORD_STRIP,spi_one_frame)>;
class cMatrixOutput {
public:
    bool setup(nsLunaPLC::nsNeoPixel::cNeoPixelStrip& strip) noexcept
    {
        strip_ = &strip;
        matrix_.setup();
        return strip.configureWire(wire_);
    }
    bool begin() noexcept
    {
        lit_ = false;
        slot_ = strip_->beginWire();
        return slot_ >= 0;
    }
    void cancel() noexcept { strip_->cancelWire(); }
    void row(const Scene& scene, size_t y, float level) noexcept
    {
        matrix_.row(scene,y,level,frames_[slot_],lit_);
    }
    bool publish() noexcept { return strip_->publishWire(lit_); }
private:
    nsLunaPLC::nsNeoPixel::cNeoPixelStrip* strip_ = nullptr;
    Matrix matrix_;
    alignas(4) uint8_t frames_[3][Matrix::bytes]{};
    const nsLunaPLC::nsNeoPixel::sWireOutput wire_{
        SPI_DT_SPEC_GET(WORD_STRIP,SPI_OP_MODE_MASTER | SPI_TRANSFER_MSB | SPI_WORD_SET(8)),
        {frames_[0],frames_[1],frames_[2]},Matrix::bytes,DT_PROP(WORD_STRIP,reset_delay),
        bool(WORD_CLOCK_METRICS)};
    int slot_ = -1;
    bool lit_ = false;
};
#undef WORD_STRIP
} // namespace nsWordClock
