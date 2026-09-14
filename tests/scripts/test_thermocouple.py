"""Offline numerical and bridge calibration tests; no serial hardware."""
import math
import struct
import time
import unittest
from pathlib import Path
from unittest.mock import patch
from scripts.luna.monitor_projects import l260007 as thermo_project
from scripts.luna.monitor_protocol import Parser, encode
from scripts.luna.monitor_projects.l260007 import Thermocouple, fit, value, FIELDS, APPLICATION_ID, POLL_SECONDS
from scripts.luna.commands.monitor import MonitorBridge


def record(end, samples):
    n = len(samples)
    signals, boards = zip(*samples)
    a = [board + ((s - 274) / 30) * (19.542 - .1652 * ((s - 274) / 30)) for s, board in samples]
    b = [-(19.542 - .3304 * ((s - 274) / 30)) / 30 for s, board in samples]
    ma, mb = sum(a) / n, sum(b) / n
    return dict(end=end, count=n, signal=sum(signals)/n, board=sum(boards)/n, a=ma, b=mb,
                aa=sum((v-ma)**2 for v in a), bb=sum((v-mb)**2 for v in b),
                ab=sum((v-ma)*(w-mb) for v,w in zip(a,b)),
                ta=sum((i-(n-1)/2)*(v-ma) for i,v in enumerate(a)),
                tb=sum((i-(n-1)/2)*(v-mb) for i,v in enumerate(b)))


def wire(r):
    return struct.pack('<II9d', r['end'], r['count'], *(r[f] for f in FIELDS))


