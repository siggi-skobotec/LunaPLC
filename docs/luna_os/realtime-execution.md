# LunaOS realtime execution and interrupt rules

Luna-PLC 0.1.3 adds [prepared HF system events](development/hf-system-events.md):
the hardware interrupt rate is target-configurable while the logical system tick
remains 1 kHz. ISR permissions below include bounded, preconfigured GPIO/ADC
trigger actions; ordinary processing remains outside interrupt context.

MainLoop, Shutdown and EmergencyStop are ordinary cyclic programs under these
same rules. Program changes occur only between complete Input/Processing/Output
cycles; see [Operating programs](operating-programs.md). Total shutdown duration
is not a callback execution budget and has no universal deadline.

For E31B, the accepted [10-kHz PIT/UART contract](development/e31b-pit-uart.md)
replaces the per-UART IRQ and direct 1-kHz hardware-period implementation
described below. The ISR owns ms, increments every tenth serviced PIT callback
before UART work, and never reconstructs missed time. Main timing is measured
in this Luna clock; service-gap diagnostics independently expose wall-time gaps.
All phase, SPSC, bounded-work and five-frame recovery rules still apply.

L260007 MCXA156 uses CTIMER hardware periodic reload from revision 14. Absolute
one-shot rearming could miss its next compare after IRQ-masked ROM flash writes,
stalling the PLC clock until watchdog reset. Periodic hardware resumes without
software catch-up. Flash can still delay serviced ticks; SAFE must tolerate those
target-specific stalls. The kernel clock owns the update inactivity deadline,
while the timer ISR remains the sole writer of LunaOS time. See the
[USB qualification report](monitor/l260007-rev14-usb-test.md).

## 1. Scope

### Accepted multicore follow-on, revised 2026-09-17

[Shared memory and multicore ownership](multicore.md) defines a named,
numbered main core as the only time writer and a Luna cycle on each registered
core. Logical roles, not hardware CPU indices, control ownership. Remote tick
interrupts only wake local scheduling. Shared 64-bit reads require bounded HAL
publication; the local interrupt critical section alone is insufficient.

The existing continuation/drop and five-frame FATAL rules below are explicitly
retained for development. The previous strict-frame proposal is deferred.
Process update requests expire each cycle; requesters verify the actual value
next cycle, retry on failure and invoke central FATAL after a configured elapsed
limit. Arena reset still requires protection from torn/late accesses, but no
cross-core completion barrier. See the shared-memory contract for details.
Main-core supervision must respect allowed local recovery intervals; a running
timer IRQ alone is not proof of functioning Luna work. No unbounded ISR waits
or message interrupts are introduced.

This document defines the binding execution-time, scheduler-margin and
interrupt-context rules for LunaOS. These rules apply to the runtime, concrete
applications and Luna-owned device/transport integrations. Native Zephyr and
vendor drivers remain external implementations, but Luna shall configure and
use them so that they cannot silently become hard realtime dependencies.

The objective is deterministic degradation. A transient timing excursion is
observable and recoverable; an accumulating backlog, unbounded handler or
external peer must never be allowed to take ownership of the PLC schedule.

## 2. Ten-millisecond Main frame and Main cycle

A **Main frame** is one fixed 10 ms scheduling window aligned to the
authoritative LunaOS millisecond clock. A **Main cycle** is one complete
`Input -> Processing -> Output` work set. In normal operation one Main cycle
starts and finishes in one Main frame. Keeping these terms separate is
important because the bounded continuity rule below may let one Main cycle
continue across later Main frames while deliberately dropping the work sets
that would normally have started there.

The normal 100 Hz Main frame has the following explicit 1 ms tick budget:

| Phase | Nominal ticks | Nominal time |
|---|---:|---:|
| Input | 2 | 2 ms |
| Processing | 4 | 4 ms |
| Output | 2 | 2 ms |
| shared reserve | 2 | 2 ms |
| total | 10 | 10 ms |

The shared reserve is not ordinary Processing budget. Any unfinished Main
phase may consume it, but this use is counted. Regular reliance on reserve is a
capacity warning even when the complete cycle still meets its 10 ms deadline.

Scheduler callbacks are cooperative and indivisible from the scheduler's
perspective. The scheduler may yield between registered callbacks, never in
the middle of one callback. Consequently every callback must have a bounded
worst-case execution time. Work that regularly requires multiple ticks shall
be split into explicit bounded steps; the reserve must not legitimize a
monolithic multi-millisecond callback.

FastRun is independent from the Main-cycle phase allocation. It is released by
the real 1 kHz hardware tick and has priority over cooperative Main work. An
indivisible callback can unavoidably delay FastRun until it returns, but Main
recovery never reserves a window in which FastRun is suspended.

