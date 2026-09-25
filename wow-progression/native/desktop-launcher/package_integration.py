"""Register this movable AppImage and its eye icon for the current user."""
import os
import shutil
from pathlib import Path

def register_appimage():
    if Path('/opt/cyclops-launcher/launch.sh').exists():return
    filename=os.environ.get('APPIMAGE')
    if not filename:return
    image=Path(filename).resolve()
    if not image.is_file():return
    data=Path(os.environ.get('XDG_DATA_HOME',str(Path.home()/'.local/share')))
    icon=data/'icons/hicolor/256x256/apps/cyclops-wow-progression.png'
    icon.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(Path(__file__).parent/'assets/eye.png',icon)
    entries=data/'applications';entries.mkdir(parents=True,exist_ok=True)
    escaped=str(image).replace('\\','\\\\').replace('"','\\"').replace('`','\\`').replace('$','\\$').replace('%','%%')
    (entries/'cyclops-wow-progression.desktop').write_text('[Desktop Entry]\nType=Application\nName=WoW Progression — Cyclops\nComment=Play and manage your Cyclops realm\nExec="'+escaped+'"\nIcon=cyclops-wow-progression\nTerminal=false\nCategories=Game;\nStartupNotify=true\n')
