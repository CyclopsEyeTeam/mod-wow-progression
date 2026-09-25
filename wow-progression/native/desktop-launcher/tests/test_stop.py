import subprocess,tempfile,unittest
from pathlib import Path
HERE=Path(__file__).resolve().parents[1]
class StopTests(unittest.TestCase):
    def run_stop(self,states):
        with tempfile.TemporaryDirectory() as d:
            path=Path(d); script=path/'stop.sh'
            script.write_text('''set -euo pipefail
STATE_DIR="'''+d+'''"
WORLD_SERVICE=world
AUTH_SERVICE=auth
ensure_server_dir(){ :; }
load_launcher_settings(){ :; }
write_launcher_state(){ echo "STATE=$1"; }
die(){ echo "$*"; exit 1; }
sudo(){ "$@"; }
sleep(){ SECONDS=$((SECONDS+151)); }
systemctl(){
  if [[ "$1" == --no-block ]]; then echo STOP_REQUESTED; return 0; fi
  if [[ "$1" == show ]]; then
    echo "MainPID='''+('123' if states=='active' else '0')+'''"
    echo "ActiveState='''+states+'''"
  fi
}
'''+(HERE/'native-dispatch.sh').read_text())
            return subprocess.run(['bash',str(script),'--gui-action','stop'],text=True,capture_output=True,timeout=5)
    def test_inactive_and_failed_without_pid_confirm_stopped(self):
        for state in ('inactive','failed'):
            result=self.run_stop(state)
            self.assertEqual(result.returncode,0,result.stderr)
            self.assertIn('STATE=STOPPED',result.stdout)
            self.assertIn('World and authentication services are stopped.',result.stdout)
    def test_busy_shutdown_is_bounded_and_never_claimed_stopped(self):
        result=self.run_stop('active')
        self.assertNotEqual(result.returncode,0)
        self.assertIn('150 seconds',result.stdout)
        self.assertNotIn('STATE=STOPPED',result.stdout)
