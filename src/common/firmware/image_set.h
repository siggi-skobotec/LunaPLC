/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#ifndef LUNA_IMAGE_SET_H
#define LUNA_IMAGE_SET_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Read the protected 32-byte ASCII-hex cohort (TLV 0xa1) from an MCUboot
 * image. Bounded to 4096 protected bytes / 64 entries. This only parses;
 * the caller must independently authenticate the entire image before trusting
 * the result. Setup/maintenance only, no allocation, no writes. */
int luna_image_cohort(int (*read)(void *, uint32_t, void *, size_t), void *context,
                      uint32_t capacity, uint8_t cohort[32]);
/* Same bounds/authentication contract. Returns a positive field length or -1
 * for a missing/duplicate/malformed field, I/O error or insufficient capacity. */
int luna_image_field(int (*read)(void *, uint32_t, void *, size_t), void *context,
                     uint32_t capacity, uint16_t tag, void *output, size_t output_capacity);
#ifdef __cplusplus
}
#endif
#endif
