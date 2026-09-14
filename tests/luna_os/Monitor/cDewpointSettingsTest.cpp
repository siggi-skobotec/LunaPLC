// SPDX-License-Identifier: Apache-2.0
#include "apps/L260009_V10/MCXE31B_0/C0_M7F/cDewpointSettings.hpp"
#include <array>
#include <cassert>
#include <cerrno>
#include <cstring>
#include <vector>
using nsL260009::cDewpointSettings;
namespace {
std::array<uint8_t, 128> memory;
std::vector<std::size_t> offsets;
int read_error, write_error;
bool corrupt;
uint32_t clock_us;
int read(std::size_t offset, void* data, std::size_t size) {
    clock_us += 500; if (read_error) { return read_error; }
    std::memcpy(data, memory.data() + offset, size); return 0;
}
int write(std::size_t offset, const void* data, std::size_t size) {
    clock_us += 5000; offsets.push_back(offset);
    if (write_error) { return write_error; }
    std::memcpy(memory.data() + offset, data, size);
    if (corrupt) { memory[offset] ^= 1; }
    return 0;
}
uint32_t now() { return clock_us; }
constexpr cDewpointSettings::Backend backend{read, write, now};
}
int main() {
    memory.fill(0xff);
    cDewpointSettings first;
    first.setup(backend, 0x12345678, true);
    assert(first.snapshot().persisted && first.snapshot().temperature_c == 140);
    assert((offsets == std::vector<std::size_t>{4, 0}));
    assert(memory[0] == 0x78 && memory[3] == 0x12 && memory[4] == 140 && memory[5] == 0);
    assert(first.snapshot().maximum_us == 11500);
    assert(first.save(140) && offsets.size() == 2); // no wear for unchanged value
    assert(first.save(30) && first.save(500));
    assert(memory[4] == 0xf4 && memory[5] == 1);
    cDewpointSettings reboot;
    reboot.setup(backend, 0x12345678, true);
    assert(reboot.snapshot().temperature_c == 500 && reboot.snapshot().writes == 0);
    const auto writes_before = offsets.size();
    assert(!reboot.save(29) && !reboot.save(501) && !reboot.save(-1));
    assert(offsets.size() == writes_before && reboot.snapshot().temperature_c == 500);
    assert(reboot.snapshot().persisted); // invalid input did not touch EEPROM
    write_error = -ETIMEDOUT;
    assert(!reboot.save(180) && reboot.snapshot().temperature_c == 500);
    assert(!reboot.snapshot().persisted && reboot.snapshot().error == -ETIMEDOUT);
    write_error = 0; corrupt = true;
    assert(!reboot.save(180) && reboot.snapshot().error == -EIO);
    corrupt = false;
    assert(reboot.save(180) && reboot.snapshot().persisted);
    read_error = -ETIMEDOUT;
    assert(!reboot.save(190) && reboot.snapshot().temperature_c == 180);
    assert(!reboot.snapshot().persisted); // write succeeded, read-back did not
    read_error = 0;
    cDewpointSettings replaced;
    replaced.setup(backend, 0x11223344, true);
    assert(replaced.snapshot().temperature_c == 140 && replaced.snapshot().writes == 2);
    memory[4] = 0; memory[5] = 0;
    cDewpointSettings invalid;
    invalid.setup(backend, 0x11223344, true);
    assert(invalid.snapshot().temperature_c == 140 && invalid.snapshot().writes == 1);
    read_error = -ENODEV;
    cDewpointSettings missing;
    missing.setup(backend, 0x11223344, true);
    assert(missing.snapshot().temperature_c == 140 && !missing.snapshot().persisted);
    assert(missing.snapshot().failures == 1 && missing.snapshot().writes == 0);
    read_error = 0;
    cDewpointSettings no_id;
    no_id.setup(backend, 0, false);
    assert(!no_id.save(150) && no_id.snapshot().writes == 0);
    // A failed marker must never be reported as committed.
    memory.fill(0xff); corrupt = true;
    cDewpointSettings failed_init;
    failed_init.setup(backend, 99, true);
    assert(!failed_init.snapshot().persisted && failed_init.snapshot().failures == 1);
    assert(failed_init.snapshot().writes == 1 && memory[0] == 0xff);
}