## 3. Timing classification

LunaOS distinguishes the following conditions:

- **GREEN:** every phase completes within its nominal budget and no reserve is
  used.
- **YELLOW:** one or both reserve ticks are used, or an individual callback
  exceeds its diagnostic budget, but the complete Main cycle still finishes
  inside its own 10 ms Main frame. Execution continues and each condition is
  counted. Crossing a 1 ms tick boundary is not by itself a Main-frame failure.
- **ORANGE:** the Main cycle is not complete at the end of its normal Main
  frame. The same cycle, including its remaining callbacks and Output phase,
  continues cooperatively while subsequent nominal Main work sets are dropped.
  Whenever no current FastRun pass is due, remaining Main callbacks progress
  without nominal phase gating. FastRun retains priority on every newly
  serviced real tick. Each displaced 10 ms work set is counted.
- **RED/FATAL:** five consecutive complete Main-frame deadlines have passed
  without the active Main work completing. This is a continuous 50-tick stall,
  not a count of separate overruns.

Completion immediately clears the consecutive-stall state. Separate ORANGE
events are retained in lifetime diagnostics but are never accumulated toward
FATAL, regardless of their frequency. This deliberately prioritizes continued
best-effort operation; it is not a hard-realtime guarantee.

An ORANGE event does not abort or roll back the cycle which caused it. A
currently executing callback remains indivisible; after it returns, the
remaining callbacks resume from the preserved Main entry. Effects of already
completed callbacks remain in force. If the extended cycle completes before
the 50-tick limit, Luna waits for the next aligned 10 ms boundary before
starting a new Input phase. This restores the fixed schedule instead of
shifting every later frame.

Missing one or more 1 kHz service opportunities does not authorize replaying
stale FastRun work in a tight catch-up loop. After an indivisible callback
returns, Luna:

1. records how many hardware ticks and FastRun executions were missed;
2. observes the already-current authoritative millisecond clock;
3. discards stale wake tokens rather than running one FastRun pass per token;
4. executes FastRun once for the current time;
5. services each later real tick normally, with FastRun before resumed Main
   work.

If `N` timer ticks elapsed since the last FastRun pass, the scheduler executes
one current FastRun pass and increments the dropped-FastRun counter by `N - 1`.
It does not invoke FastRun `N` times. The largest observed `N` is retained as
the maximum FastRun service gap.

Main work is likewise never replayed. Every work set displaced while an
ORANGE cycle continues is counted as one dropped Main frame. A previously
published complete output state remains in force until the extended cycle
has produced a new complete Output phase; partially calculated output state is
never published. The scheduler does not synthesize the skipped cycle.
Applications and services are state- and time-based: where elapsed time
matters, they derive progress from the current timestamp rather than assuming
that every nominal invocation occurred.

### 3.1 Authoritative millisecond time

`cLuna::ms()` is the sole authoritative LunaOS millisecond clock. The hardware
timer increments it before publishing the 1 kHz scheduler wakeup. On E31B this
happens at the beginning of every tenth serviced 10 kHz PIT callback; on the
generic 1 kHz path it happens once per callback. The scheduler thread does not
increment or reconstruct this clock from
semaphore consumption. Consequently Main callbacks, FastRun and diagnostics
observe elapsed time even when the cooperative scheduler was delayed.
On E31B, hardware-service gaps are only diagnostic events: lost PIT periods are
not estimated or replayed, so Luna time can lag wall time after interrupt loss.

The timer ISR is the only writer. On a 32-bit target the 64-bit increment and
the corresponding 64-bit snapshot read use the same very short interrupt
critical section so that a reader cannot observe a torn value. No service,
application, scheduler catch-up path or secondary timer may write the clock.
The ISR performs only this bounded increment, its fixed diagnostic timestamp
publication and the non-blocking scheduler wakeup.

Scheduler Main-frame alignment is derived from this ISR-owned clock, not from
the number of semaphore tokens consumed. Wake tokens are notifications and may
be collapsed after a delay; they are not a second source of elapsed time.

RED/FATAL timing failures use the target's one central FATAL policy described
in [error handling](error-handling.md). The scheduler classification does not
allow an individual service to select halt or restart behavior.

## 4. CPU load and deadline diagnostics

Classical CPU load and realtime deadline health are separate measurements:

- CPU load is non-idle CPU time over a defined window and includes Luna,
  Zephyr threads and interrupt execution.
- Deadline diagnostics measure callback wall time, PIT-to-scheduler wake
  latency, phase budget use, reserve use, missed FastRun opportunities,
  extended Main cycles and dropped Main frames.

