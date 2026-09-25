"""Narrow guild requests through the existing local managed-console connection."""
import fcntl,json,os,re,select,signal,stat,subprocess,time,uuid
from pathlib import Path
from backend import Backend,CLASSES
from runtime_env import host_env

ACTIONS={'save','rename-guild','rename-member','gear','canonical','resolve','assemble','status','capabilities'}

def command(request_id,owner,guild,action,payload):
    if not re.fullmatch(r'[0-9a-f]{32}',request_id):raise ValueError('Invalid request identity.')
    if action not in ACTIONS or not 0<int(owner)<=4294967295 or not 0<int(guild)<=4294967295:
        raise ValueError('Invalid guild action identity.')
    raw=json.dumps(payload,separators=(',',':'),ensure_ascii=True).encode()
    if len(raw)>1400:raise ValueError('Formation exceeds the request size limit.')
    return f'cyclopsguild {request_id} {int(owner)} {int(guild)} {action} {raw.hex()}\n'.encode()

def run(root,request,emit):
    def cancel(*_):raise RuntimeError('Guild request cancelled. Refresh the guild before retrying; accepted changes are not rolled back.')
    signal.signal(signal.SIGTERM,cancel)
    backend=Backend();backend.config['server_root']=str(root)
    owner=int(request['owner']);guild=int(request['guild']);action=request['guild_action'];payload=request.get('payload',{})
    lock=None;follower=None;fd=None
    try:
        # Recheck the selected account relationship, independently of the last UI snapshot.
        account=int(request['account'])
        rows=backend.sql(f"SELECT JSON_OBJECT('guid',guid) FROM characters WHERE guid={owner} AND account={account} AND deleteDate IS NULL;")
        if not rows:raise RuntimeError('Selected character no longer belongs to this account.')
        state=backend.lifecycle()
        if state.get('state')!='READY':raise RuntimeError('Start the server and wait for Ready before using guild actions.')
        if not backend.guild_capability(state):raise RuntimeError('Guild Headquarters backend is not active yet. Start the upgraded server to enable these actions.')
        lock=(root/'.installer/cyclops-gui.lock').open('w');fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        pid=int(subprocess.check_output(['systemctl','show','ac-worldserver.service','--property=MainPID','--value'],env=host_env(),text=True,timeout=4))
        fifo=root/'.installer/world-console.fifo';info=fifo.stat();stdin=Path(f'/proc/{pid}/fd/0').stat()
        if not stat.S_ISFIFO(info.st_mode) or info.st_uid!=os.getuid() or (info.st_dev,info.st_ino)!=(stdin.st_dev,stdin.st_ino):
            raise RuntimeError('The private server connection is unavailable. Use a normal Stop/Start to attach it.')
        record=subprocess.check_output(['journalctl','-u','ac-worldserver.service','-n','1','-o','json','--no-pager'],env=host_env(),text=True,timeout=4)
        cursor=json.loads(record.strip().splitlines()[-1])['__CURSOR']
        follower=subprocess.Popen(['journalctl','-u','ac-worldserver.service','--after-cursor='+cursor,'-f','-o','json','--no-pager'],env=host_env(),stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
        fd=os.open(fifo,os.O_WRONLY|os.O_NONBLOCK|os.O_NOFOLLOW)
        request_id=uuid.uuid4().hex
        os.write(fd,command(request_id,owner,guild,action,payload))
        deadline=time.monotonic()+90;buffer=b'';last_query=time.monotonic();reply=None
        while time.monotonic()<deadline:
            readable,_,_=select.select([follower.stdout],[],[],.25)
            if readable:
                chunk=os.read(follower.stdout.fileno(),16384)
                if not chunk:break
                buffer+=chunk
                while b'\n' in buffer:
                    line,buffer=buffer.split(b'\n',1)
                    try:entry=json.loads(line)
                    except ValueError:continue
                    if str(entry.get('_PID'))!=str(pid):continue
                    prefix='CYCLOPS_GUILD_V1 '+request_id+' '
                    message=str(entry.get('MESSAGE',''))
                    if prefix not in message:continue
                    reply=json.loads(bytes.fromhex(message.split(prefix,1)[1].strip()).decode())
            if reply:
                status=reply.get('state')
                if status=='assembling':
                    emit('progress',text=reply.get('message','Assembling raid…'))
                    if time.monotonic()-last_query>=1:
                        request_id=uuid.uuid4().hex;os.write(fd,command(request_id,owner,guild,'status',{}));reply=None;last_query=time.monotonic()
                    continue
                if status in ('verify-guild-name','verify-member-name'):
                    target=int(payload.get('guid',guild));expected=reply.get('name',payload.get('name',''))
                    query=(f"SELECT JSON_OBJECT('name',name) FROM guild WHERE guildid={guild};" if status=='verify-guild-name' else f"SELECT JSON_OBJECT('name',name) FROM characters WHERE guid={target};")
                    rows=backend.sql(query)
                    if rows and rows[0]['name']==expected:
                        reply['state']='done';reply['message']='Rename confirmed. Identity, membership, and progression were preserved.'
                    else:
                        time.sleep(.2);continue
                message=reply.get('message','Guild request completed.')
                shortages=reply.get('shortages') or []
                if shortages:
                    message+=' '+ '; '.join(f"{CLASSES.get(int(row['class']),'Class '+str(row['class']))} / {row['role']}: short {row['missing']}" for row in shortages)
                return (0 if reply.get('state') in ('done','resolved') else 1),message,reply
        return 1,'Guild result was not confirmed within 90 seconds. Refresh the guild before retrying; no request was automatically repeated.',{}
    except (OSError,ValueError,KeyError,subprocess.SubprocessError):return 1,'Guild connection failed. Refresh server status and the selected guild before retrying.',{}
    except RuntimeError as error:return 1,str(error),{}
    finally:
        if fd is not None:os.close(fd)
        if follower is not None:
            follower.terminate()
            try:follower.wait(timeout=2)
            except subprocess.TimeoutExpired:follower.kill();follower.wait()
        if lock is not None:lock.close()
