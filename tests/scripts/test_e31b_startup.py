# SPDX-FileCopyrightText: 2026 SkoBoTec UG
# SPDX-License-Identifier: Apache-2.0
"""Execute the actual app startup method with host-side power/sensor doubles.

The E31B app cannot be included in a host build (Zephyr/board dependencies).
Extract its unchanged state declarations and method, not a copy of the policy.
"""

import pathlib
import shutil
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
APP = ROOT / "src/apps/L260009_V10/MCXE31B_0/C0_M7F/app.cpp"


class PairStartupTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which("c++"), "host C++ compiler required")
    def test_actual_startup_policy(self):
        app = APP.read_text()
        state = app.split("\tstatic constexpr uint8_t first_port", 1)[1]
        state = "static constexpr uint8_t first_port" + state.split(
            "\tstd::array<bool, 8U> dewpoint_override_enabled_", 1
        )[0]
        method = app.split("\tvoid processStartup(", 1)[1]
        method = "void processStartup(" + method.split("\n\tbool monitorSnapshot(", 1)[0]
        source = r'''
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>
namespace nsLunaPLC::nsDevice {
enum class ecBtt6030OutputState { disabled, enabled };
}
using State = nsLunaPLC::nsDevice::ecBtt6030OutputState;
struct Power {
    struct Snapshot { State requested_output = State::disabled; } channels[2];
    Snapshot snapshot(unsigned channel) const { return channels[channel]; }
};
struct Sensor {
    unsigned requests = 0;
    void requestDewPointRelease(bool enabled) { assert(enabled); ++requests; }
};
struct App {
''' + state + r'''
    std::array<Power, 4> btt6030_{};
    std::array<Sensor, 8> nox_sensors_{};
    std::vector<unsigned> attempts;
    unsigned failed_port = 0;
    static unsigned portIndex(unsigned p) { return p - 2; }
    static unsigned deviceIndexForPort(unsigned p) { return (p - 2) / 2; }
    static unsigned channelForPort(unsigned p) { return (p - 2) % 2; }
    static bool deadlineReached(uint32_t now, uint32_t deadline) {
        return static_cast<int32_t>(now - deadline) >= 0;
    }
    bool setPortPower(unsigned p, State state) {
        attempts.push_back(p);
        if (p == failed_port) { return false; }
        btt6030_[deviceIndexForPort(p)].channels[channelForPort(p)].requested_output = state;
        return true;
    }
''' + method + r'''
};
int main() {
    App normal;
    normal.processStartup(0);
    normal.processStartup(9999);
    assert(normal.attempts.empty());
    for (unsigned pair = 0; pair < 4; ++pair) {
        normal.processStartup((pair + 1) * 10000);
        assert(normal.attempts.size() == (pair + 1) * 2);
        assert(normal.attempts[pair * 2] == 2 + pair * 2);
        assert(normal.attempts[pair * 2 + 1] == 3 + pair * 2);
        normal.processStartup((pair + 1) * 10000 + 1);
        assert(normal.attempts.size() == (pair + 1) * 2);
        for (auto& s : normal.nox_sensors_) { assert(s.requests == 0); }
    }
    normal.processStartup(49999);
    for (auto& s : normal.nox_sensors_) { assert(s.requests == 0); }
    normal.processStartup(50000);
    normal.processStartup(60000);
    for (auto& s : normal.nox_sensors_) { assert(s.requests == 1); }
    assert(normal.attempts.size() == 8);

    // Independent manual OFF / already-ON handling, including a whole skipped pair.
    App manual;
    manual.manual_off_latched_[0] = true;
    manual.manual_off_latched_[4] = true;
    manual.manual_off_latched_[5] = true;
    manual.btt6030_[1].channels[1].requested_output = State::enabled;
    for (unsigned now = 0; now <= 50000; now += 10000) { manual.processStartup(now); }
    assert((manual.attempts == std::vector<unsigned>{3, 4, 8, 9}));

    // A failed first GPIO never suppresses the partner or retries without consent.
    App failure;
    failure.failed_port = 2;
    failure.processStartup(0);
    failure.processStartup(10000);
    failure.processStartup(10001);
    assert((failure.attempts == std::vector<unsigned>{2, 3}));

    // Delayed work does not compress pair spacing or catch up multiple pairs.
    App delayed;
    delayed.processStartup(0);
    delayed.processStartup(35000);
    delayed.processStartup(35001);
    delayed.processStartup(44999);
    assert(delayed.attempts.size() == 2);
    delayed.processStartup(45000);
    assert(delayed.attempts.size() == 4);

    App wrap;
    constexpr uint32_t start = UINT32_MAX - 5000U;
    wrap.processStartup(start);
    wrap.processStartup(start + 9999U);
    assert(wrap.attempts.empty());
    wrap.processStartup(start + 10000U);
    assert((wrap.attempts == std::vector<unsigned>{2, 3}));
}
'''
        with tempfile.TemporaryDirectory(prefix="luna-startup-test-") as directory:
            binary = pathlib.Path(directory) / "startup-test"
            subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                 "-x", "c++", "-", "-o", str(binary)],
                input=source, text=True, check=True, capture_output=True,
            )
            subprocess.run([str(binary)], check=True, capture_output=True)


if __name__ == "__main__":
    unittest.main()
