# L260007 revision 14 USB implementation and qualification

Date: 2026-09-08. Scope: L260007_V40 / MCXA156_0 / C0_M33F laboratory module.
This is implementation/smoke-test evidence, not production, EMC or safety certification.
The [protocol and configuration contract](usb-firmware-update.md) is authoritative.

## Delivered image and architecture

- Application version: **0.1.1+14**.
- Signed application BIN: `build/C0_M33F/zephyr/zephyr.signed.bin` in the workspace.
- File size: **158,871 bytes**.
- Complete-file SHA256:
  `52b0736bfa166c4a5e0f3e290bf706277a54f10ab26bfc67af3d1806732315ef`.
- MCU serial: `7F9CAC3B9D6EC7AFB8500B97EA0C02AA`.
- MCU-Link probe: `I3O0AJVK1NDQQ`.

The application exposes two independent USB CDC interfaces: Luna Debug and
Luna SMP Update. Updates use the running application, enter cyclic Shutdown,
write only the secondary slot after SAFE, and reset after activation checks.
MCUboot validates RSA-2048/PSS signatures and the hardware/layout class before
activation. It has no serial/USB upload or recovery service. Broken application
or bootloader recovery remains MCU-Link; no ROM secure-boot fuse provisioning
or locked-debug security boundary is claimed.

The physical debug UART remains usable. The first monitor owns the debug lease;
the other continues heartbeats with the occupied flag. The default excludes
concurrent command processing. Optional multi-monitor mode is not hardware-load
qualified by this report.

## Resources and partitioning

| Image | Linked flash | Statically accounted RAM |
| --- | ---: | ---: |
| MCUboot | 47,444 B / 64 KiB | 21,840 B / 120 KiB |
| Application | 158,208 B / 482,992 B linker region | 70,904 B / 120 KiB |

The existing **64 KiB boot + 480 KiB primary + 480 KiB secondary** layout remains
unchanged. The update channel conservatively accepts at most **475,136 bytes**,
reserving complete first/last erase sectors. No repartitioning was necessary.
The final running monitor reported 39,308 B free image heap out of 51,760 B;
this heap report is not total SRAM or a thread-stack watermark measurement.

## Hardware checks performed

1. Full MCUboot/application provisioning through MCU-Link succeeded. Both USB
   CDC interfaces enumerated and answered their respective protocols.
2. Physical UART and USB monitor ran simultaneously. The non-owner displayed
   occupied; pausing the UART monitor allowed USB to acquire the lease and read
   firmware/MCU identity and live thermocouple measurements. Resuming the UART
   monitor after releasing USB returned ownership correctly.
3. Application-side USB updates succeeded, including **two consecutive installs
   of the exact final BIN listed above**. Both transferred the entire file,
   passed activation, restarted, and were verified against the active, confirmed
   native image hash. Equal version numbers alone were not treated as success.
4. Native image state-write and erase requests were denied before preparation.
   Prepare with a wrong MCU serial was denied without leaving MainLoop. Subsequent
   status requests still worked, verifying that rejected commands released the gate.
5. An update was interrupted after 1,024 bytes. With the periodic-timer correction,
   the PLC clock and completed-cycle watchdog feeding continued throughout SAFE.
   Status polling did not extend the inactivity deadline. The old confirmed image
   was observed running again after **61.5 s** including reset/boot/poll latency;
   HWINFO reported **software reset**, not watchdog reset. Its active hash matched
   the pre-test image. This test followed the timer fix; later changes only adjusted
   debug reception/budgets and configuration defaults.
6. A 30-second USB debug load test sent maximum-size, unknown-process packets
   (no application/output/EEPROM commands), increasing offered load above the
   receive budget for the final five seconds. The final image test sent **811**
   packets with zero host CRC/oversize errors and no reset. PLC time advanced
   30,088 ms and watchdog feeds increased by 301; sampled missed-tick and callback
   overrun counters did not increase during this test. Overflow/backpressure is
   allowed to discard such unsupported
   traffic, not allocate unbounded memory or starve cyclic execution.
7. EEPROM electrical zero remained **268.7093811035156 mV, revision 1**. Temperature
   offset remained **0 K, revision 0**. CAL was off at handoff. No calibration or
   offset writes were issued by these tests.

