# L260007_V40 MCUboot development key

## Current rule

`l260007_v40-dev-rsa-2048.pem` is the RSA-2048 private development signing key
for this board project. `l260007_v40-dev-rsa-2048-public.pem` is its exported
public key. The private file remains local at this documented laboratory path
and is ignored by Git. The public verification key may be versioned. Neither
the key nor its identity was rotated for the USB update work.

Sysbuild provides the private key to the standard Zephyr MCUboot signing flow.
Zephyr's imgtool signs the application and MCUboot generates and compiles its
verification data from the same key. The public PEM is retained for inspection
and external tooling; the bootloader consumes the generated C representation.

## Reason

Using one project-owned key source prevents a bootloader/application key
mismatch while keeping all signing and verification steps in the standard
Zephyr/MCUboot build path.

## Future direction

Replace this development key and its Sysbuild setting if the firmware later
receives production key-management requirements. No flash-layout or LunaOS
change is required for that replacement, but deployed bootloaders must also
receive matching verification keys through a deliberate provisioning operation.
Do not silently generate a new key when the local file is missing: it would
produce images incompatible with already provisioned bootloaders.