class ThermocoupleTests(unittest.TestCase):
    def test_manual_cal_requires_new_firmware_and_never_changes_zero(self):
        t = Thermocouple()
        with self.assertRaises(RuntimeError):
            t.prepare_cal(True, True)
        t.accept(5, struct.pack('<fIIII', 274, 7, 0, 0, 10))
        t.accept(6, struct.pack('<IIIIf', 10, 0, 0, 0, 260.25))
        t.live[10] = record(10, [(320, 25)])
        payload = t.prepare_cal(True, True)
        request, enabled = struct.unpack('<IB', payload)
        self.assertEqual(enabled, 1)
        self.assertFalse(t.snapshot(True)['fit']['stable'])
        t.accept(6, struct.pack('<IIIIf', 11, 1, 1, request, 257.1))
        self.assertFalse(t.live)
        self.assertIsNone(t.cal_pending)
        self.assertEqual(t.settings['zero_mv'], 274)
        self.assertEqual(t.settings['revision'], 7)
        self.assertTrue(t.snapshot(True)['cal']['enabled'])
        with self.assertRaises(ValueError):
            t.prepare_cal(1, True)
        with self.assertRaises(RuntimeError):
            t.prepare_cal(False, False)
        t.cal_received = 0
        with self.assertRaises(RuntimeError):
            t.prepare_cal(False, True)

    def test_cal_nan_voltage_and_pending_timeout(self):
        t = Thermocouple()
        t.accept(6, struct.pack('<IIIIf', 10, 0, 0, 0, float('nan')))
        self.assertIsNone(t.snapshot(True)['cal']['voltage_mv'])
        t.prepare_cal(True, True)
        t.cal_pending['started'] -= 6
        self.assertTrue(t.snapshot(True)['cal_timeout'])
        self.assertIsNone(t.cal_pending)

    def test_lab_zero_requires_ready_cal_and_reports_confirmed_result(self):
        model = Thermocouple()
        with self.assertRaises(RuntimeError): model.prepare_zero(True)
        model.accept(5, struct.pack('<fIIII', 274, 7, 0, 0, 10))
        model.accept(6, struct.pack('<IIIIf', 10, 1, 1, 123, 257))
        model.accept(7, struct.pack('<IIIIIf', 0, 0, 0, 10, 0, float('nan')))
        with self.assertRaises(RuntimeError): model.prepare_zero(True)
        model.accept(7, struct.pack('<IIIIIf', 0, 0, 0, 10, 1, float('nan')))
        revision, cal, request = struct.unpack('<III', model.prepare_zero(True))
        self.assertEqual((revision, cal), (7, 123))
        self.assertFalse(model.snapshot(True)['can_write_zero'])
        model.accept(7, struct.pack('<IIIIIf', request, 1, 5, 10, 0, 257))
        self.assertEqual(model.snapshot(True)['lab']['count'], 5)
        self.assertEqual(model.settings['zero_mv'], 274)
        # CAL OFF remains available to abort even while collection is pending.
        self.assertEqual(struct.unpack('<IB', model.prepare_cal(False, True))[1], 0)
        model.accept(5, struct.pack('<fIIII', 257, 8, 1, request, 10))
        model.accept(7, struct.pack('<IIIIIf', request, 2, 10, 10, 1, 257))
        self.assertIsNone(model.pending)
        self.assertEqual(model.previous_zero, 274)
        self.assertEqual(model.settings['zero_mv'], 257)

    def test_old_calibration_endpoints_removed_and_stale_lab_rejected(self):
        bridge = MonitorBridge(None, 'unused', 115200)
        for action in ('preview', 'save'):
            with self.assertRaises(ValueError): bridge.thermocouple_command(action, {})
        self.assertFalse(hasattr(Thermocouple(), 'preview'))
        self.assertFalse(hasattr(Thermocouple(), 'prepare_save'))
        model = Thermocouple()
        model.accept(5, struct.pack('<fIIII', 274, 0, 0, 0, 10))
        model.accept(6, struct.pack('<IIIIf', 10, 1, 1, 1, 257))
        model.accept(7, struct.pack('<IIIIIf', 0, 0, 0, 10, 1, float('nan')))
        model.lab_received = 0
        with self.assertRaises(RuntimeError): model.prepare_zero(True)

    def setUp(self):
        # Retain coverage of the normal 3-minute policy for later restoration.
        window = patch.object(thermo_project, 'OBSERVATION_SECONDS', 180)
        window.start()
        self.addCleanup(window.stop)

    def test_real_serial_loop_collects_complete_live_window(self):
        def run(period):
            bridge = MonitorBridge(None, 'SIMULATED', 115200)
            bridge.application_id = APPLICATION_ID
            bridge.compatible = True
            bridge.target_session = 1
            bridge.state['connection'] = {'state': 'online', 'reason': 'simulation'}
            bridge.state['manifest'] = [{'id': 128, 'capabilities': 0x47}]

            class Port:
                now = 1.0
                passes = 0
                incoming = b''
                parser = Parser()

                @property
                def in_waiting(self):
                    return len(self.incoming)

                def read(self, size):
                    self.passes += 1
                    self.now += .02 + .001 * (self.passes % 7)
                    bridge.last_rx = self.now
                    if self.now >= 601:
                        bridge.stop_event.set()
                    data, self.incoming = self.incoming[:size], self.incoming[size:]
                    return data

                def write(self, data):
                    for frame in self.parser.feed(data):
                        if frame.process == 128 and frame.sub_id == 2:
                            second = int(self.now)
                            self.incoming += encode(128, 1, 0, wire(record(second, [(320, 25)])))
                            self.incoming += encode(128, 5, 0, struct.pack('<fIIII', 274, 0, 0, 0, second))

            port = Port()
            with patch('time.monotonic', side_effect=lambda: port.now), patch.object(thermo_project, 'POLL_SECONDS', period):
                bridge._serial_loop(port)
                return bridge.thermocouple.snapshot(True)

        self.assertFalse(run(1.0)['fit']['stable'])
        fixed = run(POLL_SECONDS)
        self.assertEqual(fixed['fit']['seconds'], 180)
        self.assertTrue(fixed['fit']['stable'])

    def test_polling_margin_prevents_permanent_live_window_gaps(self):
        def acquire(period):
            model = Thermocouple()
            elapsed = 1.0
            replies = 0
            while elapsed < 601:
                second = int(elapsed)
                model.accept(1, wire(record(second, [(320, 25)])))
                replies += 1
                # The serial loop schedules from 'now', including its latency.
                elapsed += period + .01
            model.accept(5, struct.pack('<fIIII', 274, 0, 0, 0, second))
            return model, replies

        old, _ = acquire(1.0)
        self.assertLess(old.snapshot(True)['fit']['seconds'], 180)
        self.assertFalse(old.snapshot(True)['fit']['stable'])
        model, replies = acquire(POLL_SECONDS)
        state = model.snapshot(True)
        self.assertEqual(state['fit']['seconds'], 180)
        self.assertTrue(state['fit']['stable'])
        self.assertLess(len(model.live), replies)  # duplicates never add weight
        self.assertEqual(model.history, {})  # no historical gap filling
        self.assertAlmostEqual(state['fit']['noise_c'], 0)
        self.assertAlmostEqual(state['fit']['drift_c'], 0)

    def test_firmware_has_explicit_luna_entrypoint(self):
        # Zephyr supplies a weak empty main, so a missing entrypoint still links.
        app = Path(__file__).resolve().parents[2] / 'src/apps/L260007_V40/MCXA156_0/C0_M33F/app.cpp'
        self.assertRegex(app.read_text(), r'int main\(\)\s*\{\s*LunaPLC_App\.start\(\);')

    def populated(self, drift=0):
        model = Thermocouple()
        for second in range(1, 601):
            model.accept(1, wire(record(second, [(320, 25+drift*second/180)])))
        model.accept(5, struct.pack('<fIIII', 274, 0, 0, 0, 600))
        return model

    def test_exact_fit_and_noise_from_aggregates_under_changed_calibration(self):
        samples = [(320+.002*t+.2*math.sin(t), 25+.01*math.cos(t)) for t in range(600)]
        live = [record(t+1, [s]) for t,s in enumerate(samples)]
        history = [record(t+10, samples[t:t+10]) for t in range(0,600,10)]
        for zero in (270,274,300):
            a,b = fit(live,zero),fit(history,zero)
            for key in ('mean_c','noise_c','drift_c'):
                self.assertAlmostEqual(a[key],b[key],places=10)

    def test_drift_gate_and_isolated_outlier(self):
        self.assertTrue(self.populated(.49).snapshot(True)['fit']['stable'])
        self.assertFalse(self.populated(.51).snapshot(True)['fit']['stable'])
        model=self.populated()
        model.accept(1,wire(record(510,[(320,35)])))
        state=model.snapshot(True)
        self.assertTrue(state['fit']['stable'])
        self.assertGreater(state['fit']['noise_c'],.4)

    def test_noise_has_no_gate(self):
        model=self.populated()
        for t in range(1,601):
            model.accept(1,wire(record(t,[(320,25+(-1)**t)])))
        self.assertTrue(model.snapshot(True)['fit']['stable'])
        self.assertGreater(model.snapshot(True)['fit']['noise_c'],.99)

    def test_history_replaces_partial_live_without_double_counting(self):
        model=self.populated()
        for end in range(10,601,10):
            model.accept(3,wire(record(end,[(320,25)]*10)))
        del model.live[523]
        rows=model.records()
        self.assertEqual(sum(r['count'] for r in rows),600)
        self.assertTrue(fit(rows,274)['stable'])
        self.assertAlmostEqual(fit(rows,274)['noise_c'],0,places=10)
        self.assertFalse(model.snapshot(True)['fit']['stable'])

    def test_bridge_rejects_controller_commands_for_thermocouple(self):
        bridge=MonitorBridge(None,'unused',115200)
        bridge.application_id=APPLICATION_ID
        bridge.compatible=True
        with self.assertRaises(RuntimeError):bridge.enqueue(0x10,2)

    def test_history_cannot_supply_calibration_window(self):
        model=Thermocouple()
        for end in range(10,601,10):model.accept(3,wire(record(end,[(320,25)]*10)))
        model.accept(1,wire(record(601,[(320,25)])))
        model.accept(5,struct.pack('<fIIII',274,0,0,0,601))
        result=model.snapshot(True)
        self.assertEqual(result['fit']['seconds'],1)
        self.assertFalse(result['fit']['stable'])

    def test_exact_180_live_seconds_and_old_data_excluded(self):
        model=self.populated()
        model.live = {t:r for t,r in model.live.items() if t > 421}
        self.assertFalse(model.snapshot(True)['fit']['stable'])
        model.accept(1,wire(record(421,[(320,25)])))
        self.assertTrue(model.snapshot(True)['fit']['stable'])
        # Older outliers and conflicting historical means affect neither
        # calibration statistics nor the inverse.
        model.accept(1,wire(record(420,[(600,100)])))
        for end in range(430,601,10):
            model.accept(3,wire(record(end,[(600,100)]*10)))
        state=model.snapshot(True)
        self.assertEqual(state['fit']['seconds'],180)
        self.assertEqual(state['fit']['window_seconds'],180)
        self.assertAlmostEqual(state['fit']['drift_c'],0)
    def test_live_value_is_not_replaced_by_ten_second_mean(self):
        model=Thermocouple()
        model.accept(3,wire(record(600,[(320,25)]*10)))
        model.accept(1,wire(record(600,[(320,26)])))
        model.accept(5,struct.pack('<fIIII',274,0,0,0,600))
        state=model.snapshot(True)
        self.assertEqual(state['records'][-1]['board'],25)
        self.assertEqual(state['live_record']['board'],26)


class CalibrationWindowTests(unittest.TestCase):
    def test_observation_default_is_thirty_seconds(self):
        self.assertEqual(thermo_project.OBSERVATION_SECONDS, 30)

    def test_short_and_normal_windows_use_only_recent_live_data(self):
        for seconds in (10, 30, 180):
            for drift in (.49, .51):
                with self.subTest(seconds=seconds, drift=drift), patch.object(thermo_project, 'OBSERVATION_SECONDS', seconds):
                    model = Thermocouple()
                    for t in range(1, seconds + 1):
                        model.accept(1, wire(record(t, [(320, 25 + drift*t/seconds)])))
                        model.accept(5, struct.pack('<fIIII', 274, 0, 0, 0, t))
                        if t < seconds:
                            self.assertFalse(model.snapshot(True)['fit']['stable'])
                    state = model.snapshot(True)
                    self.assertEqual(state['fit']['seconds'], seconds)
                    self.assertAlmostEqual(state['fit']['drift_c'], drift)
                    self.assertEqual(state['fit']['stable'], drift < .5)


if __name__ == '__main__':unittest.main()
