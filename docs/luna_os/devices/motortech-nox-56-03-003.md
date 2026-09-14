# MOTORTECH 56.03.003 NOx sensor

## Scope and sources

This document describes the bounded L260009 integration of the MOTORTECH
56.03.003 sensor. It is intentionally not a generic SAE J1939 stack. Protocol
facts were taken from the manufacturer manual and the separate service CAN
document stored outside the repository under `../dokumente/`. The restricted
service document must not be copied into this repository.

The implementation consumes the sensor's cyclic DATA1 telegram and emits only
the manufacturer's cyclic dew-point status telegram. It does not implement
address claiming, transport protocol, arbitrary PGNs or dynamic discovery.

## Physical instances

The application owns eight sensor objects and four CAN endpoints in fixed
storage for its complete lifetime:

| Ports | Zephyr controller | MCU TX / RX | even port | odd port |
|---|---|---|---|---|
| 2 / 3 | `flexcan_0` | PTA27 / PTA28 | source 0x52 | source 0x51 |
| 4 / 5 | `flexcan_3` | PTE9 / PTD15 | source 0x52 | source 0x51 |
| 6 / 7 | `flexcan_2` | PTC17 / PTC16 | source 0x52 | source 0x51 |
| 8 / 9 | `flexcan_1` | PTB22 / PTB23 | source 0x52 | source 0x51 |

The cable connects the sensor code input to connector pin 2. On every pair the
even port leaves this input open and the odd port grounds it. Each CAN
controller runs classic extended-ID CAN at 250 kbit/s. Field termination is a
hardware/installation responsibility; board terminators are fitted only when
required for an otherwise open partner port.

## Ownership and timing

`cMotortechNoxCanBus` owns no Zephyr device and no sensor. `setup()` borrows
both sensor objects and the Zephyr CAN device for system lifetime. The CAN ISR
copies received frames into a fixed 16-frame message queue and never parses or
waits. The 100 Hz Main Processing phase consumes at most eight queued frames
per bus and submits dew-point output with `K_NO_WAIT`. Queue exhaustion and TX
failure increment diagnostics; neither may delay the SPS scheduler.

All four buses emit staggered neutral dewpoint probes even without observed or
powered sensors. One pending TX slot per bus and a worker-based controller
stop/start policy bound queued work. See the canonical
[CAN recovery guidelines](can-recovery.md) for cadence, ownership and limits.
After 500 ms without any frame from a powered sensor, its state
returns to `not_present`. A returning sensor is accepted automatically.

## Values and conservative state model

The transport-independent DATA1 evaluator checks the documented supply,
heater, NOx and O2 validity fields and FMI values before scaling data. A sample
is published only when the complete set is valid and the scaled values remain
physically plausible. Otherwise `values_valid` is false and the public values
are NOx `0 ppm` and O2 `-20 %`; consumers must always inspect the validity bit.
Negative valid O2 values within the documented conversion range are retained.
The DATA1 value `11` means unavailable/initial value. It invalidates the sample
but is not reported as `malfunction` unless an independent status or FMI field
also reports a fault. The physical target test corrected the original CODE-pin
interpretation: source `0x52` belongs to the even port and source `0x51` to the
odd port of every shared bus pair.

The public states are limited to facts supported by the received telegram and
application policy: `not_present`, `pre_heat`, `wait_for_drw`, `heating`,
`operating` and `malfunction`. Multiple manufacturer faults sharing the same
observable indication remain the general `malfunction` state.

The target-local status table also exposes the four raw DATA1 validity states
as `P/H/N/O` (power, heater temperature, NOx and oxygen) and the accepted DATA1
count for each sensor. `V`, `W`, `F` and `-` mean valid, waiting/not available,
explicit fault and no DATA1 received respectively. These compact diagnostics
make source-address assignment and cyclic reception observable without
claiming a more specific sensor fault than the telegram provides.

## Dew-point and warm-up policy

The sensor object distinguishes requested, locally permitted and actually sent
dew-point release. The application permits release only with a fresh associated
thermocouple value above the target-local
`LUNA_NOX_DEWPOINT_RELEASE_TEMPERATURE_C` threshold (currently 140 degC). The
manufacturer's pair telegram has
separate fields for the two source variants, so one sensor on a shared bus can
be released without releasing its partner.

Exactly one application-owned heat-up token exists across all eight ports. A
sensor must own it while released but not yet operating. The token is released
after a complete valid DATA1 sample establishes `operating`. If a released
sensor later leaves that state, it must acquire the token again or its release
is withdrawn. Communication loss withdraws a normal release but not an explicit
laboratory override; lost temperature permission, cancellation or malfunction
withdraw release.

The current 12-minute warm-up deadline is deliberately conservative provisional
laboratory policy. It is not a manufacturer-derived production value and must
be replaced by the measured warm-up duration plus the agreed safety margin.
The application powers CAN pairs 2/3, 4/5, 6/7 and 8/9 in order: both partners
are requested ON in one Processing call, with an initial 10-second wait and
10 seconds between pairs. Per-port manual OFF remains authoritative. This
pre-heat power sequence does not grant two simultaneous DRWReady releases.
The application sets request intent once, after this pair-based power
startup and final 10-second stabilization interval (nominally 50 seconds after
sequence start). A later manual cancellation
remains effective because the request is not asserted again every cycle.

### All-bus discovery and controller recovery

The implementation uses the existing manufacturer telegram without inventing
heat permission. The Zephyr driver still has no one-shot mode. Pending TX and
ACK-error observations therefore remain necessary, and a silent, stalled bus
is stopped/restarted through the driver as specified in
[CAN recovery guidelines](can-recovery.md). Current source implementation and
host verification do not replace the required MCU qualification.

### Optional L260009 laboratory dewpoint override

Every port from 2 through 9 has one independent runtime-only dewpoint override.
The monitor exposes explicit enable and disable setters rather than a toggle.
All overrides start disabled after every boot, so normal operation always waits
for the fresh thermocouple value to exceed the centrally configured threshold.

Enabling the override simulates a satisfied local dewpoint condition, arms the
sensor's release request and causes the cyclic pair telegram to carry DRWReady.
This explicit laboratory command may initiate transmission before incoming CAN
traffic from that sensor has been observed; TX errors then remain visible in the
normal CAN diagnostics. The port must still be powered and the sensor must own
the one global heat-up token, so overrides cannot start multiple high-current
heat-up phases simultaneously. Disabling the override retains the request intent;
a sensor below the real threshold therefore returns to `wait_for_drw`, and an
already transmitted release is withdrawn by the normal coordinator.
