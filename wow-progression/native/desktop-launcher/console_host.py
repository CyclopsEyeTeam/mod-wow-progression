#!/usr/bin/python3
"""Attach private persistent stdin, then become the managed worldserver itself."""
import os,stat,sys
from pathlib import Path
root=Path(sys.argv[1]);fifo=root/'.installer/world-console.fifo'
try:os.mkfifo(fifo,0o600)
except FileExistsError:pass
info=fifo.lstat()
if not stat.S_ISFIFO(info.st_mode) or info.st_uid!=os.getuid():raise RuntimeError('Unsafe console FIFO')
os.chmod(fifo,0o600)
fd=os.open(fifo,os.O_RDWR|os.O_NOFOLLOW)
os.dup2(fd,0,inheritable=True)
if fd!=0:os.close(fd)
shim=Path(__file__).resolve().parent/'console_input.so'
os.environ['LD_PRELOAD']=str(shim)
os.chdir(root/'server/bin')
os.execv(str(root/'server/bin/worldserver'),['worldserver','-c',str(root/'server/etc/worldserver.conf')])
