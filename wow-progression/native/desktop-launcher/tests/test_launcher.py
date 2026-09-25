import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from backend import Backend, shell_settings
from install import patch_script

HERE=Path(__file__).resolve().parents[1]

class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.path=Path(self.temp.name)
        self.backend=Backend(self.path/'config')
        self.backend.config['server_root']=str(self.path/'server')

    def client(self):
        client=self.path/'WoW client';client.mkdir();(client/'Wow.exe').touch()
        self.backend.config['client_dir']=str(client)
        return client

    def test_settings_are_data_not_shell(self):
        path=self.path/'launcher.conf';sentinel=self.path/'executed'
        path.write_text('WOW_GAME_DIR=/games/World\\ of\\ Warcraft\nBAD=$(touch '+str(sentinel)+')\n')
        self.assertEqual(shell_settings(path)['WOW_GAME_DIR'],'/games/World of Warcraft')
        self.assertFalse(sentinel.exists())

    def test_patch_presence_is_not_verification(self):
        client=self.client();(client/'Data').mkdir();(client/'Data/patch-Z.MPQ').write_bytes(b'patch')
        self.assertEqual(self.backend.client()['patch']['status'],'present')
        result=self.backend.client(verify=True)
        self.assertEqual(result['patch']['status'],'present')
        self.backend.config['patch_sha256']='0'*64
        self.assertEqual(self.backend.client(verify=True)['patch']['status'],'mismatch')
        self.backend.config['patch_sha256']=result['patch']['sha256']
        self.assertEqual(self.backend.client(verify=True)['patch']['status'],'verified')

    def test_duplicate_patch_case_is_ambiguous(self):
        client=self.client();(client/'Data').mkdir()
        for name in ['patch-Z.MPQ','patch-z.mpq']:(client/'Data'/name).touch()
        self.assertEqual(self.backend.client()['patch']['status'],'ambiguous')

    def test_addon_metadata_is_read_not_executed(self):
        client=self.client();addon=client/'Interface/AddOns/Cyclops';addon.mkdir(parents=True)
        (addon/'Cyclops.toc').write_text('## Title: |cffffffffCyclops|r\n## Version: 1.2\n## Notes: <script>bad()</script>\n')
        result=self.backend.client()
        self.assertEqual(result['addons'][0]['name'],'Cyclops')
        self.assertEqual(result['addons'][0]['version'],'1.2')
        self.assertNotIn('enabled',result['addons'][0])

    def test_no_credentials_never_falls_back_to_root(self):
        with patch('backend.subprocess.run') as run:
            with self.assertRaisesRegex(RuntimeError,'Read-only'):self.backend.sql('SELECT 1;')
            run.assert_not_called()

    def test_preferences_persist(self):
        self.backend.config['character_guid']=123;self.backend.save()
        other=Backend(self.path/'config');self.assertEqual(other.config['character_guid'],123)
        self.assertEqual((self.path/'config/desktop.json').stat().st_mode&0o777,0o600)

    def test_unknown_bridge_state_blocks_status(self):
        self.backend.root.mkdir();(self.backend.root/'cyclops.sh').write_text('--gui-state)')
        with patch('backend.subprocess.run',return_value=subprocess.CompletedProcess([],0,'CYCLOPS_STATE_VERSION=1\nSTATE=RUNNING\n','')):
            self.assertEqual(self.backend.lifecycle()['state'],'UNAVAILABLE')

    def test_patch_is_repeatable_and_retains_menu(self):
        dispatcher=(HERE/'native-dispatch.sh').read_text()
        original='#!/bin/bash\nmain_menu() { echo menu; }\nmain_menu\n'
        once=patch_script(original,dispatcher)
        self.assertEqual(patch_script(once,dispatcher),once)
        self.assertIn('*) main_menu ;;',once)
        with self.assertRaises(ValueError):patch_script('arbitrary different script\n',dispatcher)

    def run_bridge(self,start_code,ready):
        marker=self.path/'launched'
        pre=f'''#!/usr/bin/env bash
set -euo pipefail
STATE_DIR={self.path}
ensure_server_dir() {{ :; }}
load_launcher_settings() {{ :; }}
die() {{ echo "$*"; exit 1; }}
server_start() {{ return {start_code}; }}
refresh_launcher_state() {{ echo {ready}; }}
launch_wow() {{ touch '{marker}'; }}
start_and_play() {{ server_start || return 1; [[ "$(refresh_launcher_state)" == READY ]] || return 1; launch_wow; }}
'''
        script=self.path/'bridge.sh';script.write_text(pre+(HERE/'native-dispatch.sh').read_text())
        client=self.client()
        result=subprocess.run(['bash',str(script),'--gui-action','start-play',str(client)],capture_output=True,text=True)
        return result,marker

    def test_failed_start_never_launches(self):
        result,marker=self.run_bridge(1,'READY');self.assertNotEqual(result.returncode,0);self.assertFalse(marker.exists())

    def test_starting_state_never_launches(self):
        result,marker=self.run_bridge(0,'STARTING');self.assertNotEqual(result.returncode,0);self.assertFalse(marker.exists())

    def test_ready_launches_after_successful_start(self):
        result,marker=self.run_bridge(0,'READY');self.assertEqual(result.returncode,0,result.stderr);self.assertTrue(marker.exists())

    def test_invalid_population_rejected_before_config_change(self):
        script=self.path/'bridge.sh';script.write_text('#!/bin/bash\nset -euo pipefail\nSTATE_DIR='+str(self.path)+'\nensure_server_dir() { :; }\nload_launcher_settings() { :; }\ndie() { exit 2; }\n'+(HERE/'native-dispatch.sh').read_text())
        for value in ['-1','5001','1; touch hacked','2.5']:
            result=subprocess.run(['bash',str(script),'--gui-action','population',value],capture_output=True)
            self.assertNotEqual(result.returncode,0)

if __name__=='__main__':unittest.main()
