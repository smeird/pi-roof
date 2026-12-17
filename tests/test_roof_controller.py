"""Host simulation of the actual ESPHome lambda, plus command wiring checks."""
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest
import yaml

ROOT = Path(__file__).resolve().parents[1]
class Loader(yaml.SafeLoader):
    pass
Loader.add_constructor('!lambda', lambda loader, node: loader.construct_scalar(node))
Loader.add_constructor('!secret', lambda loader, node: loader.construct_scalar(node))

class RoofControllerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.config = yaml.load((ROOT / 'esphome/roof-esp.yaml').read_text(), Loader=Loader)
        cls.control = next(s for s in cls.config['script'] if s['id'] == 'control_event')['then'][0]['lambda']
        substitutions = cls.config['substitutions']
        code = re.sub(r'\$\{(\w+)\}', lambda m: 'restore_power' if m[1]=='restore_protected_power' else substitutions[m[1]], cls.control)
        fields = '\n'.join(f"  {g['type']} {g['id']} = {g['initial_value']};" for g in cls.config['globals'])
        harness = (ROOT / 'tests/roofControllerHarness.cpp').read_text()
        harness = harness.replace('// GENERATED_GLOBALS', fields).replace('// GENERATED_CONTROL', code)
        cls.temp = tempfile.TemporaryDirectory()
        src = Path(cls.temp.name) / 'controller.cpp'
        src.write_text(harness)
        cls.binary = Path(cls.temp.name) / 'controller'
        subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(src), '-o', str(cls.binary)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def test_embedded_source_matches_reviewed_source(self):
        self.assertEqual(self.config['substitutions']['restore_protected_power'], 'true')
        fields = {g['id']:g for g in self.config['globals']}
        self.assertTrue(fields['rearm_allowed']['restore_value'])
        for name in ['protected_open','requested_motion','boot_pending','heartbeat_ok','solo_dry']:
            self.assertFalse(fields[name]['restore_value'])
        self.assertEqual(self.control.rstrip(), (ROOT / 'esphome/roof-control.cpp.inc').read_text().rstrip())

    def test_motor_outputs_are_internal_and_interlocked(self):
        switches = {s['id']: s for s in self.config['switch']}
        for motor, opposite in [('relay1', 'relay2'), ('relay2', 'relay1')]:
            s = switches[motor]
            self.assertTrue(s['internal'])
            self.assertEqual(s['restore_mode'], 'ALWAYS_OFF')
            self.assertEqual(s['interlock'], [opposite])
            self.assertEqual(s['interlock_wait_time'], '300ms')
            self.assertNotIn('delay', str(s))
        for id_, script in [('open_motor_control', 'start_open'), ('close_motor_control', 'start_close')]:
            self.assertEqual(switches[id_]['turn_on_action'], [{'script.execute': script}])
            self.assertEqual(switches[id_]['turn_off_action'], [{'script.execute': 'stop_all'}])
        # There are no GPIO turn_on actions outside the control lambda.
        yaml_text = (ROOT / 'esphome/roof-esp.yaml').read_text()
        self.assertNotRegex(yaml_text, r'switch.turn_on: relay[12]\b')

    def test_stop_and_input_routes(self):
        scripts = {s['id']: s for s in self.config['script']}
        for name, event in [('start_open', 'open'), ('start_close', 'close'), ('stop_all', 'stop'), ('clear_fault', 'clear')]:
            self.assertEqual(scripts[name]['then'], [{'script.execute': {'id': 'control_event', 'event': event}}])
        inputs = {s['id']: s for s in self.config['binary_sensor'] if 'id' in s}
        for id_ in ['di1', 'di2']:
            self.assertEqual(inputs[id_]['filters'], [{'delayed_on_off': '10ms'}])
            for edge in ['on_press', 'on_release']:
                self.assertEqual(inputs[id_][edge]['then'][0], {'script.execute': {'id': 'control_event', 'event': 'limits'}})
        self.assertEqual(inputs['di8']['on_press']['then'], [{'script.execute': 'stop_all'}])
        for motor in ['open_motor', 'close_motor']:
            route = next(m for m in self.config['mqtt']['on_message'] if m['topic'].endswith('/command/' + motor))
            self.assertEqual(route['then'][0]['if']['else'], [{'script.execute': 'stop_all'}])

    def test_scenarios(self):
        scenarios = ['normal_close', 'transient_close', 'recovery_chatter', 'recovery_pattern_changes',
                     'already_closed_recovery', 'retry_exhaustion', 'duplicate_deadline', 'recovery_deadline',
                     'persistent_conflict_deadline', 'duplicate_retry_budget', 'stop_recovery', 'disable_recovery',
                     'power_recovery', 'stop_deadtime', 'power_deadtime', 'limit_deadtime', 'reversal',
                     'opening_conflict', 'open_cancels_pending_close', 'idle_conflict', 'close_during_conflict',
                     'permanent_fault_preserved', 'fault_clear_conflict', 'fault_clear_stability', 'unknown_inputs',
                     'no_power', 'disabled', 'open_timeout', 'clock_wrap', 'boot_no_resume',
                     'close_edge_before_open_edge', 'open_edge_before_close_edge', 'single_close_limit_blip',
                     'single_limit_blip_budget', 'single_open_limit_blip']
        scenarios.extend(['rain_trip', 'heartbeat_loss', 'blocked_open', 'stale_solo'])
        scenarios.extend('rearm_' + case for case in
                         ['dry','wet','timeout','abort','disabled','conflict','unknown','closed','partial','fault','held'])
        scenarios.extend(['rearm_no_power','rearm_restore'])
        for scenario in scenarios:
            with self.subTest(scenario=scenario):
                result = subprocess.run([str(self.binary), scenario], capture_output=True, text=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                events = [json.loads(line) for line in result.stdout.splitlines()]
                self.assertTrue(events)
                for event in events:
                    self.assertIn('fault', event)
                    self.assertLessEqual(event['retries'], 2)
                    self.assertIn('limits_known', event)
                if scenario == 'transient_close':
                    self.assertIn('CLOSE_RETRY', [e['event'] for e in events])
                    self.assertEqual([e['event'] for e in events[-2:]], ['CLOSE_COMPLETE','CLOSED_POWER_OFF'])
                    self.assertEqual(events[-1]['power'], 0)
                for i, e in enumerate(events):
                    if e['event']=='CLOSED_POWER_OFF':
                        self.assertEqual(events[i-1]['event'], 'CLOSE_COMPLETE')
                        self.assertTrue(e['close_limit'] and not e['open_limit'])
                        self.assertFalse(e['open_motor'] or e['close_motor'] or e['power'])

if __name__ == '__main__':
    unittest.main()
