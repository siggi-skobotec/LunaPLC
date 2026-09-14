# USB diagnostic markers — L260007 revision 0.1.1+15

`CONFIG_LUNA_USB_TRACE=y` enables a bounded, RAM-only diagnostic recorder. It is
enabled for this thermocouple diagnostic firmware and defaults to disabled for
other projects. This instrumentation does not recover or reset USB, modify
calibration, or write EEPROM. Power loss/reset discards the evidence.

## Readout after a failure

Keep the failed device powered. Do not restart the monitor, reset the MCU or
unplug USB before collecting the trace. Read through the **dedicated application
SMP/update port**, not the stalled debug port. No Shutdown transition is required;
the command is read-only and permitted during Run. Do not run it during an update.

From the workspace root (choose the actual update port):

```sh
PYTHONPATH=luna-plc/scripts .venv/bin/python -P -m luna.usb_trace /dev/ttyACM3 > /tmp/luna-usb-trace.json
```

Prefer the persistent `/dev/serial/by-id/...-if02` path over tty numbering.
The client makes one capture, with no reconnect/recovery attempts. If the whole
USB controller is inaccessible this readout cannot work; the fixed RAM structures
remain available for MCU-Link inspection, which can perturb the running target.

## Captured evidence

* Per-endpoint enqueue/completion counts, enqueue/completion errors and last
  timestamps (32-bit monotonic MCU milliseconds).
* Last 64 events in a fixed ring: enqueue, completion, errors, controller events
  excluding SOF; IRQ paths use short spinlock-protected operations, no allocation
  or logging. Linker wrappers leave the installed Zephyr sources untouched.
* Every 250 ms: Kinetis controller ISTAT, ERRSTAT, CTL, STAT, ENDPT2 and EP2-IN
  even/odd buffer-descriptor control words. These are sampled, not an atomic
  hardware snapshot or a lossless bus trace. Transient flags can be missed.

History freezes on the first trigger: reason **1** controller error, **2** debug
IN transfer pending for at least five seconds while DTR is set, **3** failure to
deliver a completion event. Counters continue afterwards. A stalled/non-reading
host can also trigger reason 2; it is evidence, not proof of an MCU defect.
The hardware sample retained on an interrupt-triggered freeze can be up to one
sampling period old. RX events can overwrite the original TX enqueue before the
five-second trigger; endpoint counters/timestamps still describe the outstanding
transfer. No automatic recovery is added or enabled by this recorder.

Read-only SMP group 64, command 3 accepts `ep` (0..31) and `offset` (0..63).
Endpoint index is USB endpoint number plus 16 for IN (debug 0x82 → 18).
Each response includes eight records; offsets 0,8,...,56 return the history.
Zero-filled unused/overwritten records have kind 0 and should be ignored.
Live pagination is not atomic because communication itself creates events.
`frozen_history_consistent` confirms a single frozen history across all pages.
Negative error values are encoded as their unsigned 32-bit representation.

The register/descriptor sampling and debug endpoint assignment are specific to
the L260007 MCXA156 composite USB layout. Do not enable this option on a different
controller/layout without adapting it. The recorder uses fixed storage (about
2.1 KiB plus work/spinlock bookkeeping); responses use existing bounded SMP buffers.

## Verification (2026-09-09)

Full sysbuild succeeded: application flash 160656 B, RAM 73040 B. Disassembly
confirmed enqueue and controller-event call sites route through the wrappers.
Three reader tests and eight existing updater tests passed. The signed image was
installed through application SMP, with the updater verifying a new boot session
and the active confirmed image hash. On MCU serial
`9E14E4E11495C8931752D1C9FC89289A`, revision `0.1.1+15` reported Run and, at
33.295 s uptime, 998 debug-IN submissions and 998 completions, zero enqueue or
completion errors, and an unfrozen recorder. All eight diagnostic pages were
read successfully. This is a smoke test, not proof of long-term USB stability;
the next spontaneous failure still needs to be captured.
