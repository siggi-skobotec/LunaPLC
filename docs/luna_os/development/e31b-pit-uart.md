# E31B PIT UART and terminal diagnostics contract

Status: accepted implementation contract, 2026-09-05.
This target-specific contract supersedes the earlier E31B per-UART interrupt
and text-only FATAL implementation descriptions in the general documents.

## Normal execution

Zephyr owns Devicetree, pinctrl, clock and initial UART configuration. Luna
then exclusively owns runtime FIFO access. UART IRQ sources, NVIC lines and
callbacks are disabled. UART0 console/stdout and the stock logging backend
must relinquish hardware access before takeover. The existing Zephyr logger
to Luna Monitor to cUART TX-ring producer remains the normal logging path.
The E31B stock UART logging backend is disabled at build time so no suspended
backend call can resume hardware access after takeover. Console hooks are
detached when the existing Luna logging backend is attached.
`CONFIG_LOG_OUTPUT=y` must remain explicit: the Luna backend still needs
Zephyr's normal text formatter even though the stock UART backend is absent.

PIT0 channel0 runs at 10 kHz with highest normal device priority. ADC and CAN
run below it. Every tenth serviced interrupt increments the sole Luna ms clock
at the beginning of the callback; UART service follows and scheduler wakeup
comes last. No elapsed ticks are reconstructed or replayed. Luna ms is the
authoritative application clock, not guaranteed wall time after lost IRQs.
DWT measures service gaps and ISR execution independently; gap counters do not
claim to count lost PIT periods. No ordinary logs are emitted in the ISR.

A setup-fixed pool contains only taken-over UARTs. All RX precedes TX. Each
direction services at most four bytes from the initial FIFO occupancy/free
space snapshot. Existing cBuffer SPSC acquire/release rings remain unchanged.
RX overflow drops the incoming byte while still draining hardware within the
budget. TX is serviced only while work is pending. Physical TC remains distinct
from software empty. There is no intermediate byte buffer or IRQ dispatcher.
Normal PIT execution adds no global interrupt mask.

Sensor rings remain 256 bytes (72-byte telegram once per second); monitor RX
remains 1024 and DeSAB RX 128. Sensor/monitor overflow is diagnostic; DeSAB
overflow retains its existing FATAL contract. The 50-tick scheduler tolerance
does not change this independent error policy.
The legacy UART `rx_overruns` counter combines discarded software-ring bytes
and observed hardware-overrun conditions. A hardware-overrun indication cannot
identify the exact number of already lost wire bytes; no such precision is
claimed. UART callback counters stop advancing after takeover; use PIT/vector
diagnostics for runtime service costs.

## Terminal execution

The central policy captures the originating Luna code/parameters before any
terminal output. Old software TX and pending hardware FIFO bytes are discarded
once; an already shifting character may remain. Normal producers never resume.
Before the binary frame, 522 zero synchronization bytes complete any abandoned
maximum-length monitor packet in the host parser. They contain no frame magic.
Only panic diagnostics may subsequently publish. No normal monitor service,
logging formatter, scheduler or protocol parser runs in the terminal path.

Controlled thread-context Luna FATAL may use PIT to drain monitor UART0 only,
with no scheduler wakeup. A CPU fault, active exception, unavailable PIT or
stalled PIT uses a bounded direct NXP FIFO polling fallback. The two consumers
are mutually exclusive. Existing ring storage can be reused only after producer
and consumer takeover; potentially held normal gates are not acquired.
Fault data is best effort and validity tagged; no unsafe memory traversal is
required. Both transports send the same versioned binary frame and CRC.
The scheduler and IRQ snapshots use dedicated static terminal storage, filled
through caller-storage APIs. Large return-by-value snapshots must not consume
the 2 KiB exception stack. Verify the compiled panic-entry stack frame, not
merely whether one deliberate panic happened to transmit successfully.

The mandatory panic record includes build identity, reason, Luna code and
parameters, frozen uptime, exception/register validity, fault registers and
bounded diagnostic data. Python decodes it without a preceding handshake.
Optional records must have fixed limits. Host symbolization requires the
matching ELF/build identity. The retained record and watchdog remain fallbacks
if UART or CPU execution is unavailable. The existing central restart/halt
selection and cooldown apply; the cooldown uses DWT without resetting CYCCNT.

## Qualification

Compare equal UART observation windows before/after, with unchanged sensors
and host requests. Record boot/session changes, CPU and callback load, dropped
FastRun/Main frames, third/fourth-frame completions, UART losses, PIT count,
service-gap count/max and callback duration/max. Actual IRQ wrapper duration
is additionally provided by the existing vector diagnostics. Report measured
maxima, not a claimed formal WCET proof. Exercise binary panic decoding and
terminal transport separately from normal stability measurements.

The target CMake cache variable `LUNA_E31B_PANIC_TEST` is qualification-only:
`0` (default) is normal operation, `1` triggers a controlled Luna FATAL at 5 s,
`2` triggers Zephyr `k_panic()` at 5 s. Never leave either test image installed.
Restore `0`, rebuild and flash before normal observation. These tests qualify
the controlled and kernel-exception paths, not arbitrary memory corruption.

`scripts/luna/monitor_uart_test.py PORT --mode stability --duration 180
--output ../temp/result.json` captures samples and observed counter increments.
`scripts/luna/pit_report.py ../temp/result.json` summarizes them. For panic source
locations add `--elf MATCHING.elf --addr2line TOOLCHAIN/arm-zephyr-eabi-addr2line`.
Archive the corresponding ELF; source/config build identities are checked
before symbolization. Zero observed events are not a formal worst-case proof.

Measured results and limitations are recorded in
[the E31B qualification report](e31b-pit-uart-qualification.md).
