# NeoPixel strip

The application registers a Zephyr strip device with the Luna Device Registry
and books it once during setup. Booking fixes the chain length and maximum LED
current in milliamps. For linked-list submission the application supplies two static RGB frames, the
driver's active-pixel bitmap and a dedicated output thread stack. Its logical
pixel objects live in User-Memory and form a singly linked list in wire order.
Each node contains the requested red, green and blue values and its successor.
Letter and word mappings belong to the application.

The Luna owner thread snapshots the list into a contiguous frame. The output
thread takes the latest pending frame and calls Zephyr's strip API. The frame
in flight stays exclusively owned by the output thread through the entire
transfer. A newer frame may replace a waiting frame. No allocation or SPI wait
takes place in the Luna recall.

Any nonzero RGB request is charged the per-pixel current configured at booking.
The default is 50 mA. The driver admits at most the configured budget divided
by that charge, rounded down. Pixels already on keep their places while
requested on. Turning a pixel off frees capacity. New activations are admitted
in wire order. Remaining requests are rendered black and cause Luna system
error `0x00007013` on entry into each over-budget episode. Its arguments give
the maximum number of lit pixels and the milliamps charged per pixel. The
calculation covers requested LED light output. Size the physical supply with
additional allowance for idle and other loads.

Booking queues a black frame. If a linked-list transfer fails, Luna reports
`0x00007023` with the backend error and the next output attempt clears the
chain before activations resume. The application can request another blackout
and check `outputState()` for a completed dark frame.

## Pre-encoded frames

The optional `configureWire` path uses three caller-owned wire buffers and
the same exclusive worker. It requires a budget for the full chain. Only
`beginWire` grants write access. Complete all rows before `publishWire`,
or call `cancelWire` to discard partial work. The worker takes the newest
complete slot and holds it through Zephyr SPI DMA and latch delay. Pending
and transmitting frames keep the output state pending. In a wire transfer
error the worker quarantines the front buffer and bus until reset because
a DMA timeout may leave a channel active. The error is reported to Luna.
See the [graphics engine and measurements](../../graphics/word-clock.md).

## Lüttgens Geschenk

The firmware targets 15 by 15 fields with two pixels each. The physical chain
runs down odd columns and up even columns, counting columns from one. The two
pixel roles swap in even columns. The matrix backend computes the serpentine wire
indices at setup. Word selection, scene and animation state share a 32 KiB
single-core User-Memory arena. The layout JSON is the source for firmware
tables and the web view.

Clock states floor local time to the last five-minute boundary. The first
source clock state corresponds to 01:00 and the first action index to 00:00.
Timed action windows start at their scheduled minute and remain active for
the configured duration. Sommerregen uses sunlit and shaded greens for clock words and retains amber actions.
Feuer uses a row-dependent iron glow for both clock and action words. Its
ambient flame stays in the bottom three rows, with occasional rising sparks.
The regular rotation continues with Blockfall and Digital Rain. Both use
the clock palette after the transition. Digital Rain uses a green pulse
for the middle word and releases each stream after its tail leaves the matrix.
Actions take precedence on shared letters. Within one layer the last word
in layout order owns the letter. Setup and logo modes are available to the
display controller. Their triggers are pending, and clock mode is the default.
When time has yet to initialize, the clock view is dark.

A Texture samples the base color. A Shader filters that color individually
for each LED. The logo mode combines the rainbow Texture and the fire Shader.
Animation time follows monotonic milliseconds. The app targets a 20 ms frame
interval. The monitor polls stable display colors at most once per second
through the project service. Each clock field shows its stable upper color. The view displays 15 empty character
cells in row 8. The cells can still have a background when the logo is active.

## Commissioning simulation

On the Lüttgens Geschenk monitor tab, start the simulation with a local time
in HH:MM. Change that time with the same control and end it explicitly with
the stop button. The MCU advances the simulated time from monotonic uptime,
including wrap at midnight. The simulation is volatile and resets on MCU reset.
The system clock keeps advancing during simulation. Luna suspends RTC
synchronization and rejects RTC writes until simulation ends. The debug LED
blinks at 3 Hz while simulation is active.

