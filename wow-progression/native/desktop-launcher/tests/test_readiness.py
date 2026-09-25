import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock,patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from backend import Backend
from desktop import Launcher
HERE=Path(__file__).resolve().parents[1]

class ReadinessTests(unittest.TestCase):
    def shell(self,state,action,env=None):
        temp=tempfile.TemporaryDirectory();self.addCleanup(temp.cleanup)
        path=Path(temp.name);(path/'Wow.exe').touch()
        script=path/'test.sh'
        script.write_text('''#!/bin/bash
set -euo pipefail
STATE_DIR="'''+str(path)+'''"
ensure_server_dir() { :; }
load_launcher_settings() { :; }
die() { echo "$*"; exit 1; }
refresh_launcher_state() { echo '''+state+'''; }
server_start() { echo START_ONLY; }
launch_wow() { echo GAME_LAUNCHED; }
pause() { read -r -p 'Press ENTER' value; }
world_console() { echo CONSOLE_ENTERED; pause; }
'''+(HERE/'native-dispatch.sh').read_text())
        return subprocess.run(['bash',str(script),'--gui-action',action,str(path)],capture_output=True,text=True,timeout=5,env=env)

    def test_account_rejects_not_ready_and_ready_console_does_not_pause(self):
        for state in ['STOPPED','STARTING','FAILED','UNAVAILABLE']:
            result=self.shell(state,'account-console')
            self.assertNotEqual(result.returncode,0)
            self.assertNotIn('CONSOLE_ENTERED',result.stdout)
        result=self.shell('READY','account-console')
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn('CONSOLE_ENTERED',result.stdout)

    def test_play_only_launches_ready_and_start_never_launches(self):
        for state in ['STOPPED','STARTING','FAILED']:
            result=self.shell(state,'play')
            self.assertNotIn('GAME_LAUNCHED',result.stdout)
        self.assertIn('GAME_LAUNCHED',self.shell('READY','play').stdout)
        self.assertEqual(self.shell('STOPPED','start').stdout.strip(),'START_ONLY')

    def app(self,state):
        app=Launcher.__new__(Launcher);app.job=None;app.smoke=False;app.last={'client':{'valid':True}}
        app.backend=Mock();app.backend.lifecycle.return_value={'state':state}
        app.backend.config={'client_dir':'/game','auto_play':True}
        app.notify=Mock();app.start_hidden=Mock()
        return app

    def test_native_handlers_block_not_ready_even_if_ui_is_stale(self):
        for state in ['STOPPED','STARTING','FAILED','UNAVAILABLE']:
            app=self.app(state);app.operation('play');app.create_account()
            app.start_hidden.assert_not_called()
            self.assertEqual(app.notify.call_count,2)

    def test_start_does_not_honour_old_auto_play_preference(self):
        app=self.app('STOPPED');app.operation('start')
        app.start_hidden.assert_called_once_with('start',None)
        app=self.app('READY');app.operation('play')
        app.start_hidden.assert_called_once_with('play','/game')

    def test_services_are_read_live_and_use_configured_port(self):
        with tempfile.TemporaryDirectory() as d:
            backend=Backend(Path(d)/'config');backend.config['server_root']=d
            etc=Path(d)/'server/etc';etc.mkdir(parents=True)
            (etc/'worldserver.conf').write_text('WorldServerPort = 9999\n')
            response='Id=mysql.service\nLoadState=loaded\nActiveState=active\nMainPID=123\nUnitFileState=enabled\n\nId=ac-worldserver.service\nLoadState=loaded\nActiveState=activating\nMainPID=456\nUnitFileState=disabled\n'
            with patch('backend.subprocess.run',return_value=subprocess.CompletedProcess([],0,response,'')),patch.object(backend,'sql',return_value=[{'version':'8.4.11'}]):
                data=backend.service_stats()
            self.assertEqual(data['mysql']['pid'],123)
            self.assertEqual(data['mysql']['version'],'8.4.11')
            self.assertEqual(data['world']['state'],'activating')
            self.assertEqual(data['world']['port'],9999)
            self.assertEqual(data['auth']['state'],'unknown')
            with patch('backend.subprocess.run',side_effect=subprocess.TimeoutExpired('systemctl',4)):
                data=backend.service_stats()
            self.assertEqual(data['mysql']['state'],'unknown')

    def test_play_preserves_wine_prefix_and_reports_failed_launch(self):
        with tempfile.TemporaryDirectory() as d:
            folder=Path(d);wine=folder/'wine';marker=folder/'prefix'
            wine.write_text('#!/bin/sh\nprintf "%s" "$WINEPREFIX" > "$CYCLOPS_TEST_PREFIX"\nexit 7\n');wine.chmod(0o755)
            result=self.shell('READY','play',{**os.environ,'PATH':str(folder)+':'+os.environ['PATH'],'WINEPREFIX':'/games/known-prefix','CYCLOPS_CLIENT_LOG':str(folder/'client.log'),'CYCLOPS_TEST_PREFIX':str(marker)})
            self.assertNotEqual(result.returncode,0)
            self.assertEqual(marker.read_text(),'/games/known-prefix')
            self.assertIn('WoW could not start',result.stdout)
