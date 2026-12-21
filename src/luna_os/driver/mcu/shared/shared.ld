/* SPDX-License-Identifier: Apache-2.0 */
SECTION_PROLOGUE(.luna_shared, ORIGIN(SRAMX) (NOLOAD),)
{
    KEEP(*(.luna_shared))
    __luna_shared_payload_end = .;
    /* Reserve the complete DT contract, including growth space. */
    . = ORIGIN(SRAMX) + 0x8000;
} GROUP_LINK_IN(SRAMX)
ASSERT(__luna_shared_payload_end - ORIGIN(SRAMX) <= 0x8000,
       "Luna shared payload exceeds 32 KiB")
