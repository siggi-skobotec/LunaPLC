# HF system events

Status: Luna-PLC 0.1.3 implementation contract.

`LUNA_TIMER_IRQ_HZ` in the target's `mcu_parameter.h` defines serviced hardware
interrupts per second. It must be a positive integral multiple of 1000; the
counter input must be exactly divisible by it. Configuration fails otherwise.
Defaults preserve existing targets: 1000 Hz normally, 10000 Hz for E31B PIT/UART.
E31B's UART contract still requires exactly 10000 Hz. N947 initially uses
10000 Hz; 25000 Hz is a supported alternative after target timing qualification.

The timer ISR advances Luna's authoritative milliseconds every `Hz / 1000`
serviced callbacks, before publishing the corresponding scheduler wakeup.
FastRun stays at 1 kHz; Main stays at 10 ms with the unchanged 2/4/2/2 budget.
FATAL deadline accounting uses logical milliseconds, never raw HF callbacks.
Missed hardware interrupts are not reconstructed, replayed or inferred as time.

## Prepared actions

After `config_mcu()` and before scheduler start, `configureHfActions()` may copy
up to eight fixed action descriptors. The callbacks and their contexts must
outlive the runtime. Null callbacks, zero divisors and excess capacity fail
without replacing an existing valid configuration. No runtime registration is
provided. A descriptor executes every specified number of serviced HF ticks.

Callbacks are explicitly trusted ISR hardware primitives: atomic GPIO set/clear,
starting an already configured ADC conversion, or publishing fixed atomic state.
They must be bounded and nonblocking, with no allocation, parsing, value
conversion, application state machines, normal logging or virtual service calls.
An ADC trigger does not wait for conversion completion. A busy peripheral must
skip/reject the action with bounded diagnostics for processing outside the ISR.

Actions start disabled and require explicit `enableHfActions(true)`. They execute
only during MainLoop; other operating programs suppress them. The owner must
establish actual safe output levels during shutdown/emergency/SAFE. Suppression
freezes action phases and does not accumulate work. Stopping triggers alone is
not sufficient to establish safe physical outputs.

The current aggregate action budget is one quarter of a hardware period,
measured using Luna's fast runtime counter. Exceeding it disables actions and
publishes an IRQ error for central scheduler FATAL handling. This measurement
cannot preempt a stuck callback: callback boundedness is a code/qualification
requirement. Interrupt interference is conservatively included in the measured
elapsed time. The remaining ISR/driver overhead must also be qualified.

This is a serviced interrupt timebase, not a guarantee of jitter-free pulse
edges. Flash stalls and higher-priority work may delay edges. Use hardware
match/trigger/DMA mechanisms when the required waveform cannot tolerate that.

## Verification

`tests/luna_os/HfTick/cHfTickTest.cpp` checks 1/10/25-kHz division, invalid
configuration, bounded capacity and absence of catch-up after disabled actions.
Hardware qualification additionally measures IRQ rate, ISR time, Luna time,
output timing and interference, including flash operations. A passing divider
unit test is not hardware timing qualification.
