/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "journal.h"
#include <array>
#include <cassert>
#include <cstring>
#include <algorithm>

struct Flash {
    std::array<uint8_t, 4096> bytes;
    int writes_left = -1;
    size_t granule = 16;
    Flash() { bytes.fill(0xff); }
    static int read(void* ctx, uint32_t off, void* out, size_t n) {
        auto& f = *static_cast<Flash*>(ctx);
        assert(off + n <= f.bytes.size());
        memcpy(out, f.bytes.data() + off, n); return 0;
    }
    bool step() { return writes_left < 0 || writes_left-- > 0; }
    static int write(void* ctx, uint32_t off, const void* in, size_t n) {
        auto& f = *static_cast<Flash*>(ctx);
        assert(off % 16 == 0 && n % 16 == 0 && off + n <= f.bytes.size());
        const auto* p = static_cast<const uint8_t*>(in);
        for (size_t j = 0; j < n; j += f.granule) {
            if (!f.step()) return -1;
            for (size_t i = 0; i < f.granule; ++i) {
                assert(f.bytes[off + j + i] == 0xff);
                f.bytes[off + j + i] &= p[j + i];
            }
        }
        return 0;
    }
    static int erase(void* ctx, uint32_t off, size_t n) {
        auto& f = *static_cast<Flash*>(ctx);
        assert(off % 2048 == 0 && n == 2048);
        // Interruptible erase: preserve newest bank even if the other is torn.
        for (size_t j = 0; j < n; j += f.granule) {
            if (!f.step()) return -1;
            std::fill_n(f.bytes.begin() + off + j, f.granule, 0xff);
        }
        return 0;
    }
    luna_journal_io io() { return {this, 2048, read, write, erase}; }
};
luna_update_record record(unsigned n) {
    luna_update_record r{}; r.state = LUNA_UPDATE_PREPARED; r.count = n;
    for (unsigned i = 0; i < n; ++i) {
        r.images[i].old_size = 100 + i; r.images[i].new_size = 200 + i;
        memset(r.images[i].old_hash, i, 32); memset(r.images[i].new_hash, i + 10, 32);
    }
    return r;
}
int main() {
    for (unsigned n : {1U, 2U, 3U, 8U}) {
        Flash f; auto io = f.io(); auto r = record(n); luna_update_record out{};
        assert(luna_journal_read(&io, &out) == 1);
        assert(luna_journal_append(&io, &r) == 0);
        assert(luna_journal_read(&io, &out) == 0 && out.sequence == 1 && out.count == n);
        assert(!memcmp(out.images, r.images, sizeof(r.images)));
        for (int round = 0; round < 12; ++round) {
            // Every aligned power-loss point, including a torn bank erase.
            for (int cut = 0; cut < 194; ++cut) {
                Flash copy = f; copy.writes_left = cut; auto copy_io = copy.io();
                auto next = r; next.state = LUNA_UPDATE_ACCEPTED;
                const int result = luna_journal_append(&copy_io, &next);
                assert(luna_journal_read(&copy_io, &out) == 0);
                assert(out.sequence == r.sequence || out.sequence == r.sequence + 1);
                if (result == 0) assert(out.sequence == r.sequence + 1);
                copy.writes_left = -1;
                assert(luna_journal_append(&copy_io, &next) == 0);
                assert(luna_journal_read(&copy_io, &out) == 0 && out.state == LUNA_UPDATE_ACCEPTED);
            }
            assert(luna_journal_append(&io, &r) == 0);
        }
    }
    // Also interrupt inside a hardware write unit, including the commit word.
    // Byte-array model only: physical Flash ECC behaviour needs hardware tests.
    for (unsigned existing : {1U, 2U}) {
        Flash baseline; auto io = baseline.io(); auto r = record(2);
        for (unsigned i = 0; i < existing; ++i) assert(luna_journal_append(&io, &r) == 0);
        const unsigned operations = existing == 1 ? 1024 : 3072;
        for (unsigned cut = 0; cut <= operations; ++cut) {
            Flash copy = baseline; copy.granule = 1; copy.writes_left = cut;
            auto copy_io = copy.io(); auto next = r; luna_update_record out{};
            next.state = LUNA_UPDATE_ACCEPTED;
            (void)luna_journal_append(&copy_io, &next);
            assert(luna_journal_read(&copy_io, &out) == 0);
            assert(out.sequence == r.sequence || out.sequence == r.sequence + 1);
            copy.writes_left = -1;
            assert(luna_journal_append(&copy_io, &next) == 0);
        }
    }
    Flash f; auto io = f.io(); auto r = record(1); luna_update_record out{};
    r.count = 9; assert(luna_journal_append(&io, &r) == -1);
    r = record(1); f.writes_left = 1;
    assert(luna_journal_append(&io, &r) == -1);
    assert(luna_journal_read(&io, &out) == -1); // No committed baseline.
    return 0;
}
