#!/usr/bin/env python3
"""Exercise offline gating and reconnect backoff without touching live Bluetooth."""
import importlib.util
from pathlib import Path
from unittest.mock import patch
import tempfile
import unittest

spec=importlib.util.spec_from_file_location('aptx_launcher',Path(__file__).parents[1]/'scripts/start-aptx.py')
module=importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class AutomaticServiceTests(unittest.TestCase):
    def test_codec_preference_and_explicit_override(self):
        import json
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)/'runtime';root.mkdir()
            home=Path(directory)/'home';home.mkdir()
            with patch.object(module,'ROOT',root),patch.object(module.Path,'home',return_value=home):
                module.configure_codec(None)
                self.assertEqual(module.UID,module.CODECS['aptx']['uid'])
                (root/'codec-preference.json').write_text(json.dumps({'codec':'lhdc'}))
                module.configure_codec(None)
                self.assertEqual(module.UID,module.CODECS['lhdc']['uid'])
                preference=home/'Library/Application Support/NFA765 Audio/codec-preference.json'
                preference.parent.mkdir(parents=True);preference.write_text(json.dumps({'codec':'aptx'}))
                module.configure_codec(None)
                self.assertEqual(module.UID,module.CODECS['aptx']['uid'])
                module.configure_codec('lhdc')
                self.assertEqual(module.CODEC['helper'],'lhdc_channel_probe')
                with self.assertRaises(RuntimeError):module.configure_codec('unknown')
        module.configure_codec('aptx')

    def test_only_target_connected_with_controller_on(self):
        def probe(data):
            import json
            with patch.object(module.subprocess,'check_output',return_value=json.dumps({'SPBluetoothDataType':[data]})):
                return module.native_connected()
        self.assertFalse(probe({'controller_properties':{'controller_state':'attrib_on'},'device_not_connected':[{'IE 80S BT':{'device_address':module.ADDRESS}}]}))
        self.assertFalse(probe({'controller_properties':{'controller_state':'attrib_off'},'device_connected':[{'IE 80S BT':{'device_address':module.ADDRESS}}]}))
        self.assertTrue(probe({'controller_properties':{'controller_state':'attrib_on'},'device_connected':[{'name ignored':{'device_address':module.ADDRESS.lower()}}]}))

    def run_auto(self,presence,results,stop_after,trusted=True):
        module.STOPPING=False
        lease=unittest.mock.Mock()
        waits=[]
        def wait(seconds):
            waits.append(seconds)
            if len(waits)>=stop_after: module.STOPPING=True
        with tempfile.TemporaryDirectory() as directory, \
             patch.object(module,'acquire_session',return_value=lease), \
             patch.object(module,'check_installation'), \
             patch.object(module,'try_connect',return_value=False), \
             patch.object(module,'native_connected',side_effect=presence), \
             patch.object(module,'run_session',side_effect=results) as session, \
             patch.object(module.subprocess,'run',return_value=unittest.mock.Mock(returncode=0 if trusted else 1)), \
             patch.object(module,'interruptible_wait',side_effect=wait), \
             patch.object(module,'set_status'), \
             patch.object(module,'LOGS',Path(directory)), \
             patch.object(module.sys,'argv',['start-aptx.py','--auto']):
            self.assertEqual(module.main(),0)
            calls=session.call_count
        lease.close.assert_called_once()
        return waits,calls

    def test_offline_never_opens_ui_or_spawns_transport(self):
        waits,calls=self.run_auto([False]*3,[],3)
        self.assertEqual((waits,calls),([5,5,5],0))

    def test_missing_accessibility_waits_without_ui(self):
        waits,calls=self.run_auto([True]*3,[],3,trusted=False)
        self.assertEqual((waits,calls),([5,5,5],0))

    def test_disconnected_transport_gets_bounded_recovery(self):
        waits,calls=self.run_auto([True,False,False,False,False],[1,1,1],5)
        self.assertEqual(calls,3)
        self.assertEqual(waits,[5,10,20,5,5])

    def test_live_headset_uses_backoff(self):
        waits,calls=self.run_auto([True]*6,[1]*6,6)
        self.assertEqual(calls,6)
        self.assertEqual(waits,[5,10,20,40,80,120])

if __name__=='__main__': unittest.main()
