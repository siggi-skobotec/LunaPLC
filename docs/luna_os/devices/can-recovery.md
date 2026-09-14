# E31B CAN ownership, silent-bus probes and recovery

Status: implemented; physical timing/recovery qualification pending.

## Scope and ownership

The four NOx buses remain owned by the Zephyr MCUX FlexCAN driver. Luna uses its
public send, stop, start and diagnostic APIs. There is no second runtime register
owner and no direct reset behind the driver's mailbox bookkeeping. The recovery
affects one MCU CAN peripheral and its two sensor endpoints, not the whole MCU,
not sensor power and not the external transceiver's electrical termination.

The BTT pair power sequence and the single global DRWReady heat-up token remain
unchanged. A healthy temperature link implies that its associated NOx sensor is
expected. Python reports `nox_expected` and `nox_missing` from a valid temperature
sample at most 3000 ms old and the NOx presence bit at snapshot time. This is an
installation diagnostic, not proof of a physical CAN fault. Host freshness must
still be checked. It does not gate probes: all four booked buses are serviced,
including completely empty or unpowered ones.

## Probe and pending policy

- Reuse only the existing extended-ID 8-byte dewpoint status (`0x18FEDF00`).
  No invented discovery PGN, no fabricated DRWReady. With both permissions false
  the last byte remains `0xF0`.
- First probes are offset by 0/500/1000/1500 ms from each bus's first Processing
  invocation. A silent bus gets one submission opportunity every 2000 ms.
- With recent RX/known sensor communication the period is 250 ms. Newly observed
  activity permits an immediate update; missed opportunities are not replayed.
- At most one TX is outstanding per bus. Set the atomic pending flag before
  `can_send` because completion can interrupt that call. Submission failure or
  the completion callback clears it; success is not inferred from submission.
- The controller may automatically retransmit that one frame. `K_NO_WAIT` bounds
  mailbox acquisition, not time on the wire. Pending age is not an exact retry
  count. ACK-error statistics count observed driver indications, not necessarily
  every hardware transmission attempt.

## Recovery state machine

| State | Behavior |
|---|---|
| 0 running | RX processing and bounded TX submission |
| 1 stop worker | No new sends; worker calls `can_stop`, aborting outstanding TX |
| 2 cooldown | Keep MCU controller stopped, continue normal Luna processing |
| 3 start worker | Worker calls `can_start`; no normal send until result published |
| 4 fault | Latched recovery failure; no automatic retries or local FATAL |

Recovery is requested if there is no active NOx sensor and either a TX has been
pending for at least 250 ms or the controller reports bus-off. A received frame
on either configured source filter protects the bus for another 500 ms, even
if the sensor is unpowered according to application state or parsing is delayed.
An active partner always prevents automatic controller recovery. Its absent
partner remains visible as missing; do not disrupt working communication.

Cooldown deadline is stop-request time plus 2000 ms plus the bus's fixed offset.
After expiry, start is queued and a new probe can be submitted in a later
Processing invocation (at least 10 ms after the start request). Each bus has
one fixed work item. A shared 2048-byte-stack, preemptible priority-10 workqueue
serializes hardware stop/start operations; it contains no delay sleeps. Only
one phase runs per queued work item. Setup initializes this storage once, with
no runtime allocation. Work/device/sensor lifetime is the firmware lifetime.

Stop/start/submission-to-worker failure latches state 4 and its error code.
This is deliberately not an unlimited retry of an unresponsive peripheral.
Successful but still empty buses may continue bounded-rate probe/recovery
cycles indefinitely. `recovery_count` counts requested stop cycles, not proven
sensor recoveries. A planned stop's TX abort callback contributes an error
(`-ENETDOWN`) to the existing TX-error total; it is distinguishable via the
recovery counters and last error.

## Reviewed driver adaptation

`src/luna_os/driver/zephyr/e31b_can_recovery.cmake` generates a target-local driver
copy in the build directory and substitutes it in `drivers__can`. It refuses
an upstream source SHA-256 mismatch, requiring review after a Zephyr update.
Persistent external Zephyr/NXP files remain untouched.

The current E31B classic-CAN build (CAN FD disabled) is the qualified source
configuration for this adaptation:

- `FLEXCAN_MODULE_TIMEOUT=16000` enables a finite iteration bound in NXP module
  polling, including freeze entry/exit. This number is iterations, not us.
- Stop propagates a failed freeze entry as `-ETIMEDOUT`.
- Start checks freeze entry before the SDK void timing setter and checks
  freeze acknowledgement after it returns. A failed exit is not accepted as a
  successful start. Existing bit timing/filter ownership remains in the driver.
- The reviewed upstream send-error path leaked a reserved software TX mailbox
  when SDK submission failed. The generated copy releases that allocation and
  its semaphore on that error path.

No all-interrupt mask surrounds recovery and no own NVIC dispatcher is added.
The current non-FD stop/start paths do not wait on the RX mutex. Other target
variants/driver revisions require renewed review; this is not a generic promise
that all Zephyr drivers support bounded reset. Setup-only driver paths still
have the upstream error-reporting limitations.

## Diagnostics and limits

The 56-byte Monitor CAN record retains the original 20-byte prefix and adds
pending flag/age, maximum *observed* pending age, state, recovery/error totals,
observed ACK-error accumulation, last TX and recovery result, saved pre-stop
TX/RX hardware error counters and maximum stop/start worker elapsed time.
The worker timing includes preemption, excludes time waiting in the workqueue
and is converted from the cycle clock to us. Main's pending-age maximum is
sampled, not exact completion latency. ACK totals accumulate observations saved
at the recovery decision plus current running-controller statistics; indications
between that snapshot and actual stop can be lost. They are not exact lifetime
wire retry counts. Hardware error counters are saved before driver start resets
them. Original Luna RX/TX totals are not reset by controller restart.

There is no hard 250 ms on-wire timeout: scheduling latency and higher-priority
IRQs can delay the stop worker. An ACK-error storm can still consume CPU during
the observation interval. A software timeout cannot guarantee recovery of
physically defective hardware, missing clocks, termination or power. A failed
stop can leave the peripheral unhealthy even though software has latched fault.
If an active bus has a stuck TX, the one-slot limit still prevents accumulation,
but automatic reset is intentionally inhibited and the pending diagnostic grows.
The pending telegram is not rewritten when policy changes; it can contain an
older release state until completion/abort. In particular this is not a new
hard-real-time withdrawal guarantee.

## Required MCU qualification before claiming improved stability

1. Keep the Python bridge running; attach the read-only HTTP test client.
2. Verify all four bus snapshots expose the extension and recovery state 0
   when communicating. Capture baseline firmware identity and PIT/health counters.
3. On an empty bus check one pending frame, pending timeout, stop/cooldown/start,
   saved error counters and renewed probe; verify no mailbox accumulation.
4. Power/connect both partners, then only one: received traffic must inhibit
   recovery and allow normal 250 ms traffic. Confirm each source independently;
   a CAN ACK alone does not prove both sensors received the telegram.
5. Test controller stop/start failure through a controlled test build, not
   arbitrary register pokes on the live application.
6. Compare maximum PIT gap/ISR runtime, UART drops, scheduler overruns, recovery
   worker duration and missing-sensor duration against the prior baseline over
   at least ten minutes. Monitor GETs must not change MCU publication rates.

Host tests exercise the actual CAN-service implementation with a simulated
driver, including early completion callbacks, submission failure, active-RX
inhibition, staggered probes, abort/restart, preserved ACK observations and
latched recovery error. They do not establish hardware WCET or electrical
recovery. Flashing and the physical qualification remain separate steps.
