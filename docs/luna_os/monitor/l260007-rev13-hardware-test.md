# L260007 revision 13 hardware smoke test

Date: 2026-09-08. This is a smoke test, not full interface or safety qualification.

## Target and provisioning

- Board: L260007_V40, MCXA156_0 / C0_M33F.
- MCU serial: `7F9CAC3B9D6EC7AFB8500B97EA0C02AA`.
- MCU-Link probe: `I3O0AJVK1NDQQ`, probe #1.
- Existing physical UART monitor: `/dev/ttyUSB0`, 115200 baud, HTTP port 8080.
- Previous application: `0.1.1+11`; flashed application: `0.1.1+13`,
  build `Sep 8 2026 15:25:09`.
- Both MCUboot and signed application were programmed successfully using
  `.venv/bin/python -m west flash -d build --no-rebuild` from the workspace.
  The normal offline Luna launcher stopped before flashing because the
  requirements fingerprint had changed; no dependency state was bypassed or
  modified. The existing environment could execute west and image inspection.
- Signed application BIN: 106307 bytes; SHA256
  `1ba4b7d83671d414fa00b38685e31e7afe5a2fc5715a220d161c703ee8d58368`.
  Host inspection verified its RSA signature using the target's public key.

## Observed results

- The existing monitor automatically reconnected after provisioning. Firmware
  revision and MCU serial matched the expected image and physical target.
- Live ADC/TMP117 readings, history, identity and runtime diagnostics arrived.
  No calibrated temperature reference was applied during this test.
- Electrical EEPROM zero remained `268.7093811035156 mV`, revision 1.
  Temperature offset reported `0 K`, revision 0; CAL remained off. No EEPROM
  write or calibration command was issued.
- A 120-second HTTP monitor test collected 120 samples: zero HTTP errors,
  unavailable samples, lost event records or connection-generation changes.
  Its health-counter aggregate was empty; it does not establish zero timing
  overruns. Separate diagnostic snapshots are the evidence for counters below.
- Before the explicit reset, at approximately 422 seconds uptime, there were
  two budget overruns, zero missed ticks, UART RX overruns, dropped FastRun
  invocations, phase overruns and dropped main frames. Heap free remained
  76348 / 83176 bytes. Watchdog was armed, with 4218 feeds and zero failures.
- Host parser counters reached two CRC errors and three oversize frames during
  the flash/start transition and had not increased at that later snapshot.
- The monitor was briefly stopped for exclusive raw UART capture. Probe #1
  asserted reset for 100 ms. The monitor was then restarted with its original
  arguments/environment and was verified online on port 8080.
- At the post-reset snapshot (~38 seconds), the same firmware/MCU and EEPROM
  values were present. Parser CRC/oversize/decode counters were all zero.
  Watchdog was armed with zero failures. One budget overrun was recorded,
  without missed ticks or dropped frames. These isolated overruns need further
  timing investigation; this report does not claim an overrun-free run.

## Bootloader capture

Observed directly on the physical UART:

```text
Booting MCUboot v2.4.0
LUNA BOOTLOADER v1 target=L260007_V40 mcu=MCXA156_0 core=C0_M33F
boot_validate_slot: slot 0
bootutil_verify_sig: RSA key_id 0
Left boot_go with success == 1
Bootloader chainload address offset: 0x10000
Jumping to the first image slot
MCUboot image confirmed
```

The boot log also reported 60 usable sectors in slot 0 versus 59 in slot 1
(`Non-optimal sector distribution`). This did not prevent normal boot, but slot
capacity and swap operation still require qualification before enabling uploads.
Some application startup text was duplicated/interleaved on the raw UART.
The cause was not isolated; runtime framed monitor traffic subsequently worked.
Wrong-signature/wrong-target rejection, interrupted swap recovery, watchdog
fault injection and SAFE transitions were not exercised on hardware.

## USB and repeat upload: blocked by missing implementation

Both generated images have `CONFIG_USB_DEVICE_STACK` and
`CONFIG_USB_DEVICE_STACK_NEXT` disabled. MCUboot also has
`CONFIG_MCUBOOT_SERIAL` disabled. No thermocouple USB CDC device enumerated.
The host's ttyACM0/ttyACM1 belong to MCU-Link, not the sensor USB connector.

There is consequently no bootloader upload channel to address. No firmware
bytes were sent to the debug monitor as a substitute, and no programmer flash
is counted as a bootloader upload. USB hardware functionality cannot be judged
from this disabled configuration. RS485/master communication was not tested
end-to-end either.

The real signed image passed the host compatibility preflight against matching
target metadata with the *same* current version `(0, 1, 1, 13)`, returning
`(True, 'compatible')`. Thus equal versions are allowed by that policy, but
same-version transfer, activation and interrupted-transfer repair remain
untested until the recovery transport is implemented.
