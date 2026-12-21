/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "journal.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Zephyr flash adapter for the generic journal. One maintenance owner must
 * serialize calls. Setup/SAFE/boot context only, never ISR or cyclic callback.
 * Component IDs follow MCUboot's configured primary/secondary slot pairs. */
int luna_tx_read(struct luna_update_record *);
int luna_tx_append(struct luna_update_record *);
/* Explicit baseline initialization is permitted only after boot verified a
 * coherent, non-pending primary set. It erases the journal, never image slots. */
int luna_tx_initialize(struct luna_update_record *);
int luna_tx_area_id(unsigned image, int secondary);
int luna_tx_image_hash(unsigned image, int secondary, uint32_t offset,
                       uint32_t size, uint8_t hash[32]);
int luna_tx_image_size(unsigned image, int secondary, uint32_t offset, uint32_t *size);
/* Primary set comparisons use whole signed files, excluding swap trailers. */
int luna_tx_matches(const struct luna_update_record *, int new_images);
#ifdef __cplusplus
}
#endif
