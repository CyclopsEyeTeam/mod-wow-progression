"""Keep packaged GUI libraries away from host server and Wine processes."""
import json
import os

BUNDLE_KEYS = ('LD_LIBRARY_PATH','PYTHONHOME','PYTHONPATH','GI_TYPELIB_PATH','GSETTINGS_SCHEMA_DIR','GDK_PIXBUF_MODULE_FILE','GDK_PIXBUF_MODULEDIR','GIO_MODULE_DIR','GTK_PATH','XDG_DATA_DIRS')

def host_env():
    env = dict(os.environ)
    saved = env.get('CYCLOPS_HOST_ENV')
    if saved:
        for key, value in json.loads(saved).items():
            if value is None: env.pop(key, None)
            else: env[key] = value
    return env
