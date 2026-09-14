# BTT6030-2ERA driver and L260009_V10 integration

Status: implemented device-driver contract and canonical monitor-integration
design

## Scope

`cBtt6030` represents exactly one Infineon BTT6030-2ERA with two independently
commanded high-side outputs. The reusable driver is under
`src/luna_os/driver/device/btt6030`; the L260009_V10 Devicetree and App select
the concrete resources.

The application owns its instances in a fixed `std::array`. Constructors do not
touch hardware and there is no heap allocation. `setup()` copies non-owning
Zephyr `gpio_dt_spec` and `adc_dt_spec` values whose underlying devices remain
Zephyr-owned for the complete firmware lifetime.

For laboratory characterization the setup also supports an explicit external
observation mode. In that mode no ADC channel is configured or sampled, and the
separately described MCU IS pad is configured with `GPIO_DISCONNECTED`. On the
MCXE31B SIUL2 driver this clears the pad function, digital input buffer, output
buffer and internal pulls. DEN is controlled by an independent setup option:
it can remain active for external IS observation, or it can be disabled as an
undriven GPIO input with an internal pulldown. These modes only remove
intentional MCU input loading; they are not electrical overvoltage protection
and do not make the prototype safe against the BTT's specified fault-current
output.

## L260009_V10 assembly decision

U29, which would provide ports 0 and 1, is deliberately not fitted. Its DEN and
DSEL nets terminate at PTA24/PTA25, which the MCXE31B exposes as input-only
GPI24/GPI25. The firmware therefore contains no U29 instance and does not claim
diagnostic control for those ports.

The four remaining devices provide eight usable channels. The current
laboratory bring-up uses all eight ports, including port 9 as the replacement
test path for the suspect port-7 UART.

| Device | Ports | IN0 | IN1 | DEN | DSEL | IS |
|---|---:|---|---|---|---|---|
| U33 | 2/3 | PTA30 / GPIO30 | PTB4 / GPIO36 | PTD6 / GPIO102 | PTD5 / GPIO101 | PTA13 / ADC1_IN1 |
| U37 | 4/5 | PTC15 / GPIO79 | PTB28 / GPIO60 | PTB29 / GPIO61 | PTC18 / GPIO82 | PTE0 / ADC1_IN2 |
| U41 | 6/7 | PTC12 / GPIO76 | PTC30 / GPIO94 | PTA6 / GPIO6 | PTC31 / GPIO95 | PTE1 / ADC1_IN3 |
| U45 | 8/9 | PTA17 / GPIO17 | PTD20 / GPIO116 | PTB15 / GPIO47 | PTB14 / GPIO46 | PTB16 / ADC1_IN36 |

This table follows the physical nets and the E31B MCUXpresso `.mex` file. It
also resolves three misleading schematic annotations: U37 IN0 is PTC15 rather
than PTE15, U41 IS is PTE1/ADC1_IN3, and U45 IS is PTB16/ADC1_IN36.

## IS hardware and electrical limits

Every assembled IS path has a 1.5 kOhm resistor from IS to ground and a 1.5
kOhm series resistor between IS and the MCU ADC. There is no external clamp and
no filter capacitor. Because the ADC input is high impedance, the two resistors
do not form a DC divider during normal measurement.

With nominal `kILIS=2240`, the configured conversion is:

```text
Iload[mA] = VIS[mV] * 2240 / 1500
```

The 2.048 V analog range therefore represents about 3.06 A nominally. The
MCXE31B SAR performs its conversion internally at up to 14-bit resolution but,
as specified by its reference manual, publishes the result over a 15-bit code
range. ADC1 and the engineering-unit conversion therefore both use
`zephyr,resolution = <15>`, giving a nominal 0.0625 mV result-code step. A
measured NOx heater peak of at most 1.5 A produces about 1.0 V and fits with
comfortable range. A saturated value is never converted to current because it
can represent either IIS(FAULT) or an ordinary load above the measurable range.

This 15-bit result width is important even though it differs from the internal
SAR resolution wording. The previous 12-bit Devicetree value caused the
unmodified 15-bit result code to be divided by 4095 instead of 32767, producing
an approximately eightfold voltage/current error. The corrected result width
has also been verified against the L260009_V10 ADC test-point voltage.

