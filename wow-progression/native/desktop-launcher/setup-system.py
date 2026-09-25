#!/usr/bin/python3
"""One-time native integration; never starts or stops a service."""
import os,subprocess,sys
from pathlib import Path
root=Path(sys.argv[1]).resolve()
assert os.geteuid()==0
assert (root/'desktop-launcher/console_host.py').is_file()
# systemd ExecStart quoting is not shell quoting.
def quote(value):return '"'+str(value).replace('\\','\\\\').replace('"','\\"').replace('%','%%')+'"'
folder=Path('/etc/systemd/system/ac-worldserver.service.d');folder.mkdir(exist_ok=True)
(folder/'cyclops-console.conf').write_text('[Service]\nExecStart=\nExecStart=/usr/bin/python3 '+quote(root/'desktop-launcher/console_host.py')+' '+quote(root)+'\n')
subprocess.run(['systemctl','daemon-reload'],check=True)
subprocess.run(['mysql'],input="GRANT SELECT (id, username) ON acore_auth.account TO 'cyclops_launcher'@'localhost';\nGRANT SELECT (id, username) ON acore_auth.account TO 'cyclops_launcher'@'127.0.0.1';\n",text=True,check=True)
print('Private account connection configured for the next server start; account identifiers readable.')
