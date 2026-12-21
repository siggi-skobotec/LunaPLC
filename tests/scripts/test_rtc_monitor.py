# SPDX-License-Identifier: Apache-2.0
import struct
import time
import unittest
from scripts.luna.rtc.monitor import decode
from scripts.luna.commands.monitor import MonitorBridge, CORE
from scripts.luna.monitor_protocol import Parser

class SerialModule:
    class SerialException(Exception):pass
class Port:
    def __init__(self):self.writes=[]
    def write(self,payload):self.writes.append(payload)

def payload(flags=7,quality=1,battery_state=2):
    p=struct.pack('<HBBBBBHIQqqQQII',4,1,flags,quality,1,0,1,7,1000,1700000000,-4,0,1000,1,0)
    # Intentionally mismatched calendar proves bridge preserves MCU output.
    p+=struct.pack('<H6BiBB',2020,2,3,4,5,6,1,3600,0,0)
    p+=struct.pack('<BBBBHHQ',battery_state,1,0,1,3000,0,900)
    for s in (b'N947',b'MCU-internal',b'Battery'):p+=bytes([len(s)])+s
    return p
class RtcMonitorTest(unittest.TestCase):
    def test_codec_keeps_mcu_calendar(self):
        r=decode(payload());self.assertEqual(r['calendar']['year'],2020)
        self.assertEqual(r['timestamp'],'1700000000');self.assertEqual(r['correction'],'-4')
        self.assertIsNone(r['battery_report']['loaded_mv'])
    def test_invalid_and_uninitialized(self):
        for p in (b'',payload()[:-1],payload()+b'!'):
            with self.assertRaises(ValueError):decode(p)
        self.assertIsNone(decode(payload(quality=0))['timestamp'])
        self.assertIsNone(decode(payload(quality=0))['calendar'])
        self.assertFalse(decode(payload(flags=0))['hardware'])
    def ready(self):
        b=MonitorBridge(SerialModule,'unused',115200);b.compatible=True;b.target_session=123
        b.state['connection']={'state':'online','reason':'test'};b.last_rx=b.last_heartbeat=time.monotonic();b.state['manifest']=[{'id':CORE,'capabilities':0x40}]
        b.state['rtc']=decode(payload());b.records['rtc']={'received_monotonic':time.monotonic()}
        return b
    def test_generic_command_waits_for_matching_ack(self):
        b=self.ready();p=Port();c=b.rtc_command({'target_session':123,'target_generation':0})
        b._drain_commands(p)
        self.assertFalse(c.completed.is_set())
        frame=Parser().feed(p.writes[0])[0];self.assertEqual((frame.process,frame.sub_id),(0,0x11))
        target,host,now=struct.unpack('<IIq',frame.payload);self.assertEqual(target,123);self.assertLess(abs(now-time.time()),2)
        b._rtc_ack(struct.pack('<HBBIIq',c.sequence,1,0,999,host,now));self.assertFalse(c.completed.is_set())
        b._rtc_ack(struct.pack('<HBBIIq',c.sequence,1,0,target,host,now));self.assertTrue(c.completed.is_set());self.assertIsNone(c.error)
    def test_stale_wrong_target_and_duplicate_client(self):
        b=self.ready()
        with self.assertRaises(RuntimeError):b.rtc_command({'target_session':999,'target_generation':0})
        b.rtc_command({'target_session':123,'target_generation':0})
        with self.assertRaises(RuntimeError):b.rtc_command({'target_session':123,'target_generation':0})
        b=self.ready();b.records['rtc']['received_monotonic']-=7
        with self.assertRaises(RuntimeError):b.rtc_command({'target_session':123,'target_generation':0})
    def test_malformed_command_and_error_ack(self):
        b=self.ready()
        for body in (None, [], {}, {'target_session':True,'target_generation':0}):
            with self.assertRaises(ValueError):b.rtc_command(body)
        c=b.rtc_command({'target_session':123,'target_generation':0});b._drain_commands(Port())
        b._rtc_ack(struct.pack('<HBBIIq',c.sequence,1,5,123,b.host_session,1700000000))
        self.assertTrue(c.completed.is_set());self.assertIn('rejected',c.error)

    def test_generation_change_does_not_transmit(self):
        b=self.ready();p=Port();c=b.rtc_command({'target_session':123,'target_generation':0});b.target_generation+=1
        b._drain_commands(p);self.assertEqual(p.writes,[]);self.assertTrue(c.error)

    def test_oscillator_fault_is_acknowledged_without_writing_time(self):
        b=self.ready();p=Port()
        target={'target_session':123,'target_generation':0}
        with self.assertRaises(RuntimeError):b.rtc_command(target,acknowledge=True)
        rtc=decode(payload(flags=1|8|16,quality=2))
        self.assertEqual(rtc['timestamp'],'1700000000')
        self.assertFalse(rtc['time_valid'])
        self.assertTrue(rtc['oscillator_failed'] and rtc['fault_unacknowledged'])
        self.assertEqual(rtc['battery_report']['state'],'not_available')
        b.state['rtc']=rtc
        command=b.rtc_command(target,acknowledge=True)
        b._drain_commands(p)
        frame=Parser().feed(p.writes[0])[0]
        self.assertEqual((frame.process,frame.sub_id),(CORE,0x13))
        self.assertEqual(struct.unpack('<II',frame.payload),(123,b.host_session))
        b._rtc_ack(struct.pack('<HBBIIq',command.sequence,1,0,123,b.host_session,0))
        self.assertTrue(command.completed.is_set());self.assertIsNone(command.error)

    def test_extended_battery_states_remain_distinct(self):
        for state, name in ((5,'not_available'),(6,'failing'),(7,'dead')):
            self.assertEqual(decode(payload(battery_state=state))['battery_report']['state'],name)
if __name__=='__main__':unittest.main()
