"""Temperature correction is separate from raw records and electrical zero."""
import copy
import math
import struct
import unittest
from scripts.luna.monitor_projects.l260007 import Thermocouple
from scripts.luna.commands.monitor import MonitorBridge
from test_thermocouple import record, wire, APPLICATION_ID


def ready():
    t=Thermocouple()
    t.accept(5,struct.pack('<fIIII',274,3,0,0,20))
    t.accept(6,struct.pack('<IIIIf',20,0,0,0,320))
    t.accept(1,wire(record(20,[(320,25)])))
    t.accept(7,struct.pack('<IIIIIf',0,0,0,10,0,math.nan))
    t.accept(8,struct.pack('<fIIII',0,0,0,0,0))
    return t


class OffsetTests(unittest.TestCase):
    def test_default_legacy_and_validation(self):
        t=Thermocouple()
        self.assertEqual(t.snapshot(True)['offset_k'],0)
        self.assertFalse(t.snapshot(True)['can_write_offset'])
        for value in (True,False,'5',None,math.nan,math.inf,-20.01,20.01):
            with self.assertRaises(ValueError):t.prepare_offset(value,True,1)
        with self.assertRaises(RuntimeError):t.prepare_offset(0,True,1)

    def test_confirmation_preserves_raw_and_zero(self):
        t=ready();old=copy.deepcopy(t.snapshot(True))
        self.assertTrue(old['can_write_offset'])
        revision,request,v=struct.unpack('<IIf',t.prepare_offset(-5,True,42))
        self.assertEqual((revision,v),(0,-5))
        self.assertEqual(t.snapshot(True)['offset_k'],0)
        with self.assertRaises(RuntimeError):t.prepare_offset(-4,True,42)
        # An old host's reply cannot confirm this request.
        t.accept(8,struct.pack('<fIIII',0,0,2,request,43))
        self.assertIsNotNone(t.offset_pending)
        t.accept(8,struct.pack('<fIIII',-5,1,1,request,42))
        new=t.snapshot(True)
        self.assertIsNone(t.offset_pending)
        self.assertEqual(new['offset_message'],'offset_saved')
        self.assertEqual(new['offset_k'],-5)
        self.assertEqual(new['records'],old['records'])
        self.assertEqual(new['settings'],old['settings'])
        self.assertEqual(new['fit']['mean_c'],old['fit']['mean_c'])
        self.assertEqual(new['fit']['corrected_mean_c'],old['fit']['mean_c']-5)
        self.assertEqual(new['previous_zero'],274)
        self.assertEqual(new['previous_offset'],0)

    def test_stale_cal_timeout_and_failure(self):
        t=ready();t.offset_received=0
        with self.assertRaises(RuntimeError):t.prepare_offset(1,True,1)
        t=ready();t.cal['enabled']=True
        with self.assertRaises(RuntimeError):t.prepare_offset(1,True,1)
        t=ready()
        with self.assertRaises(RuntimeError):t.prepare_offset(1,False,1)
        _,request,_=struct.unpack('<IIf',t.prepare_offset(1,True,1))
        t.accept(8,struct.pack('<fIIII',0,0,3,request,1))
        self.assertEqual(t.snapshot(True)['offset_message'],'offset_failed')
        self.assertEqual(t.offset['offset_k'],0)
        t.prepare_offset(1,True,1);t.offset_pending['started']-=11
        self.assertEqual(t.snapshot(True)['offset_message'],'offset_unconfirmed')

    def test_per_sensor_cache_and_stale_queue(self):
        bridge=MonitorBridge(type('Serial',(),{'SerialException':OSError}),'SIMULATED',115200)
        bridge.application_id=APPLICATION_ID;bridge.compatible=True
        bridge.state['connection']={'state':'online','reason':'test'}
        bridge.state['manifest']=[{'id':128,'capabilities':0x47}]
        bridge.thermocouple=ready()
        import time
        bridge.last_heartbeat=time.monotonic()
        with self.assertRaises(RuntimeError):
            bridge.thermocouple_command('offset',{'offset_k':-5,'generation':bridge.target_generation+1,'bridge_id':bridge.host_session})
        with self.assertRaises(RuntimeError):
            bridge.thermocouple_command('offset',{'offset_k':-5,'generation':bridge.target_generation,'bridge_id':bridge.host_session+1})
        command=bridge.thermocouple_command('offset',{'offset_k':-5,'generation':bridge.target_generation,'bridge_id':bridge.host_session})
        self.assertEqual(command.sub_id,0x13)
        bridge.thermocouple.offset_received=0
        class Port:
            def write(self,data):raise AssertionError('stale command transmitted')
        bridge._drain_commands(Port())
        self.assertTrue(command.error)
        self.assertIsNone(bridge.thermocouple.offset_pending)
        self.assertEqual(Thermocouple().snapshot(True)['offset_k'],0)
