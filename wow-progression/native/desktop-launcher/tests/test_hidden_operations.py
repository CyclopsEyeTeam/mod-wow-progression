import json
import os
import select
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from account_flow import AccountFlow,validate_account
HERE=Path(__file__).resolve().parents[1]

class HiddenOperations(unittest.TestCase):
    def test_account_waits_for_console_and_ready(self):
        flow=AccountFlow('TestUser','testpass')
        self.assertEqual(flow.accept('(worldserver-daemon) ready...'),'')
        flow.accept('CYCLOPS • INTERACTIVE WORLDSERVER CONSOLE')
        self.assertEqual(flow.accept('still loading'),'')
        self.assertEqual(flow.accept('(worldserver-daemon) ready...'),'account create TESTUSER testpass\n')
        self.assertEqual(flow.accept('Account created: TESTUSER'),'server shutdown 0\n')

    def test_existing_account_is_never_promoted(self):
        flow=AccountFlow('TestUser','testpass',True);flow.console=True
        flow.accept('(worldserver-daemon) ready...')
        result=flow.accept('Account already exists')
        self.assertEqual(result,'server shutdown 0\n');self.assertFalse(flow.promoted)

    def test_gm_requires_creation_success(self):
        flow=AccountFlow('TestUser','testpass',True);flow.console=True
        flow.accept('(worldserver-daemon) ready...')
        self.assertEqual(flow.accept('Account created: TESTUSER'),'account set gm TESTUSER 3 -1\n')
        self.assertEqual(flow.accept('You change security level of account TESTUSER to 3.'),'server shutdown 0\n')
        self.assertTrue(flow.promoted)

    def test_command_injection_and_client_limits(self):
        for name,password in [('a\naccount delete x','x'),('a','a\nb'),('a','x'*17),('a'*18,'x'),('a','hello world')]:
            with self.assertRaises(ValueError):validate_account(name,password)

    def worker(self,script,action,secret):
        tmp=tempfile.TemporaryDirectory();self.addCleanup(tmp.cleanup)
        root=Path(tmp.name);server=root/'server';server.mkdir();(server/'cyclops.sh').write_text(script)
        job=root/'job';job.mkdir();(job/'request.json').write_text(json.dumps({'root':str(server),'action':action,'argument':None}))
        process=subprocess.Popen([sys.executable,str(HERE/'job.py'),str(job)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
        process.stdin.write(json.dumps(secret)+'\n');process.stdin.flush()
        return process,job

    def test_managed_account_never_shuts_down_server(self):
        flow=AccountFlow('TestUser','secret123',True,managed=True);flow.console=True
        self.assertEqual(flow.accept('(worldserver-daemon) ready...'),'account create TESTUSER secret123\n')
        self.assertEqual(flow.accept('Account created: TESTUSER'),'account set gm TESTUSER 3 -1\n')
        self.assertEqual(flow.accept('You change security level of account TESTUSER to 3.'),'')
        self.assertTrue(flow.finished)
        self.assertEqual(flow.result(),'GM account created successfully.')

    def test_hidden_installer_prompt_is_dialog_event(self):
        p,job=self.worker("#!/bin/bash\nread -r -p 'Continue? [Y/n]: ' answer\n[[ $answer == y ]]\n",'start',{})
        events=[];deadline=time.monotonic()+5
        while time.monotonic()<deadline:
            ready,_,_=select.select([p.stdout],[],[],.2)
            if ready:
                line=p.stdout.readline()
                if not line:break
                event=json.loads(line);events.append(event)
                if event['kind']=='prompt':
                    p.stdin.write('{"answer":"y"}\n');p.stdin.flush();break
        out,err=p.communicate(timeout=5)
        self.assertTrue(any(e['kind']=='prompt' for e in events),events)
        self.assertEqual(p.returncode,0,out+err)

if __name__=='__main__':unittest.main()