After the final repeat installation, a normal UART observation at approximately
116 seconds uptime showed no FATAL/restarts, zero extended Main cycles, zero
dropped Main frames, zero UART overruns and zero host CRC/decode errors. Two
lifetime missed FastRun ticks and two callback-budget excursions were present;
this is **not** a claim of zero timing excursions during startup or flash access.
Average CPU usage was approximately 13%.
At handoff the same boot session was still online with zero FATAL/restarts,
zero parser errors and zero extended/dropped Main cycles. The lifetime missed
tick count remained 2; callback-budget excursions had increased to 19. Thus
occasional callback timing warnings remain and must not be reported as an
overrun-free qualification. A runtime sample identified an application callback
excursion around 1.2 ms; the 30-second USB stress sample itself added none.

## Defects found and corrected during integration

- The local native CDC driver contained byte-level informational logging. Routing
  these logs back through USB caused excessive traffic and could create feedback.
  Conditional transport log levels now suppress that path.
- Cooperative USB CDC processing preempted the priority-0 PLC thread and inflated
  callback runtimes. CDC/system work now uses preemptible priority 5, UDC work 4,
  SMP work 10. Core and Runtime publish at most one frame per callback, with a
  separate peer heartbeat entry and incremental per-byte receive CRC.
- Intermediate tests included a cycle-loss FATAL and early watchdog resets. The
  latter were traced conclusively: IRQ-masked ROM flash operations caused absolute
  CTIMER rearming behind the current count. `plc_ms` and watchdog feeds froze while
  Zephyr uptime and SMP continued. Hardware periodic CTIMER reload fixes this;
  no ticks are reconstructed or replayed into the PLC clock.
- Native image checking can acknowledge the entire existing secondary image
  without rewriting it and without the normal completion hook. That shortcut is
  disabled. The activation gate instead uses Zephyr's bounded-buffer flash SHA256
  checker before MCUboot's independent class/signature validation.
- Host SMP parsing now retains partial lines across short read timeouts and
  rejects oversized unterminated lines deterministically.

## Automated checks

- Full L260007 Sysbuild (application + MCUboot): passed.
- Separate application build with USB service and update disabled: passed.
- C++ `luna_monitor_test` and `luna_operating_program_test`: passed, including
  exclusive peer ownership and maximum-size fragmented CRC/recovery checks.
- Python firmware image/update/actor tests: **17 passed**.
- Python monitor API/web/browser-language tests: **22 passed**.
- Python thermocouple tests, including graph/layout checks: **24 passed**.
- Host environment used Python 3.14, cbor2 6.1.4 and cryptography 46.0.7.
- Public `luna.py --offline --no-update-check update ...` preview against the
  live MCU passed, including workspace-relative image/key paths. Dependency
  bootstrap was refreshed using already installed packages with pip index access
  disabled; no Internet access is needed for subsequent operation.
- `git diff --check`: passed.

Other MCU applications were built during the earlier lifecycle integration;
they were not rebuilt or flashed as part of this final USB qualification. The
known obsolete C++ thermocouple-monitor calibration fixture is still not counted
as passing; see the implementation ledger. Native SDK/compiler warnings unrelated
to these changes remain (including existing float/double promotion warnings).

## Operation and remaining limits

The loopback web monitor remains on `http://127.0.0.1:8080`, physical debug
`/dev/ttyUSB0`, with the dedicated USB update port configured. The new page accepts
a signed application BIN, displays target/version comparisons and requires a
separate start confirmation. Do not upload ELF, merged factory HEX or a bootloader
image. Use stable serial-by-id paths; on the tested module USB debug is interface
`if00`, SMP update `if02`. Native USB serial spelling differs from the Luna MCU
serial's word-byte ordering; target checks use the Luna identity from SMP.

Remaining qualification: long-duration/unplug/replug testing, actual power loss
during swap/confirmation, wrong-signature/class injection on hardware, maximum
image size and stack high-water measurements. SAFE still experiences the native
flash driver's interrupt-masked stalls and is not a blanket hard-realtime guarantee.
Integration into other boards requires their own flash, reset and host-supervision
audit. The configured `ffff:2607` USB identity is an **unassigned laboratory
placeholder**, not an approved VID/PID for customer distribution.
