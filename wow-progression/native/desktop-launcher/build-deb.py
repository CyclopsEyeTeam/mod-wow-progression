#!/usr/bin/python3
"""Build a native Ubuntu/Zorin package from the editable launcher sources."""
import shutil,subprocess
from pathlib import Path
source=Path(__file__).resolve().parent
subprocess.run(['cc','-shared','-fPIC','-O2',str(source/'console_input.c'),'-ldl','-o',str(source/'console_input.so')],check=True)
stage=source.parent.parent/'work/deb-build'
if stage.exists():shutil.rmtree(stage)
app=stage/'opt/cyclops-launcher';app.mkdir(parents=True)
for path in source.iterdir():
    if path.name in ['__pycache__','tests','packaging']:continue
    if path.is_dir():shutil.copytree(path,app/path.name,ignore=shutil.ignore_patterns('__pycache__'))
    else:shutil.copy2(path,app/path.name)
control=stage/'DEBIAN';control.mkdir()
(control/'control').write_text('Package: cyclops-wow-progression\nVersion: 0.4.1\nArchitecture: amd64\nMaintainer: Cyclops Repack\nDepends: python3, python3-gi, gir1.2-gtk-3.0, gir1.2-webkit2-4.1, xdg-utils\nSection: games\nPriority: optional\nDescription: Cyclops WoW Progression launcher\n Native launcher with account selection and live local realm status.\n')
entries=stage/'usr/share/applications';entries.mkdir(parents=True)
(entries/'cyclops-wow-progression.desktop').write_text('[Desktop Entry]\nType=Application\nName=WoW Progression — Cyclops\nExec=/opt/cyclops-launcher/launch.sh\nIcon=cyclops-wow-progression\nTerminal=false\nCategories=Game;\nStartupNotify=true\nStartupWMClass=desktop.py\n')
icon=stage/'usr/share/icons/hicolor/256x256/apps';icon.mkdir(parents=True)
shutil.copy2(source/'assets/eye.png',icon/'cyclops-wow-progression.png')
subprocess.run(['dpkg-deb','--root-owner-group','--build',str(stage),str(source.parent/'cyclops-wow-progression_0.4.1_amd64.deb')],check=True)
