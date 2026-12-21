// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
struct i2c_dt_spec {};
inline bool i2c_is_ready_dt(const i2c_dt_spec*) { return true; }
int i2c_burst_read_dt(const i2c_dt_spec*, uint8_t, uint8_t*, size_t);
int i2c_reg_read_byte_dt(const i2c_dt_spec*, uint8_t, uint8_t*);
int i2c_reg_write_byte_dt(const i2c_dt_spec*, uint8_t, uint8_t);
int i2c_write_dt(const i2c_dt_spec*, const uint8_t*, size_t);
