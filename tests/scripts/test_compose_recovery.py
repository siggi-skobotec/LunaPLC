# SPDX-License-Identifier: Apache-2.0
import importlib.util
from pathlib import Path
import unittest

path = Path(__file__).resolve().parents[2] / 'src/apps/L260009_V10/linux/l260009-compose-supervised.py'
spec = importlib.util.spec_from_file_location('recovery', path)
recovery = importlib.util.module_from_spec(spec)
spec.loader.exec_module(recovery)


class RecoveryTest(unittest.TestCase):
    def container(self, old, project='torizon'):
        return {'Config': {'Labels': {'com.docker.compose.project': project,
                'com.docker.compose.service': 'db'}},
                'NetworkSettings': {'Networks': {'torizon_kwk-network': {'NetworkID': old}}}}

    def check(self, old, networks, project='torizon'):
        return recovery.stale_services([self.container(old, project)], networks,
                                       {'db': {'torizon_kwk-network'}})

    def test_changed_id(self):
        self.assertEqual(self.check('old', {'torizon_kwk-network': 'new'}), ['db'])

    def test_missing_network(self):
        self.assertEqual(self.check('old', {}), ['db'])

    def test_valid(self):
        self.assertEqual(self.check('current', {'torizon_kwk-network': 'current'}), [])

    def test_unattached(self):
        self.assertEqual(self.check('', {}), [])

    def test_other_project(self):
        self.assertEqual(self.check('old', {}, 'other'), [])

    def test_health(self):
        c = self.container('ok')
        c['State'] = {'Running': True}
        self.assertEqual(recovery.ready_services([c]), {'db'})
        c['State']['Health'] = {'Status': 'starting'}
        self.assertEqual(recovery.ready_services([c]), set())
        c['State']['Health']['Status'] = 'healthy'
        self.assertEqual(recovery.ready_services([c]), {'db'})
        c['State']['Running'] = False
        self.assertEqual(recovery.ready_services([c]), set())
