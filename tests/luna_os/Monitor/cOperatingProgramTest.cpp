// SPDX-License-Identifier: Apache-2.0
#include "luna_os/core/cOperatingProgram.hpp"
#include <cassert>
using namespace nsLunaPLC;
int main() {
    cOperatingProgram p;
    assert(p.state() == ecOperatingProgram::setup);
    p.beginCycle();
    assert(p.state() == ecOperatingProgram::main_loop);
    p.requestShutdown();
    p.beginCycle(); // cannot switch an active cycle
    assert(p.state() == ecOperatingProgram::main_loop);
    p.completeCycle();
    p.beginCycle();
    assert(p.state() == ecOperatingProgram::shutdown);
    // Arbitrarily long orderly shutdown is not a scheduler stall.
    for (unsigned i = 0; i < 400000; ++i) {
        p.reportResult(ecShutdownResult::in_progress);
        p.completeCycle(); p.requestShutdown(); p.beginCycle();
        assert(p.state() == ecOperatingProgram::shutdown);
    }
    p.reportResult(ecShutdownResult::complete);
    assert(p.state() == ecOperatingProgram::shutdown); // Output not completed
    p.requestEmergencyStop();
    p.completeCycle();
    assert(p.state() != ecOperatingProgram::safe);
    p.beginCycle();
    assert(p.state() == ecOperatingProgram::emergency_stop);
    p.requestShutdown(); p.requestEmergencyStop();
    p.reportResult(ecShutdownResult::complete);
    p.completeCycle();
    assert(p.state() == ecOperatingProgram::safe);
    p.beginCycle(); p.completeCycle();
    assert(p.state() == ecOperatingProgram::safe);

    cOperatingProgram early;
    early.requestShutdown(); early.requestEmergencyStop();
    assert(early.state() == ecOperatingProgram::setup);
    early.beginCycle();
    assert(early.state() == ecOperatingProgram::emergency_stop);
    early.reportResult(ecShutdownResult::failed);
    early.reportResult(ecShutdownResult::complete);
    early.completeCycle();
    assert(early.failed());
    assert(early.state() != ecOperatingProgram::safe);

    cOperatingProgram late;
    late.requestShutdown(); late.beginCycle();
    late.reportResult(ecShutdownResult::complete); late.completeCycle();
    assert(late.state() == ecOperatingProgram::safe);
    late.requestEmergencyStop(); late.beginCycle();
    assert(late.state() == ecOperatingProgram::emergency_stop);
    late.reportResult(static_cast<ecShutdownResult>(255));
    late.completeCycle();
    assert(late.failed() && late.state() != ecOperatingProgram::safe);
}