The target enables the SAR ADC's 16-conversion hardware average for every IS
channel. This rejects fast conversion noise before the four-channel result
buffer is published. The existing roughly one-second, 50-sample software
average is retained for the operator display. Neither filter invents accuracy:
the BTT datasheet's low-current `kILIS` tolerance remains large, particularly
below its 50 mA characterization point. A 20 mA indication is therefore useful
as a trend/presence estimate, not as a calibrated measurement.

The board-specific low/no-load boundary is 10 mA. This is above the observed
approximately +/-5 mV zero-current input noise (positive excursions correspond
to about 7.5 mA nominally), while an observed 10--20 mV loaded signal remains
reportable. Values below the boundary keep the conservative `low_or_no_load`
status and are not admitted into a normal-current average.

This revision is not electrically protected against every BTT fault case:
`IIS(FAULT)` is specified far above the current needed to overdrive this ADC
network. Operation of the present hardware therefore depends on the accepted
prototype constraint that such faults do not occur during the characterization
test. A later board revision must redesign and clamp the complete IS network.

The board also lacks the external ROL/output pull network required for
OFF-state open-load diagnosis. The driver must not advertise that diagnosis.

## Conservative diagnosis mapping

The public status intentionally describes only what this hardware can observe.

| Datasheet state | Observable IS behavior | Distinguishable here | Published status |
|---|---|---:|---|
| Diagnostics disabled | High impedance | Yes | `diagnostic_disabled` |
| OFF normal, short to GND, overtemperature | High impedance / near zero | No | `inactive_no_sense` |
| OFF short to VS or inverse current | May produce IIS(FAULT) | Not from other saturated causes | `overrange_or_fault` |
| OFF open load | Requires external ROL network | No | `inactive_no_sense` |
| ON normal operation | Proportional IIS below range limit | Yes, approximately | `normal_current` |
| ON underload, open load, inverse/reduced current | Low or zero IS | Causes not separable | `low_or_no_load` |
| ON short to GND, current limitation, overtemperature | IIS(FAULT) | Causes not separable | `overrange_or_fault` |
| ADC/controller failure | No trustworthy sample | Yes | `adc_error` |

`setChannel()` is the only normal path that changes IN0/IN1. The driver never
toggles IN automatically to reset a latched overtemperature/overload condition.
Any deliberate retry belongs to an explicit application policy.

## Setup and fail-safe invariants

`sBtt6030Setup` groups all GPIO/ADC specifications and fixed conversion values.
`setup()` checks every referenced device before use. It configures both IN pins
and DEN inactive, configures DSEL for channel A, sets up the ADC logical channel,
and activates DEN only after every preceding operation succeeded.

When external observation is selected, setup validates and disconnects the
separate `sense_input` GPIO pad instead of validating/configuring `sense_adc`.
The measurement coordinator deliberately rejects instances in that mode, so a
configuration error cannot silently re-enable cyclic ADC reads. If diagnostics
are disabled, setup never drives DEN high and publishes
`diagnostic_disabled` for both channels.

If setup fails, both IN pins and DEN receive best-effort inactive writes. The
application treats any required-instance setup failure as central FATAL and
also requests `disableAll()` on every array element.

## Coordinated 100 Hz measurement

One `cBtt6030MeasurementCoordinator` borrows the complete contiguous instance
array. It owns one fixed raw buffer and issues one synchronous, 16-conversion
hardware-averaged ADC1 sequence covering four logical channels. The NXP SAR
driver returns results in ascending logical-channel order; coordinator setup
verifies a common ADC controller, unique channels and that same ordering.

The Luna Main cycle is:

```text
Input N:   synchronously read IS for A on all four devices; select B
Output N:  interpret the completed A raw buffer and update snapshots
Input N+1: synchronously read IS for B on all four devices; select A
Output N+1: interpret the completed B raw buffer and update snapshots
```

The first Input call is intentionally skipped after setup, guaranteeing one
complete 10 ms settling interval. Subsequent DSEL changes also settle for about
10 ms. This is much longer than the datasheet's maximum 20 us channel-selection
settling and 150 us diagnostic/current-sense settling.

