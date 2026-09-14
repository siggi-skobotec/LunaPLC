// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <sys/types.h>
struct device { bool ready = true; };
inline bool device_is_ready(const device* dev) { return dev && dev->ready; }
int eeprom_read(const device*, off_t, void*, std::size_t);
int eeprom_write(const device*, off_t, const void*, std::size_t);
