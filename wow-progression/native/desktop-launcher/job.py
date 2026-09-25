#!/usr/bin/env python3
"""Hidden operation worker. stdout is JSON events, never a visible terminal."""
import json
import os
import pty
import re
import select
import signal
import subprocess
import sys
import termios
import time
from pathlib import Path
from backend import atomic_json
from account_flow import AccountFlow
from runtime_env import host_env

HERE=Path(__file__).resolve().parent

def emit(kind,**values):
    try:print(json.dumps({'kind':kind,**values}),flush=True)
    except BrokenPipeError:pass


def main():
    job=Path(sys.argv[1]);request=json.loads((job/'request.json').read_text())
    secret=json.loads(sys.stdin.readline() or '{}')
    action=request['action'];root=Path(request['root'])
    allowed={'start','stop','restart','play','start-play','backup','update','rebuild','population','database-restart','repair-reader','account','install','guild'}
    if action not in allowed:raise ValueError('Unknown operation')
    if action=='guild':
        from guild_commands import run
        code,message,details=run(root,request,emit)
        result={'exit_code':code,'finished_at':time.time(),'message':message,'details':details,'action':action}
        atomic_json(job/'result.json',result);emit('done',**result);return code
    if action=='account':
        from managed_account import run
        code,message=run(root,secret,emit)
        result={'exit_code':code,'finished_at':time.time(),'message':message,'action':action}
        atomic_json(job/'result.json',result)
        emit('done',**result)
        return code
    flow=AccountFlow(secret['name'],secret['password'],secret.get('gm',False)) if action=='account' else None
    secret.clear()
    if action=='install':
        installer=Path(request['installer'])
        command=['bash',str(HERE/'finish-install.sh'),str(installer),str(root)]
    else:
        command=['bash',str(root/'cyclops.sh'),'--gui-action','account-console' if flow else action]
        if action in {'play','start-play','population'}:command.append(str(request['argument']))
    env={**host_env(),'WOW_ROOT':str(root),'SUDO_ASKPASS':str(HERE/'runtime-bin/askpass'),'PATH':str(HERE/'runtime-bin')+os.pathsep+os.environ.get('PATH','')}
    if action=='play':
        if request.get('wine_prefix'):env['WINEPREFIX']=str(Path(request['wine_prefix']).resolve())
        env['CYCLOPS_CLIENT_LOG']=str(job/'client-launch.log')
    master=slave=None
    # Installer reads require a terminal stdin to emit their question. Account commands
    # use a pipe: no echo, no readline display, and no command/password log file.
    if flow:
        child=subprocess.Popen(command,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,env=env,bufsize=0,start_new_session=True)
    else:
        master,slave=pty.openpty()
        flags=termios.tcgetattr(slave);flags[3]&=~(termios.ECHO|termios.ECHONL);termios.tcsetattr(slave,termios.TCSANOW,flags)
        child=subprocess.Popen(command,stdin=slave,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,env=env,bufsize=0,start_new_session=True)
        os.close(slave);slave=None
    def answer(value):
        data=value.encode()
        if flow:child.stdin.write(data);child.stdin.flush()
        else:os.write(master,data)
    log=(job/'operation.log').open('w')
    buffer='';last_output=time.monotonic();deadline=time.monotonic()+1800
    waiting=False;stream_open=True;timed_out=False
    emit('progress',text='Preparing account service…' if flow else 'Starting '+action+'…')
    def consume(line):
        clean=re.sub(r'\x1b\[[0-?]*[ -/]*[@-~]','',line)
        if flow:
            old=flow.stage
            response=flow.accept(clean)
            if response:answer(response)
            if flow.stage!=old:
                labels={'create':'Creating account…','gm':'Applying GM access…','closing':'Restoring the managed server…'}
                emit('progress',text=labels.get(flow.stage,'Finishing account setup…'))
        else:
            log.write(clean+'\n');log.flush()
            if clean.strip():emit('progress',text=clean.strip()[-300:])
    try:
        while stream_open or child.poll() is None:
            readable,_,_=select.select(([child.stdout] if stream_open else [])+([sys.stdin] if waiting else []),[],[],0.2)
            if child.stdout in readable:
                chunk=os.read(child.stdout.fileno(),16384)
                if not chunk:stream_open=False
                else:
                    buffer+=chunk.decode('utf8','replace');last_output=time.monotonic()
                    while '\n' in buffer:
                        line,buffer=buffer.split('\n',1);consume(line)
            if sys.stdin in readable and waiting:
                reply=sys.stdin.readline()
                if not reply:
                    os.killpg(child.pid,signal.SIGINT);waiting=False
                else:
                    response=json.loads(reply)
                    if response.get('cancel'):os.killpg(child.pid,signal.SIGINT)
                    else:answer(str(response.get('answer',''))+'\n')
                    waiting=False;buffer=''
            if not flow and buffer and not waiting and time.monotonic()-last_output>.3:
                question=re.sub(r'\x1b\[[0-?]*[ -/]*[@-~]','',buffer).strip()
                if re.search(r'(?:[?:]|\[[YyNn/]+\])\s*$',question):
                    emit('prompt',text=question[-1200:]);waiting=True
            if flow and time.monotonic()>deadline and not timed_out:
                timed_out=True;flow.error='Account setup timed out; account creation was not confirmed.'
                try:answer(flow.shutdown())
                except (BrokenPipeError,OSError):pass
                emit('progress',text='Account setup timed out. Waiting for the console to close safely…')
            if not stream_open and child.poll() is not None:break
        if buffer:consume(buffer)
        code=child.wait()
        message=flow.result() if flow else ('Operation completed.' if code==0 else 'Operation failed. Review the reported error.')
        if flow:
            if not flow.created or (flow.gm and not flow.promoted) or flow.error:code=1
            elif code!=0:message+=' Server restoration needs attention.'
            # Only the outcome is persisted, never console input/output for account jobs.
            log.write(message+'\n');log.flush()
        result={'exit_code':code,'finished_at':time.time(),'message':message,'action':action}
        atomic_json(job/'result.json',result)
        emit('done',**result)
        return code
    finally:
        log.close()
        if master is not None:os.close(master)
        if slave is not None:os.close(slave)

if __name__=='__main__':
    try:sys.exit(main())
    except Exception:
        # Do not include request/command values in an exception log.
        emit('done',exit_code=1,message='Operation ended unexpectedly. Check server status before trying again.')
        sys.exit(1)
