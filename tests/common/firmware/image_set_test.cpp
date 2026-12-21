/* Luna-PLC 0.1.3; SPDX-License-Identifier: Apache-2.0 */
#include "image_set.h"
#include <array>
#include <cassert>
#include <cstring>
struct Image {
    std::array<uint8_t, 256> bytes{};
    int fail = -1;
    static int read(void* ctx, uint32_t offset, void* out, size_t size) {
        auto& image = *static_cast<Image*>(ctx);
        assert(offset + size <= image.bytes.size());
        if (image.fail == 0) return -1;
        if (image.fail > 0) --image.fail;
        memcpy(out, image.bytes.data() + offset, size); return 0;
    }
    void put(unsigned at, uint32_t n, unsigned size) {
        for (unsigned i = 0; i < size; ++i) bytes[at + i] = n >> (i * 8);
    }
    Image() {
        put(0, 0x96f3b83d, 4); put(8, 32, 2); put(10, 40, 2); put(12, 32, 4);
        put(64, 0x6908, 2); put(66, 40, 2); put(68, 0xa1, 2); put(70, 32, 2);
        memcpy(bytes.data() + 72, "0123456789abcdef0123456789abcdef", 32);
    }
};
int main() {
    Image image; uint8_t cohort[32];
    assert(luna_image_cohort(Image::read, &image, image.bytes.size(), cohort) == 0);
    assert(!memcmp(cohort, image.bytes.data() + 72, 32));
    // The generic reader must enforce its output bound and uniqueness for
    // identity/CID fields as well as the cohort-specific wrapper.
    assert(luna_image_field(Image::read, &image, 256, 0xa1, cohort, 31) == -1);
    assert(luna_image_field(Image::read, &image, 256, 0x75, cohort, 32) == -1);
    auto cid = image;
    cid.put(68, 0x75, 2);
    cid.put(70, 16, 2);
    cid.put(10, 24, 2); cid.put(66, 24, 2);
    assert(luna_image_field(Image::read, &cid, 256, 0x75, cohort, 16) == 16);
    cid.put(10, 44, 2); cid.put(66, 44, 2);
    memcpy(cid.bytes.data() + 88, cid.bytes.data() + 68, 20);
    assert(luna_image_field(Image::read, &cid, 256, 0x75, cohort, 32) == -1);
    for (unsigned capacity = 0; capacity < 104; ++capacity)
        assert(luna_image_cohort(Image::read, &image, capacity, cohort) == -1);
    for (int failure = 0; failure < 4; ++failure) {
        auto copy = image; copy.fail = failure;
        assert(luna_image_cohort(Image::read, &copy, copy.bytes.size(), cohort) == -1);
    }
    for (const unsigned at : {0U, 8U, 10U, 12U, 64U, 66U, 68U, 70U, 72U}) {
        auto copy = image; copy.bytes[at] ^= 0xff;
        assert(luna_image_cohort(Image::read, &copy, copy.bytes.size(), cohort) == -1);
    }
    image.put(10, 76, 2); image.put(66, 76, 2);
    memcpy(image.bytes.data() + 104, image.bytes.data() + 68, 36);
    assert(luna_image_cohort(Image::read, &image, image.bytes.size(), cohort) == -1);
}
