// SPDX-License-Identifier: Apache-2.0
#include "../../../src/apps/L260007_V40/MCXA156_0/C0_M33F/cLaboratoryZero.hpp"
#include <cassert>
int main() {
    nsThermocouple::LaboratoryZero z;
    assert(!z.active());
    z.start(42, 7, 100);
    assert(!z.sample(100, 1999)); // pre-click sample/duplicates never count
    for (unsigned i=1; i<=10; ++i) {
        assert(z.sample(100+i, 250+i) == (i==10));
        assert(!z.sample(100+i, 1999));
    }
    assert(z.count==10 && z.mean==255.5);
    z.result=2;
    assert(!z.sample(111, 300));
    z.start(43, 7, 200); assert(!z.sample(202, 257)); assert(z.result==3);
    z.start(44, 7, 200); assert(!z.sample(201, NAN)); assert(z.result==3);
    z.start(45, 7, 200); z.abort(); assert(!z.sample(201, 257));
    z.start(46, 7, 200); assert(!z.sample(201, 2048)); assert(z.result==3);
}
