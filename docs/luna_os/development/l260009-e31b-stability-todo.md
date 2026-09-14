# L260009 E31B stability follow-up

> **TODO(LunaPLC):** The observations in this document describe a provisional
> best-effort laboratory state. Resolve the remaining timing load and repeat
> the qualification before treating this target as realtime-capable.

## Recorded baseline

On 2026-09-05 the E31B ran for 600.508 seconds with all eight automatic port
setups, the four ACK-free batched DeSAB publications per second and one Luna
Monitor request per second. The run used the continuous three-Main-frame
(30 timer tick) FATAL threshold.

The target retained one session, reported zero controlled restarts and emitted
no FATAL. No UART RX overrun, CAN receive-queue drop or CAN transmit error was
observed. The scheduler nevertheless reported:

| Measurement | Observed value |
|---|---:|
| missed/dropped FastRun ticks | 3,083 (5.13/s; 0.513% of nominal ticks) |
| maximum continuous FastRun gap | 7 ticks |
| extended Main cycles | 132 (0.220/s) |
| dropped Main frames | 132 |
| phase-budget overruns | 1,027 |
| reserve uses | 440 |
| callback-budget overruns | 52 |
| mean CPU0 load | 9.46% |
| maximum reported CPU0 short-window load | 100% |
| UART IRQ budget exhaustions | 1 |

The 1:1 relationship between extended cycles and dropped Main frames means
every observed extension ended in its first recovery frame. No event reached
the second or third consecutive frame. The relaxed policy therefore prevented
the earlier restart series, but did not remove its underlying load.

Several unrelated callbacks each acquired a lifetime wall-time maximum between
approximately 6.3 and 6.45 ms. The current working hypothesis is that a common
interrupt burst preempted whichever callback happened to be active; the
measurement does not prove that those callbacks themselves performed 6 ms of
work. The reported scheduler short-window peak also reached 671.6%, which is
not a physically valid utilization value and needs separate diagnostic review.

Port 9 delivered valid thermocouple UART data (25.2 degrees C in the final
sample), while port 7 delivered neither UART nor CAN sensor data. CAN traffic
was present on buses 0, 1 and 2; bus 3, serving ports 8/9, received no frames.
This is an observed setup state, not a conclusion about the final hardware.

## Required follow-up

- Attribute interrupt count and execution time per UART/CAN instance and
  separate ISR-preemption time from callback-owned execution time.
- Investigate the approximately five dropped FastRun ticks per second and the
  synchronized 6 ms wall-time excursions. Review UART FIFO/watermark behaviour
  and interrupt tail-chaining on the MCXE31B.
- Correct or clamp the scheduler short-window calculation so reported load
  cannot exceed its physically meaningful range, while retaining a separate
  backlog/latency metric.
- Expose E31B application counters for each attempted, committed and dropped
  sensor batch. The current monitor run proves scheduler continuity but not
  delivery on the DeSAB wire.
- Migrate the M4 service to the four-batch format and add end-to-end sequence,
  age and loss diagnostics before claiming approximately one complete sensor
  update per second at Linux/HMI.
- Repeat long-duration tests with each intended sensor population, including
  active traffic on CAN bus 3 and explicit port 7/9 hardware isolation.
- Reassess the provisional 50-tick FATAL threshold after the interrupt load is
  controlled. Frequent isolated Main-frame loss must not be accepted as final
  realtime behaviour merely because it no longer restarts the controller.
