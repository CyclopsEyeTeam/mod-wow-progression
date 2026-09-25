"""Commands go to an already-ready managed server; never stop or start it."""
import fcntl,json,os,select,signal,stat,subprocess,time
from pathlib import Path
from account_flow import AccountFlow
from backend import Backend
from runtime_env import host_env

def run(root,secret,emit):
    def cancel(*_):raise RuntimeError('Account request cancelled. Check the account list before retrying.')
    signal.signal(signal.SIGTERM,cancel)
    backend=Backend();backend.config['server_root']=str(root)
    flow=AccountFlow(secret['name'],secret['password'],secret.get('gm',False),managed=True)
    secret.clear()
    lock=(root/'.installer/cyclops-gui.lock').open('w')
    fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
    follower=None;fd=None
    try:
        if backend.lifecycle().get('state')!='READY':raise RuntimeError('Start the server and wait for Ready before creating an account.')
        pid=int(subprocess.check_output(['systemctl','show','ac-worldserver.service','--property=MainPID','--value'],env=host_env(),text=True,timeout=4).strip())
        fifo=root/'.installer/world-console.fifo'
        info=fifo.stat();stdin=Path(f'/proc/{pid}/fd/0').stat()
        if not stat.S_ISFIFO(info.st_mode) or info.st_uid!=os.getuid() or (info.st_dev,info.st_ino)!=(stdin.st_dev,stdin.st_ino):
            raise RuntimeError('The server needs one normal restart to enable its account connection. Use Stop Server, then Start Server.')
        # Capture the journal cursor before submitting, so old acknowledgements cannot count.
        record=subprocess.check_output(['journalctl','-u','ac-worldserver.service','-n','1','-o','json','--no-pager'],env=host_env(),text=True,timeout=4)
        cursor=json.loads(record.strip().splitlines()[-1])['__CURSOR']
        follower=subprocess.Popen(['journalctl','-u','ac-worldserver.service','--after-cursor='+cursor,'-f','-o','json','--no-pager'],env=host_env(),stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
        fd=os.open(fifo,os.O_WRONLY|os.O_NONBLOCK|os.O_NOFOLLOW)
        flow.console=True
        command=flow.accept('(worldserver-daemon) ready...')
        os.write(fd,command.encode())
        emit('progress',text='Creating account on the running server…')
        deadline=time.monotonic()+45;buffer=b''
        while not flow.finished and time.monotonic()<deadline:
            readable,_,_=select.select([follower.stdout],[],[],.25)
            if not readable:continue
            chunk=os.read(follower.stdout.fileno(),16384)
            if not chunk:break
            buffer+=chunk
            while b'\n' in buffer:
                line,buffer=buffer.split(b'\n',1)
                try:record=json.loads(line)
                except ValueError:continue
                if str(record.get('_PID'))!=str(pid):continue
                response=flow.accept(str(record.get('MESSAGE','')))
                if response:
                    os.write(fd,response.encode())
                    if flow.stage=='gm':emit('progress',text='Account created. Applying GM access…')
                if flow.finished:break
        if not flow.finished:
            return 1,('Account created, but GM access was not confirmed. Do not recreate the account; check its access before retrying.' if flow.created else 'Account creation was not confirmed within 45 seconds. Check the account list before retrying.')+' The server was left running.'
        return (1 if flow.error else 0),flow.result()
    except (OSError,ValueError,KeyError,subprocess.SubprocessError) as error:
        return 1,'Account connection unavailable. Use Stop Server, then Start Server once to enable it; the account operation did not stop the server.'
    except RuntimeError as error:return 1,str(error)
    finally:
        if fd is not None:os.close(fd)
        if follower is not None:
            follower.terminate()
            try:follower.wait(timeout=2)
            except subprocess.TimeoutExpired:follower.kill();follower.wait()
        lock.close()
