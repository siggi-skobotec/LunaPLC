# Boot architecture

The accepted USB update extension and its implementation status are tracked in
[USB firmware update](monitor/usb-firmware-update.md). Generic cyclic stop
mechanisms live in cLuna; a target update adapter handles runtime upload and
flash/boot APIs. The bootloader remains a separate Sysbuild image. Shared Luna
tooling may inspect/sign metadata without moving boot policy into the runtime
core. L260007 now uses native protected image-class UUID validation; old images
without it require a matching provisioning/migration decision.

This document defines the boundary between a board project's boot chain and
the generic LunaOS runtime.

## Current rule

- A bootloader is a separate Zephyr/Sysbuild image. It is not a LunaOS runtime
  component.
- Flash partitions, image signing, MCUboot mode and boot diagnostics belong to
  the concrete board/project configuration.
- Generic LunaOS code must not include MCUboot headers, confirm images or know
  image offsets and partitions.
- If an MCUboot swap mode requires application confirmation, the concrete
  application confirms itself only after its own startup criterion has been
  reached.
- Boards use Zephyr's Devicetree code-partition and Sysbuild image propagation
  mechanisms. MCUboot performs the architecture-specific vector-table and
  stack-pointer handoff.
- Development keys may be stored in a concrete laboratory project when that
  project's security policy explicitly permits it. Key location and signing
  policy are project configuration, not LunaOS configuration. Production keys
  remain external unless a concrete product policy deliberately says otherwise.

## Reason

Boot media, reset vectors, recovery mechanisms and flash sector constraints are
MCU-specific. Keeping those details in board/project configuration allows
LunaOS to remain usable with direct boot, MCUboot or another vendor-supported
boot mechanism without conditional runtime dependencies.

## Future direction

Projects may add an update transport and production key provisioning when
their product requirements are defined. That does not change the LunaOS
boundary: image download and confirmation remain project services, while image
selection and chain-loading remain bootloader responsibilities.