Synchronous completion is intentional: the Output phase can never read the raw
buffer while ADC1 is writing it. The conversion has a board Kconfig polling
timeout of 100 us, safely below the 1 ms scheduler tick; a failed ADC becomes a
rejected diagnostic sample instead of an unbounded wait.

Each output is sampled at about 50 Hz. Fifty scheduled observations form an
approximately one-second average. A window is published as valid only if all 50
samples were proportional current values. Saturated, disabled and ADC-error
samples are counted as rejected and cannot silently enter a normal average.

## Public API

- `setup(const sBtt6030Setup&)`: setup-only hardware validation/configuration;
- `setChannel(channel, state)`: explicit independent IN0/IN1 request;
- `disableAll()`: best-effort fail-safe request for both outputs;
- `snapshot(channel)`: last raw value, conservative status, approximate current
  and the most recent complete average window;
- `cBtt6030MeasurementCoordinator::inputPhase()/outputPhase()`: the one shared
  cyclic acquisition path.

The BTT diagnostic settling time is unrelated to NOx heater warm-up. Heater
sequencing must be application policy based on measured cold-start current and
the board power budget; it does not belong in this generic device driver.

## L260009 monitor operation and application policy

The E31B application exposes ports 2 through 9 through its registered L260009
Monitor service on the canonical LPUART0 diagnostic channel. The monitor
manager is the sole RX consumer. The former ASCII parser, port menu, periodic
formatted tables and other console presentation are removed rather than run in
parallel with the binary monitor protocol.

The monitor service owns only its Process-local Sub IDs, payload validation,
fixed command mailbox and binary snapshot publication. It does not call
`cBtt6030::setChannel()` directly. The application consumes accepted commands
in its normal Processing phase and combines them with the local switch context,
startup state, Manual-OFF latches, dewpoint conditions, heat-up token and other
machine policy. Only that application policy invokes the BTT and NOx device
APIs. The CAN/device rules are documented separately in
[`motortech-nox-56-03-003.md`](motortech-nox-56-03-003.md).

In the opposite direction, the application combines consistent BTT,
thermocouple, NOx and application-policy state into bounded snapshots. The
service publishes those snapshots proactively while its Process/View is active
or later after an explicit request. Presentation of unavailable values, tables
and units belongs to the bridge/frontend rather than the MCU.

### Automatic sequence and manual arbitration

All BTT outputs begin inactive. An App-owned allocation-free state machine
waits 10 seconds, then makes one automatic ON attempt for each port of CAN
pair 2/3 in the same Processing call. Pairs 4/5, 6/7 and 8/9 follow at
10-second intervals (nominally 20, 30 and 40 seconds after sequence start).
The two GPIO writes are sequential, not electrically simultaneous; no sleep
or extra scheduler cycle separates them. After a final
10-second stabilization interval, startup is complete. Every transition is
deadline-driven from Luna uptime;
ADC acquisition, thermocouple parsing, DeSAB, monitor-command consumption and
LED handling keep running during every delay.

This pair-based power/pre-heat startup follows the laboratory observation that
pre-heat load is stable and a shared CAN bus may communicate poorly while only
one partner is powered. It is not a guarantee of correct termination or bus
recovery. The subsequent high-current DRWReady warm-up still uses exactly one
global heat-up token. Delayed Processing never catches up several pairs at
once: each following deadline starts from the actual preceding attempt.

Each automatic step is consumed exactly once. If the target port is already
enabled, no redundant GPIO transition occurs. A local switch or accepted
monitor deactivation request establishes an App-owned OFF latch, so the later
automatic step records a skip instead of undoing operator intent. An accepted
activation request may clear this latch only through the same App-owned
arbitration. This is intentionally a small deterministic application rule
rather than a general command scheduler or monitor-service policy.
The latch and already-enabled checks apply independently to both partners;
manual OFF intentionally takes precedence over powering a complete pair.
An unsuccessful GPIO request is not retried automatically and does not prevent
the other partner's attempt; actual power/bus health must be checked separately.

POWER and STATUS start active and toggle together every 250 ms (2 Hz). POWER
continues indefinitely; STATUS becomes continuously active when startup is
complete. Every successful disabled-to-enabled transition queues one INFO
indication of three short 100 ms flashes. LED state changes use the same
non-blocking 100 Hz state processing and contain no sleeps.
