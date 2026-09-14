# L260007 USB debug stall investigation — 2026-09-09

Scope: diagnosis of running revision 0.1.1+14. No firmware or Python behavior was changed during this investigation.

## Evidence before debugger attachment

The previous observation recorded the last USB debug heartbeat at approximately
15:13:21 local time, uptime 1,245,003 ms. Linux retained USB enumeration. The
physical UART subsequently returned valid heartbeats with the same session,
no restart and the occupied flag: incoming USB host heartbeats still refreshed
the debug lease. The independent SMP interface answered a status request in
approximately 23 ms. These observations localize the failure to the debug
return path, not the whole MCU or both USB functions.

## Memory observations and diagnostic interference

MCU-Link/GDB was used with the existing application ELF. An initial attach
reported no halt and read the configured, enabled, nonsuspended USB context.
Subsequent connections did halt the processor despite the attach workflow.
Consequently the following snapshots must not be described as entirely
nonintrusive measurements of the original running fault.

- Debug CDC TX ring: 2,048-byte capacity, put tail 33,262, get tail 31,214:
  exactly full, with internally consistent indices.
- Debug CDC state: 61 (enabled, RX/TX IRQ enabled, RX/TX busy; not suspended).
- SMP CDC TX ring empty; its TX-busy bit clear.
- CDC workqueue pending list empty, worker waiting; controller event FIFO empty.
- Controller endpoint 0x82: enabled, not halted, busy; one queued net_buf,
  length 16 bytes, reference count 1, capacity 64 bytes.
- Endpoint even descriptor: OWN=0, IN token, 16 bytes; odd descriptor:
  OWN=1, DATA1, 16 bytes. Software selected odd. Hardware still owns the
  pending descriptor; a forgotten CDC flag alone is not established.
- Controller event slab: four blocks, none allocated at the sampled instant.
  This does not exclude earlier transient exhaustion.

A later CPU snapshot showed CFSR=0x00100000 (STKOF), HFSR=0x40000000,
MSP at the interrupt-stack lower boundary, and current thread `main`.
Debugger output showed a halt. Whether this fault was caused by debug
interaction, prolonged halt/reconnection, or an independent firmware issue
is unresolved. It cannot be used to explain the earlier USB-only stall while
the physical UART and SMP were still working.

The RAM image was saved to `/tmp/l260007-usb-fault-ram.bin` (120 KiB).
A debugger reset did not restore communication; after stopping the debug
server, a MCU-Link wire-timed hardware reset did. SMP then reported
main_loop, new session 652216, uptime 19,987 ms and 198 watchdog feeds.

## Source findings

In the workspace Zephyr `drivers/usb/udc/udc_kinetis.c`, the ISR tests
`istatus == USB_ISTAT_ERROR_MASK`, rather than testing the bit. A simultaneous
ERROR and TOKDNE (or other status) bypasses error reporting and ERRSTAT
clearing, while the final ISTAT write acknowledges sampled flags. This is a
concrete coverage gap; causality for this stall is not yet proven.

The same driver's fixed four-entry event slab drops the event when allocation
fails and reports UDC_EVT_ERROR. Losing a completion event can leave higher
layers waiting. The observed hardware-owned descriptor does not by itself
prove this particular failure path.

In `subsys/usb/device_next/class/usbd_cdc_acm.c`, the RX worker sets RX busy
before buffer allocation/enqueue, but error returns do not clear it. This is
a separate latent receive-path issue, not a demonstrated cause of debug TX
stall. Neither source issue was patched in this diagnosis.

Luna currently installs no USB message callback. UART TX byte counters measure
handoff into CDC storage, not USB transfer completion or receipt by Python.
The full CDC ring therefore demonstrates backpressure, not necessarily the
original cause or insufficient normal buffer capacity.

## Limits and next discriminating measurement

Passive host usbmon access required administrator authentication; `sudo -n`
was unavailable. No host USB trace was obtained. Host IN-request starvation,
hardware transaction failure, and controller state mismatch therefore remain
distinguishable hypotheses. Python's monitor thread was waiting in poll, with
software and hardware serial flow control disabled; that is not proof that
the kernel had active IN requests.

The next run should capture bounded event history before failure: endpoint
enqueue/completion counts, slab-allocation failures, raw USB error flags,
descriptor OWN/odd state and per-worker progress. Capture through physical
UART or a verified no-halt debug method; do not log USB's own byte traffic
through USB. Pair this with host usbmon to establish whether IN requests
remain outstanding. Controlled fault injection can then validate handling of
allocation failure and combined interrupt flags. Increasing buffers or adding
controller restarts alone would not resolve the established diagnostic gaps.
