#!/usr/bin/python3
"""Build on Ubuntu 24.04/Zorin 18 x86_64 with installed GTK/WebKitGTK 4.1.
Usage: python3 build-appimage.py /path/to/official/runtime-x86_64
Copies runtime libraries; never includes server data, credentials, or preferences.
"""
import hashlib, os, re, shutil, subprocess, sys
from pathlib import Path
import gi
gi.require_version('GIRepository','2.0')
from gi.repository import GIRepository
source=Path(__file__).resolve().parent
build=source.parent.parent/'work/appimage-build'
app=build/'Cyclops.AppDir'
if app.exists():shutil.rmtree(app)
app.mkdir(parents=True)
libs=app/'usr/lib/x86_64-linux-gnu';libs.mkdir(parents=True)
def copy(src,dst):
    src=Path(src);dst=Path(dst);dst.parent.mkdir(parents=True,exist_ok=True)
    if src.is_dir():shutil.copytree(src,dst,dirs_exist_ok=True,ignore=shutil.ignore_patterns('__pycache__','*.pyc'))
    else:shutil.copy2(src,dst,follow_symlinks=True)
for name in ['backend.py','desktop.py','job.py','account_flow.py','managed_account.py','guild_commands.py','guild_ui.py','setup-system.py','finish-install.sh','console_host.py','console_input.so','console_input.c','package_integration.py','runtime_env.py','askpass.py','app.js','index.html','assets','runtime-bin','native-dispatch.sh','install.py','README.md','launch.sh']:
    copy(source/name,app/'app'/name)
# Ship editable author-supplied scripts for a new server; preserve existing scripts at runtime.
from install import patch_script
for name in ['cyclops.sh','install-wow-native.sh','uninstall-wow-native.sh']:
    copy(source/'native-scripts'/name,app/name)
launcher=app/'cyclops.sh'
launcher.write_text(patch_script(launcher.read_text(),(source/'native-dispatch.sh').read_text()))
copy('/usr/bin/python3.12',app/'usr/bin/python3.12')
copy('/usr/lib/python3.12',app/'usr/lib/python3.12')
for name in ['gi','cairo']:copy('/usr/lib/python3/dist-packages/'+name,app/'usr/lib/python3/dist-packages'/name)
repo=GIRepository.Repository.get_default()
for name,version in [('Gtk','3.0'),('WebKit2','4.1'),('GdkPixbuf','2.0')]:repo.require(name,version,0)
seeds=[]
for name in repo.get_loaded_namespaces():
    path=Path(repo.get_typelib_path(name));copy(path,libs/'girepository-1.0'/path.name)
    seeds += [Path('/usr/lib/x86_64-linux-gnu')/n for n in (repo.get_shared_library(name) or '').split(',') if n]
copy('/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1',app/'libexec/webkit2gtk-4.1')
copy('/usr/lib/x86_64-linux-gnu/gdk-pixbuf-2.0',libs/'gdk-pixbuf-2.0')
for name in ['libdconfsettings.so','libgiognutls.so']:
    copy('/usr/lib/x86_64-linux-gnu/gio/modules/'+name,libs/'gio/modules'/name)
copy('/usr/share/glib-2.0/schemas',app/'usr/share/glib-2.0/schemas')
copy('/usr/share/mime',app/'usr/share/mime')
copy('/usr/share/icons/Adwaita',app/'usr/share/icons/Adwaita')
# Dynamic dependencies of Python extensions and WebKit helper processes too.
seeds += [p for p in app.rglob('*') if p.is_file() and p.open('rb').read(4)==b'\x7fELF']
exclude=re.compile(r'^(?:ld-linux.*|lib(?:c|m|pthread|dl|rt|resolv|util|anl)\.so\..*)$')
seen=set();origins=[]
while seeds:
    path=seeds.pop()
    if str(path) in seen:continue
    seen.add(str(path))
    if not path.exists():raise RuntimeError('Missing dependency '+str(path))
    if not path.is_relative_to(app) and not exclude.match(path.name):
        copy(path,libs/path.name);origins.append(path)
    output=subprocess.run(['ldd',str(path)],capture_output=True,text=True).stdout
    if 'not found' in output:raise RuntimeError(output)
    for dep in re.findall(r'=> (/\S+)',output):
        d=Path(dep)
        if not exclude.match(d.name):seeds.append(d)
# WebKit's release binaries use a compile-time helper path. Replace that path
# with an equal-length relative path; AppRun keeps cwd at AppDir.
old=b'/usr/lib/x86_64-linux-gnu/webkit2gtk-4.1'
short=b'./libexec/webkit2gtk-4.1'
new=b'.'+b'/'*(len(old)-len(short)+1)+b'libexec/webkit2gtk-4.1'
assert len(new)==len(old)
for path in [libs/'libwebkit2gtk-4.1.so.0',*list((app/'libexec').rglob('*'))]:
    if path.is_file():
        data=path.read_bytes()
        if old in data:path.write_bytes(data.replace(old,new))
# Retain copyright notices for bundled distribution packages.
packages=set()
for path in [*origins,Path('/usr/bin/python3.12'),Path('/usr/lib/python3/dist-packages/gi/__init__.py')]:
    found=subprocess.run(['dpkg-query','-S',str(path)],capture_output=True,text=True).stdout
    for line in found.splitlines():
        if ': /' in line:packages.add(line.split(': /')[0].split(':')[0])
for package in sorted(packages):
    notice=Path('/usr/share/doc')/package/'copyright'
    if notice.exists():copy(notice,app/'usr/share/doc'/package/'copyright')
(app/'BUNDLED-PACKAGES.txt').write_text('\n'.join(sorted(packages))+'\n')
copy(source/'packaging/AppRun',app/'AppRun');os.chmod(app/'AppRun',0o755)
copy(source/'assets/eye.png',app/'cyclops.png')
(app/'cyclops.desktop').write_text('[Desktop Entry]\nType=Application\nName=WoW Progression — Cyclops\nExec=AppRun\nIcon=cyclops\nTerminal=false\nCategories=Game;\n')
(app/'.DirIcon').symlink_to('cyclops.png')
# A FUSE type-2 runtime plus SquashFS is the standard AppImage format.
runtime=Path(sys.argv[1]);data=runtime.read_bytes()
if data[:4]!=b'\x7fELF' or data[8:11]!=b'AI\x02':raise RuntimeError('Expected official x86_64 type-2 AppImage runtime')
image=source.parent/'Cyclops-WoW-Progression-x86_64.AppImage'
squash=build/'payload.squashfs'
if squash.exists():squash.unlink()
subprocess.run(['mksquashfs',str(app),str(squash),'-noappend','-comp','zstd','-all-root','-processors','2','-quiet'],check=True)
temporary=image.with_suffix('.AppImage.building')
with temporary.open('wb') as out:
    out.write(data)
    with squash.open('rb') as inp:shutil.copyfileobj(inp,out)
os.chmod(temporary,0o755)
os.replace(temporary,image)
image.with_suffix('.AppImage.sha256').write_text(hashlib.sha256(image.read_bytes()).hexdigest()+'  '+image.name+'\n')
print('Built',image,'(',round(image.stat().st_size/1024**2),'MiB )')