In both clock and simulation modes the middle-row word pulses with the Breath
texture. Sommerregen uses yellow for both LEDs while its clock words stay
green. Digital Rain uses bright green on both LEDs. The other themes use the upper and lower word colors, with the same
iron glow on both LEDs for fire. The overlay is absent for the
entire transition, including fades and the last frame of block cleanup.
The first visible frame after a transition starts at zero brightness. The
first peak follows about 1.67 seconds later. Subsequent 0.3 Hz cycles range
from 15 to 100 percent in the central three fields and 0 to 60 percent at
each end. Switching between simulation and clock modes preserves the pulse
when the word stays visible. The monitor mirrors the stable upper color and
omits the word while the transition owns all 30 middle-row LEDs.

### Transition preview

Changing the transition selection or pressing **Übergang vorziehen** stops
the LED test and schedules one simulated transition. The MCU starts at
second 55 of the last minute in a five-minute block. It uses the current
simulated block if one is active. The clock continues in simulation after
the effect finishes. **Zum Regelbetrieb** cancels either commissioning
mode and restores normal clock operation, including RTC synchronization.

`POST /api/v1/word-clock/control` takes the current `target_session`,
`generation` and a `mode` of `clock`, `summer-rain`, `fade`, `fire`, `blocks` or `digital-rain`. Process
`0x81` sub-ID 7 carries the target and host sessions followed by the mode
index (little-endian `<IIB`, indices 0 to 5 in the order above). Sub-ID 8
reports three bytes with the one-shot selection, phase (0 idle, 1 countdown,
2 transition, 3 ambient) and simulated second (255 when off). At the next
automatic boundary the selection and phase return to zero. A missing or
stale status yields `data.preview = null` and disables the new controls.

## Commissioning LED test

Start and stop the LED test from its own panel on the Lüttgens Geschenk monitor
tab. The LED test and the time simulation are mutually exclusive. The monitor
reports the test phase. The matrix view itself keeps reporting only steady
colors and shows dark cells during the test.

Both builds wait for the initial black transfer to complete. The default
build then enters clock mode. With `-DWORD_CLOCK_COMMISSIONING_START=ON`,
the rasterizer sends black frames for 500 ms (phase 6). Starting at the
upper left it adds one yellow pixel every 100 ms for 30 pixels (phase 7).
A three-row yellow band rolls down and off the matrix (phase 8). Yellow
peaks at RGB (32, 32, 0). At 20.5 seconds the clock resumes (phase 0).
Mode changes are blocked throughout startup. Elapsed time starts with the
first rendering window after the initial black transfer. Software cannot
limit supply inrush before the first valid LED frame.

The manual test starts directly in phase 5 in both builds. A diagonal
rainbow with a fire shader ramps to the configured graphics brightness
(default 64/255) over two seconds. All animations use the same scanline
renderer and pre-encoded DMA buffers. The monitor retains phase labels
1 through 4 for older firmware. See the [startup timing and test results](../../graphics/word-clock.md).

LPSPI0 uses Zephyr's WS2812 SPI backend with NXP eDMA. The Lüttgens Geschenk LED
budget is 9 A with 20 mA accounted per active LED, allowing 450 active pixels.
Both timing profiles transmit GRB using a 90 MHz LPSPI source.

| CMake `LUNA_NEOPIXEL_PROFILE` | Actual SPI clock | Zero / one symbols | Latch delay |
| --- | ---: | --- | ---: |
| `ws2812b-v6` (default) | 3.103 MHz | `1000` / `1100` | 300 µs |
| `ws2812b-legacy` | 2.368 MHz | `100` / `110` | 80 µs |

Set the legacy profile at build time with `-DLUNA_NEOPIXEL_PROFILE=ws2812b-legacy`
in the CMake arguments to `west build`. The board defaults to the V6 profile.
An extra Devicetree overlay can supply the frequency, bit symbols and latch
delay of another generation. Confirm the electrical input level for the actual
strip, especially when using the legacy profile. The exact mounted variant,
waveform and full-matrix frame rate remain to be verified on hardware.
