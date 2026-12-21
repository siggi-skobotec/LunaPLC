# E31B PIT/UART qualification — 2026-09-05

Implementation contract: [PIT/UART and terminal diagnostics](e31b-pit-uart.md).

## Setup and scope

MCXE31B Cortex-M7, 160 MHz, L260009_V10 E31B application. Firmware installed
with the workspace `luna.py flash` using MCU-LINK Pro / LinkServer. UART0 is
observed through host `/dev/ttyUSB1` at 115200 baud. No debugger remains attached
during normal timing observations. Panic-test images are temporary; normal
operation requires `LUNA_E31B_PANIC_TEST=0`.

Comparison requests use 5 requests/s, fixed L260009 monitor interest, one host
heartbeat/s, and `--no-probes` (no sensor switching or injected bad frames).
Temperature channels 2..7 report valid temperatures. CAN sensors 2, 3 and 7
communicate; CAN inventory indexes 1 and 3 show no received frames. No claim
of a fully populated four-bus/eight-sensor load test is made.

## Comparable 180-second windows

| Observed quantity | Old 1-kHz / UART IRQ image | 10-kHz polling image |
| --- | ---: | ---: |
| Observation duration | 180.516 s | 180.504 s |
| Observed restarts | 1 | 0 |
| Dropped FastRun invocations | 665 | 0 |
| Extended Main cycles / dropped Main frames | 116 / 116 | 0 / 0 |
| Callback budget-overrun increments | 17 | 0 |
| Phase budget-overrun increments | 17 | 0 |
| Reserve-use increments | 5 | 0 |
| Third-/fourth-window task increments | 0 / 0 | 0 / 0 |
| Mean sampled CPU utilization | 9.8411% | 23.1087% |
| PIT callback maximum | not available | 26.6625 us |
| PIT service-gap maximum | not available | 104.8625 us |
| PIT gap events >150 us / callbacks >=100 us | not available | 0 / 0 |

Counters are observed increments, summed across detected reboot epochs, not
the final post-reboot counter values alone. The old reset was observed 94.235 s
into the measurement; its raw UART log reports a UsageFault during interrupt
handling. This does not establish the historic approximately-110-second
restart's root cause. No restart in a finite new run is not proof that every
possible fault has been removed.

In the new window, 150 samples of short-window average CPU utilization range
from 22.8% to 23.2%, with p50/p95/p99 all 23.2%. These are not per-callback
percentiles. Startup-inclusive CPU peak telemetry still reaches 99.9%; do not
claim all peaks disappeared. Captured PIT IRQ tracing reports 4920 cycles
(30.75 us) including more wrapper work than the separately timed callback.

Both windows show no Monitor CRC errors or RX-ring overflow and no reported
CAN queue drops/TX errors. The test command intentionally returns nonzero when
the pre-existing expectation of four communicating/growing CAN sensors is not
met. That must not be described as an entirely passing sensor qualification.

## Compiler and terminal-path checks

Disassembly of the `-Os` Cortex-M7 build shows direct `bl` calls into cUART,
inlined ring push/pop, acquire/release `dmb`, and fixed FIFO snapshot bounds.
There is no lock or exclusive-access retry loop per normal RX/TX byte. The
rare existing FATAL latch dispatch only publishes two atomic scalars. No
formal cycles-per-byte upper bound for arbitrary bus contention is claimed.

Two controlled Luna panic frames and two deliberate Zephyr kernel-panic frames
were decoded and symbolized against their archived matching ELFs. The former
selects PIT transport and preserves Luna code/parameters/source; the latter
selects direct polling and includes stacked PC/LR/register validity. Python
accepts these without a handshake. A zero guard also recovers a receiver that
was waiting for an abandoned maximum-size normal frame.

Qualification found and corrected two integration issues:

- Disabling the stock UART logger also removed its implicit `LOG_OUTPUT`
  selection. The Luna formatter is now explicitly enabled; unsupported format
  requests are rejected, and no null formatter is called.
- The first panic implementation reserved 2244 bytes of local stack, exceeding
  the configured 2048-byte IRQ stack before callers were considered. Dedicated
  static snapshots and caller-storage APIs reduce this to 108 local bytes
  (plus 12 bytes saved registers in the examined entry). This is not a complete
  arbitrary-nested-fault stack-depth proof.

An earlier debugger-attach observation was invalidated by the debugger stopping
execution and is excluded from timing results. Memory corruption, unavailable
UART clocks, total CPU lockup, and fully simultaneous UART FIFO saturation
remain outside this bench test's proof. The direct panic fallback is best
effort, bounded by DWT, not an independent safety controller.

## Artifacts and interpretation

During the final-build 600-second test the user reported a failed power supply.
The UART observer detected uptime rollbacks at 333.139 and 403.024 seconds,
without a preceding binary panic. Timing counters before the interruption were
zero. This run is power-disturbed and must not be reported as an uninterrupted
firmware stability pass; an absent panic frame alone would not establish the
reset cause. Preserve the observed restart in the raw report rather than
subtracting it from statistics.

Final normal build: `0720b11d02718ae8a51b9a520d6a4d2a`, panic test mode `0`.
Archived ELF: `../temp/pit-release.elf`, SHA-256
`799fc1e409d0e741ed6b20c3850e4ce2c257e0921f3fb1ed33e26b0ab9317170`.
The corrected kernel panic was exercised twice again and both frames decoded/symbolized successfully
(`pit-panic-kernel-stackfix.json` and matching ELF).

Final observation (`pit-release-600s.json`): 600.516 s, 497 Health samples,
mean sampled CPU 23.0058%, zero observed FastRun/Main drops, budget overruns,
third-/fourth-window increments, PIT gaps >150 us, PIT callbacks >=100 us,
Monitor CRC errors, UART RX overflows, CAN queue drops and CAN TX errors.
No binary panic arrived. Maximum PIT callback across all sampled reset epochs
27.3 us; maximum gap 104.95625 us. Two observed restarts prevent a clean
continuous-stability pass. A new ten-minute final-build run requires confirmed
stable power. The normal firmware remains installed; no panic-test image is
left on the board and the UART test process closes its port at completion.

Host verification: 11 Python tests (including local HTTP and panic framing)
and the C++ Monitor test passed; `git diff --check` passed. The generated
normal build and the archived release ELF have identical SHA-256 hashes.

Raw observations and matching test ELFs are under workspace `temp/` (repository-relative `../temp/`):
`pit-before.json`, `pit-after-final.json`, `pit-after-extended.json`,
`pit-panic-thread.json`, `pit-panic-kernel.json`, and `pit-comparison.json`.
These local qualification artifacts are not generated source files.

Use `scripts/luna/pit_report.py` to reproduce rates, sampled distributions and
optional source symbolization. Every observed counter increment has its host
observation time; this is not the exact timestamp of each interrupt event.

The execution basis is measurably more regular in this setup, at higher mean
CPU cost. This supports the architecture change but does not prove all CAN
bringup failures resolved, guarantee a formal WCET, or establish causality for
every old crash. Next qualification should use the complete intended sensor
population and deliberately concurrent RX/TX bursts.
