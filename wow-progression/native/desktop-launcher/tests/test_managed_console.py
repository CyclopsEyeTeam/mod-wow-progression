import json,os,subprocess,sys,tempfile,unittest
from pathlib import Path
from unittest.mock import Mock,patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from managed_account import run
HERE=Path(__file__).resolve().parents[1]
class ManagedConsole(unittest.TestCase):
    def test_live_command_protocol_never_sends_shutdown_and_does_not_persist_secret(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);(root/'.installer').mkdir();fifo=root/'.installer/world-console.fifo';os.mkfifo(fifo,0o600)
            fifo_reader=os.open(fifo,os.O_RDWR|os.O_NONBLOCK)
            read,write=os.pipe();stream=os.fdopen(read,'rb',buffering=0)
            backend=Mock(config={});backend.lifecycle.return_value={'state':'READY'}
            follower=Mock(stdout=stream)
            commands=[];original_write=os.write;original_stat=Path.stat
            def stat(path,*a,**k):return original_stat(fifo) if str(path)=='/proc/123/fd/0' else original_stat(path,*a,**k)
            def submit(fd,data):
                commands.append(data.decode())
                message='Account created: TESTUSER' if data.startswith(b'account create') else 'You change security level of account TESTUSER to 3.'
                original_write(write,(json.dumps({'_PID':'123','MESSAGE':message})+'\n').encode())
                return len(data)
            try:
                with patch('managed_account.Backend',return_value=backend),patch('managed_account.subprocess.check_output',side_effect=['123','{"__CURSOR":"cursor"}']),patch('managed_account.subprocess.Popen',return_value=follower),patch('managed_account.signal.signal'),patch.object(Path,'stat',stat),patch('managed_account.os.write',side_effect=submit):
                    code,message=run(root,{'name':'TestUser','password':'secret123','gm':True},Mock())
                self.assertEqual(code,0,message)
                self.assertEqual(commands,['account create TESTUSER secret123\n','account set gm TESTUSER 3 -1\n'])
                follower.terminate.assert_called_once()
                for p in (root/'.installer').iterdir():
                    if p.is_file():self.assertNotIn('secret123',p.read_text())
            finally:os.close(fifo_reader);os.close(write);stream.close()
    def test_readline_shim_accepts_commands_without_echo(self):
        with tempfile.TemporaryDirectory() as d:
            src=Path(d)/'test.c';binary=Path(d)/'test'
            src.write_text('#include <readline/readline.h>\n#include <stdlib.h>\nint main(){char *s=readline("prompt");if(!s)return 1;free(s);return 0;}')
            subprocess.run(['cc',str(src),'-lreadline','-o',str(binary)],check=True)
            result=subprocess.run([str(binary)],input='account create TESTUSER secret123\n',capture_output=True,text=True,env={**os.environ,'LD_PRELOAD':str(HERE/'console_input.so')})
            self.assertEqual(result.returncode,0)
            self.assertEqual(result.stdout,'');self.assertNotIn('secret123',result.stderr)

    def test_service_wrapper_keeps_same_pid_and_private_non_echoing_fifo(self):
        import time,stat
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);(root/'server/bin').mkdir(parents=True);(root/'.installer').mkdir()
            source=root/'fake.c'
            source.write_text('#include <readline/readline.h>\n#include <stdio.h>\n#include <stdlib.h>\nint main(){char *s=readline("prompt");if(!s)return 1;free(s);puts("ACCEPTED");return 0;}')
            subprocess.run(['cc',str(source),'-lreadline','-o',str(root/'server/bin/worldserver')],check=True)
            child=subprocess.Popen([sys.executable,str(HERE/'console_host.py'),str(root)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)
            try:
                fifo=root/'.installer/world-console.fifo'
                deadline=time.monotonic()+3
                while time.monotonic()<deadline:
                    if fifo.exists() and Path(f'/proc/{child.pid}/fd/0').stat().st_ino==fifo.stat().st_ino:break
                    time.sleep(.02)
                self.assertEqual(fifo.stat().st_mode&0o777,0o600)
                self.assertEqual(Path(f'/proc/{child.pid}/fd/0').stat().st_ino,fifo.stat().st_ino)
                fd=os.open(fifo,os.O_WRONLY|os.O_NONBLOCK)
                os.write(fd,b'account create TESTUSER secret123\n');os.close(fd)
                out,err=child.communicate(timeout=3)
                self.assertEqual(child.returncode,0,err)
                self.assertEqual(out,'ACCEPTED\n');self.assertNotIn('secret123',err)
            finally:
                if child.poll() is None:child.kill();child.wait()
