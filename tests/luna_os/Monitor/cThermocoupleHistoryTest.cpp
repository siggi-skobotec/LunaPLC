// SPDX-License-Identifier: Apache-2.0
#include "apps/L260007_V40/MCXA156_0/C0_M33F/cThermocoupleHistory.hpp"
#include <cassert>
#include <cmath>
int main() {
    nsThermocouple::History history;
    for (unsigned s=1;s<=1810;++s) history.sample(s, 320+s*.001, 25, true);
    assert(history.next==1);
    assert(history.records[0].end==1810);
    assert(history.records[1].end==20);
    const auto& r=history.records[0];
    assert(r.count==10);
    double mean=0, cov=0, variance=0;
    for(unsigned i=0;i<10;++i) mean+=nsThermocouple::temperature(320+(1801+i)*.001,25,274)/10;
    for(unsigned i=0;i<10;++i) {
        const double delta=nsThermocouple::temperature(320+(1801+i)*.001,25,274)-mean;
        cov+=(i-4.5)*delta; variance+=delta*delta;
    }
    assert(std::abs(mean-r.a)<1e-10);
    assert(std::abs(cov-r.ta)<1e-10);
    assert(std::abs(variance-r.aa)<1e-10);
    history.sample(1811,320,25,false);
    assert(history.live.count==0);
    for(unsigned s=1812;s<=1820;++s)history.sample(s,320,25,true);
    assert(history.next==1); // incomplete bucket never fills a missing second
    history.sample(1830,320,25,true);
    assert(history.next==1);
}