A low average CPU load does not prove deadline compliance. Reports shall pair
the average with a short-window peak and retain scheduler timing violations.
Measurement and counter updates must be constant-time, allocation-free and
must not format or transmit diagnostics in the measured realtime path.

The diagnostic model keeps the following conditions distinct:

- callback budget overrun;
- reserve-tick use inside a regular Main frame;
- hardware ticks elapsed while FastRun could not execute;
- dropped FastRun executions, which are never replayed;
- an ORANGE Main-cycle extension;
- each Main work set dropped while that extension remains active;
- active continuous-recovery state and frames remaining before the 50-tick
  limit;
- cumulative Main callback completions in the third and fourth 10 ms frame;
- RED/FATAL because five consecutive Main-frame deadlines passed without
  completion.

For the last ORANGE/RED event Luna retains its timestamp, Main phase, active or
last completed task/callback identity, observed duration, elapsed tick gap and
Main-frame sequence. All lifetime counters remain monotonic after recovery.

The standard human-readable form for a single-core target is:

```text
CPU0: <one-second average>%/<highest short-window load in that second>%
```

The short-window duration is part of the provider contract and must be stated
in target or provider documentation. Invalid or unsupported measurements are
reported as `n/a`, never as zero.

### 4.1 Scheduler callback identity and retained measurements

Every concrete `cvCycleCallback` selects one explicit, stable
`ecSchedulerTaskId` value. Every registration of that object supplies a
`callback_id`. The pair `(task_id, callback_id)` is unique within one scheduler
and identifies the individual scheduled operation; registering the same pair
twice is a setup error. Adding or renumbering an ID is therefore a deliberate
diagnostic compatibility change rather than an incidental enum edit.

The scheduler measures immediately around each callback using Zephyr's timing
provider. On Cortex-M targets with DWT this is a free-running CPU-cycle counter;
the comparatively costly system-timer query is not used. Each existing
schedule entry owns its statistics, so measurement introduces neither a second
task registry nor runtime allocation. It retains lifetime calls/cycles,
lifetime maximum, lifetime budget violations, the current one-second window
and four completed one-second windows.

Two additional fixed records serve diagnosis:

- the ten entries with the largest single invocation in the completed
  one-second window, including average, maximum, calls and budget violations;
- a 64-entry execution trace containing task ID, callback ID, queue, Main step,
  Main-cycle sequence, timestamp and duration.

The first ordering deliberately preserves a rare slow callback instead of
letting a harmless high-frequency callback hide it. If FATAL occurs inside a
callback, an atomic active-entry marker also reports that incomplete callback
and its elapsed lower bound. FATAL output then includes the last completed
one-second statistics and every retained entry belonging to the failed Main
cycle. All storage is fixed before runtime; the measured path performs no
formatting.

### 4.2 CPU0 provider

On the qualified MCXE31B target, Luna compares two clocks at the end of every
scheduler tick. Zephyr's system-cycle counter is the wall-time reference and
continues across `WFI`; the Cortex-M DWT cycle counter stops while the core is
clock-gated in `WFI`. The DWT delta consequently measures clocked CPU activity,
including Luna, other Zephyr threads and interrupts. Both deltas are converted
using their own declared clock frequencies; equal counter frequencies are not
assumed.

`CPU0` is the clocked-core ratio over the last complete one-second window; its
peak is the highest ratio between two successive approximately 1 ms samples in
that window. This provider behaviour is target-qualified and must be verified
again before enabling the same interpretation on another SoC or power mode. A
counter that continues running unchanged through idle would otherwise report a
false 100% load. Scheduler callback wall time is reported separately as `Luna`
load and must not be substituted for CPU0.

Sampling and callback measurement have their own small cost. Their measured
impact must be included in target bring-up results; the diagnostics are not
proof of capacity until stressed on the relevant target.

The current L260009 E31B laboratory result is not yet a realtime qualification.
Its measured missed ticks, isolated Main extensions and unresolved apparent IRQ
bursts are recorded as an explicit target follow-up in
[L260009 E31B stability follow-up](development/l260009-e31b-stability-todo.md).

## 5. Atomic interrupt rule

Every Luna-owned interrupt service routine and driver callback executing in
interrupt context shall be **atomic, minimal and strictly bounded**.

Atomic means that an ISR publishes either the old state or one complete new
state. It must not expose partially copied frames, partially advanced buffer
indices or a mixture of related fields from different events. This normally
uses fixed-size atomics, a fixed SPSC queue, or a preallocated double buffer
with one atomic publication step. Atomic does not mean globally disabling all
interrupts, and it does not prohibit preemption by a deliberately
higher-priority interrupt.

An ISR may perform only work immediately required to preserve the hardware
event:

- identify and acknowledge the interrupt source;
- read or write the bounded hardware FIFO/mailbox content required for that
  event;
