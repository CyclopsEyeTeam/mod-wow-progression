#!/usr/bin/env python3
"""Install the desktop files and add a guarded dispatcher to cyclops.sh."""
import argparse
import os
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

MARKER='# Cyclops desktop bridge v1.'


def patch_script(original,dispatcher):
    if MARKER in original:
        original=original[:original.index(MARKER)]+'main_menu\n'
    if not original.rstrip().endswith('\nmain_menu'):
        raise ValueError('Unrecognised launcher entry point; original script was not changed.')
    updated=original.rstrip()[:-len('main_menu')]+dispatcher
    # A Wine client must not inherit the operation lock after startup finishes.
    updated=updated.replace('nohup "$wine_bin" "$WOW_EXE" >/dev/null','nohup "$wine_bin" "$WOW_EXE" 9>&- >/dev/null')
    return updated


def install(root,entry_dir=None):
    here=Path(__file__).resolve().parent
    root=Path(root).resolve()
    source=root/'cyclops.sh'
    original=source.read_text()
    updated=patch_script(original,(here/'native-dispatch.sh').read_text())
    fd,tmp=tempfile.mkstemp(prefix='cyclops-check-',suffix='.sh')
    try:
        with os.fdopen(fd,'w') as f:f.write(updated)
        subprocess.run(['bash','-n',tmp],check=True)
    finally:os.unlink(tmp)
    destination=root/'desktop-launcher'
    if destination.resolve()!=here:
        destination.mkdir(exist_ok=True)
        for name in ['backend.py','desktop.py','job.py','install.py','native-dispatch.sh','account_flow.py','managed_account.py','guild_commands.py','guild_ui.py','setup-system.py','finish-install.sh','console_host.py','console_input.so','console_input.c','package_integration.py','runtime_env.py','askpass.py','app.js','index.html','launch.sh','README.md']:
            shutil.copy2(here/name,destination/name)
        shutil.copytree(here/'assets',destination/'assets',dirs_exist_ok=True)
        shutil.copytree(here/'runtime-bin',destination/'runtime-bin',dirs_exist_ok=True)
    backup=source.with_name('cyclops.sh.before-desktop-'+time.strftime('%Y%m%d-%H%M%S')+'.bak')
    shutil.copy2(source,backup)
    fd,tmp=tempfile.mkstemp(dir=root,prefix='.cyclops-gui-')
    try:
        with os.fdopen(fd,'w') as f:f.write(updated)
        os.chmod(tmp,source.stat().st_mode&0o777)
        os.replace(tmp,source)
    finally:
        if os.path.exists(tmp):os.unlink(tmp)
    entry_dir=Path(entry_dir or Path.home()/'.local/share/applications')
    entry_dir.mkdir(parents=True,exist_ok=True)
    # Desktop Entry Exec syntax uses its own quoting rules, not shell evaluation.
    executable=str(destination/'launch.sh').replace('\\','\\\\').replace('"','\\"').replace('`','\\`').replace('$','\\$').replace('%','%%')
    (entry_dir/'cyclops-wow-progression.desktop').write_text('[Desktop Entry]\nType=Application\nName=WoW Progression — Cyclops\nComment=Play and manage your Cyclops realm\nExec="'+executable+'"\nIcon='+str(destination/'assets/eye.png')+'\nTerminal=false\nCategories=Game;\nStartupNotify=true\n')
    print('Installed launcher:',destination)
    print('Original script backup:',backup)
    print('Desktop entry:',entry_dir/'cyclops-wow-progression.desktop')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('server_root');p.add_argument('--entry-dir');a=p.parse_args();install(a.server_root,a.entry_dir)
