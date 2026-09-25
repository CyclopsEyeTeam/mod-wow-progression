import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from runtime_env import host_env
from package_integration import register_appimage

def register_portable():
    exists=Path.exists
    with patch.object(Path,'exists',lambda path:False if str(path)=='/opt/cyclops-launcher/launch.sh' else exists(path)):
        register_appimage()

class PackageTests(unittest.TestCase):
    def test_host_environment_restores_absence_and_values(self):
        with patch.dict(os.environ,{'LD_LIBRARY_PATH':'/bundle/lib','PYTHONHOME':'/bundle/usr','CYCLOPS_HOST_ENV':json.dumps({'LD_LIBRARY_PATH':'/original/lib','PYTHONHOME':None})}):
            env=host_env()
            self.assertEqual(env['LD_LIBRARY_PATH'],'/original/lib')
            self.assertNotIn('PYTHONHOME',env)
            self.assertEqual(os.environ['PYTHONHOME'],'/bundle/usr')

    def test_registration_handles_spaces_and_refreshes_moved_path(self):
        with tempfile.TemporaryDirectory() as d:
            data=Path(d)/'data';image=Path(d)/'Cyclops Eye.AppImage';image.touch()
            with patch.dict(os.environ,{'APPIMAGE':str(image),'XDG_DATA_HOME':str(data)}):register_portable()
            entry=data/'applications/cyclops-wow-progression.desktop'
            self.assertIn('Exec="'+str(image)+'"',entry.read_text())
            self.assertIn('Terminal=false',entry.read_text())
            self.assertTrue((data/'icons/hicolor/256x256/apps/cyclops-wow-progression.png').is_file())
            moved=Path(d)/'Moved.AppImage';image.rename(moved)
            with patch.dict(os.environ,{'APPIMAGE':str(moved),'XDG_DATA_HOME':str(data)}):register_portable()
            self.assertIn('Exec="'+str(moved)+'"',entry.read_text())
            self.assertNotIn(str(image),entry.read_text())