- copy a fixed, preallocated record or a strictly capped byte count;
- update fixed atomic flags/counters;
- signal preallocated work with a non-blocking operation such as `K_NO_WAIT`;
- re-arm hardware when this is required before returning.

It may also execute the strictly bounded, preconfigured hardware actions defined
by the HF system-event contract. This permission does not include application
policy, waveform preparation, conversion processing or ordinary driver services.

An ISR shall not:

- allocate, free or resize memory;
- sleep, busy-wait for normal operation, or take a potentially blocking lock;
- wait for buffer space, transmission completion, an ACK or an external peer;
- contain an unbounded drain, retry or status loop;
- parse a protocol or evaluate application/device policy;
- perform physical-value conversion, filtering or state-machine progression;
- format strings or emit ordinary logs;
- invoke a complex application service.

Preparation is completed before the interrupt is enabled. Parsing, validation,
policy, formatting, reporting and other post-processing run in the owning Main
phase or a bounded lower-priority worker. Exhaustion is represented: the ISR
drops or overwrites only according to the documented channel policy, increments
a counter and returns.

Every loop in interrupt context must have an explicit compile-time bound. A
hardware `ready` or `pending` bit alone is not a software bound because a peer
or peripheral may keep producing work while the ISR drains it. Byte budgets
must be at least large enough for the documented hardware FIFO behavior, and
remaining pending work must safely retrigger or remain pending after return.

The canonical Zephyr `cUART` implementation services at most two status passes
per interrupt and at most eight RX plus eight TX bytes per pass. The MCXE31B
LPUART hardware FIFO contains four entries, so this covers a complete FIFO and
a bounded amount of racing traffic. Level-sensitive pending work retriggers
after return. Returning with pending work increments
`irq_budget_exhaustions`; it is diagnostic evidence of pressure, not itself a
line error. Normal TX remains asynchronous and never polls for hardware
acknowledgement. Only the terminal FATAL path may poll TX, and that path is
bounded by the single configured FATAL cooldown deadline.

The UART diagnostics also retain the interrupt-entry count, longest individual
handler duration and RX software-ring high-water mark. Callback wall time and
UART interrupt time must be interpreted separately: the scheduler measures
elapsed wall time around a callback, so UART interrupts which preempt that
callback are included even though the callback did not perform their work. The
RX ring is produced only by the interrupt handler and consumed by protocol code;
its capacity must therefore never be mistaken for the number of bytes parsed by
one scheduler invocation.

The qualified Cortex-M runtime additionally uses Zephyr's central
`sys_trace_isr_enter()` and `sys_trace_isr_exit()` hooks. These hooks surround
both the common software-table ISR wrapper and Zephyr direct ISRs, so the
measurement includes driver work before and after a Luna callback. Identity is
the static Cortex-M exception/vector number (`external IRQ + 16`). A fixed table
retains interval and lifetime count, accumulated duration and maximum duration;
this distinguishes one broad handler from excessive invocation of a short one. FATAL output emits
the lifetime table and the currently active exception. Only ISR tracing is
enabled for this measurement—thread, kernel-object and I/O tracing remain off.

## 6. Interrupt priority and isolation

The 1 kHz scheduler timer has priority over communication interrupts. CAN,
UART, IPC and other external-communication handlers must not prevent the
scheduler timer from recording time. Interrupt priority does not replace a
bounded ISR: a continuously retriggering lower-priority interrupt can still
starve normal thread/Main execution.

An external communication fault is an expected degraded state. Repeated error
interrupts, a damaged peer or a saturated link must be rate-limited, quarantined
or recovered below the scheduler boundary. Per-event diagnostic logging is not
an acceptable interrupt-storm response.

## 7. Verification requirements

Project-specific exception: L260009 E31B permits rare operator-triggered,
synchronous [dewpoint EEPROM saves](development/l260009-dewpoint-eeprom.md)
in Processing with bounded I2C waits and measured budget overruns. This does
not relax ISR rules, replay missed FastRun calls or exempt the FATAL/watchdog
policy. It is not ordinary periodic work or a hard 5 ms end-to-end guarantee.

For a new or materially changed ISR path, verification shall cover:

- the maximum records/bytes processed per invocation;
- queue or mailbox capacity and deterministic exhaustion behavior;
- measured normal and stress-case invocation rate and execution time;
- interrupt priority relative to the scheduler timer;
- behavior with a silent, disconnected, malformed or continuously active peer;
- proof that reporting and recovery work execute outside interrupt context.

Where a production population cannot be assembled, fixed synthetic traffic or
controller loopback may establish processing and interrupt margin. Such a test
does not replace the available real-hardware tests and must be identified as
synthetic in the verification report.
