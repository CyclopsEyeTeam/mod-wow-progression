#!/usr/bin/env python3
"""Cyclops GTK/WebKit desktop shell. No HTTP listener or remote web content."""
import argparse
import json
import os
import re
import subprocess
import sys
import threading
import time
import uuid
from pathlib import Path

import gi
gi.require_version('Gtk','3.0')
gi.require_version('WebKit2','4.1')
from gi.repository import Gtk, WebKit2, GLib, Gdk, GdkPixbuf
from backend import Backend, atomic_json
from account_flow import validate_account
from runtime_env import host_env

HERE=Path(__file__).resolve().parent

class Launcher:
    def __init__(self,config_dir=None,smoke=False):
        self.backend=Backend(config_dir)
        self.busy=False
        self.selection_revision=0
        self.last=None
        self.job=None
        self.job_action=None
        self.stop_after_account=False
        self.terminal=None
        self.smoke=smoke
        self.errors=[]
        self.window=Gtk.Window(title='WoW Progression — Cyclops Edition')
        self.window.set_default_size(1260,950)
        self.window.set_position(Gtk.WindowPosition.CENTER)
        self.window.connect('delete-event',self.close)
        self.window.connect('destroy',lambda *_:Gtk.main_quit())
        self.window.set_icon_from_file(str(HERE/'assets/eye.png'))
        manager=WebKit2.UserContentManager()
        manager.register_script_message_handler('cyclops')
        manager.connect('script-message-received::cyclops',self.message)
        self.web=WebKit2.WebView.new_with_user_content_manager(manager)
        settings=self.web.get_settings()
        settings.set_enable_developer_extras(smoke)
        settings.set_enable_page_cache(False)
        self.web.connect('decide-policy',self.policy)
        self.web.connect('load-changed',self.loaded)
        self.web.connect('load-failed',lambda *args:self.errors.append('Page load failed'))
        self.window.add(self.web)
        self.web.load_uri((HERE/'index.html').as_uri())
        self.window.show_all()
        GLib.timeout_add_seconds(5,self.refresh)
        GLib.timeout_add_seconds(1,self.poll_job)

    def policy(self,web,decision,kind):
        if kind in (WebKit2.PolicyDecisionType.NAVIGATION_ACTION,WebKit2.PolicyDecisionType.NEW_WINDOW_ACTION):
            uri=decision.get_navigation_action().get_request().get_uri()
            if uri!=(HERE/'index.html').as_uri(): decision.ignore(); return True
        return False

    def loaded(self,web,event):
        if event==WebKit2.LoadEvent.FINISHED:
            self.send('images',self.backend.images())
            self.refresh()
            if self.smoke: GLib.timeout_add_seconds(3,self.capture_smoke)

    def send(self,kind,value):
        script='window.Cyclops.receive('+json.dumps(kind)+','+json.dumps(value)+');'
        self.web.run_javascript(script,None,None,None)

    def notify(self,text): self.send('notice',text)

    def refresh(self):
        if self.smoke and self.last is not None: return True
        if self.busy or not self.window.get_visible(): return True
        self.busy=True
        revision=self.selection_revision
        def work():
            try: data=self.backend.snapshot()
            except Exception as e: data={'fatal':str(e)}
            GLib.idle_add(self.refreshed,data,revision)
        threading.Thread(target=work,daemon=True).start()
        return True

    def refreshed(self,data,revision=None):
        self.busy=False
        if revision is not None and revision!=self.selection_revision:
            self.refresh();return False
        self.last=data
        self.send('snapshot',data)
        return False

    def message(self,manager,result):
        try:
            msg=json.loads(result.get_js_value().to_string())
            name=msg['action']; value=msg.get('value')
            if name=='refresh': self.refresh()
            elif name=='choose-client': self.choose_folder('client_dir','Choose WoW 3.3.5a client folder')
            elif name=='choose-server': self.choose_folder('server_root','Choose Cyclops server folder')
            elif name in ('account','character'):
                if name=='account':self.backend.select_account(value)
                else:self.backend.select_character(value)
                self.selection_revision+=1
                self.refresh()
            elif name=='image': self.choose_image(value)
            elif name=='auto-play':
                self.backend.config['auto_play']=bool(value);self.backend.save()
            elif name=='scan-client': self.scan_client()
            elif name=='verify-patch': self.scan_client(verify=True)
            elif name=='patch-hash': self.patch_hash()
            elif name=='operation': self.operation(value)
            elif name=='create-account': self.create_account()
            elif name=='population':
                target=int(value)
                if target<0 or target>5000: raise ValueError('Population must be between 0 and 5000.')
                self.operation('population',str(target))
            elif name in ('guild-rename','guild-rename-member','guild-custom','guild-action','guild-image-remove'):
                import guild_ui
                if name=='guild-rename':guild_ui.rename(self)
                elif name=='guild-rename-member':guild_ui.rename(self,value)
                elif name=='guild-custom':guild_ui.create_roster(self)
                elif name=='guild-image-remove':guild_ui.remove_image(self)
                else:guild_ui.submit(self,value['action'],value.get('payload',{}))

            elif name=='open-addons': self.open_folder(Path(self.backend.config['client_dir'])/'Interface/AddOns')
            elif name=='open-logs': self.open_folder(self.backend.root/'logs')
            elif name=='advanced-config': self.open_folder(self.backend.root/'server/etc/modules')
            else: raise ValueError('Unknown launcher request')
        except Exception as e: self.notify(str(e))

    def confirm(self,title,detail):
        dialog=Gtk.MessageDialog(transient_for=self.window,modal=True,message_type=Gtk.MessageType.QUESTION,buttons=Gtk.ButtonsType.OK_CANCEL,text=title)
        dialog.format_secondary_text(detail)
        answer=dialog.run();dialog.destroy()
        return answer==Gtk.ResponseType.OK

    def choose_folder(self,key,title):
        if self.job: self.notify('Wait for the current operation before changing folders.');return
        dialog=Gtk.FileChooserDialog(title=title,parent=self.window,action=Gtk.FileChooserAction.SELECT_FOLDER)
        dialog.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Select',Gtk.ResponseType.OK)
        if dialog.run()==Gtk.ResponseType.OK:
            path=Path(dialog.get_filename()).resolve()
            valid=any((path/n).is_file() for n in ['Wow.exe','WoW.exe']) if key=='client_dir' else (path/'cyclops.sh').is_file()
            if key=='server_root' and not valid and not any(path.iterdir()):
                valid=self.confirm('Use this empty folder for a new server?', 'After selection, use Install / Resume. This uses the existing native installer and system services.')
            if valid:
                self.backend.config[key]=str(path)
                self.backend._client_cache=None
                self.backend.save()
                if key=='server_root': self.backend.config['character_guid']=0;self.backend.save()
                self.refresh()
            else: self.notify('The chosen folder is missing '+('Wow.exe.' if key=='client_dir' else 'cyclops.sh.'))
        dialog.destroy()

    def choose_image(self,kind):
        if kind not in ('player','guild'): return
        char=(self.last or {}).get('game',{}).get('character') or {}
        identity=char.get('guid') if kind=='player' else char.get('guild_id')
        if not identity: self.notify('Choose a character with '+('a guild' if kind=='guild' else 'available game data')+' first.');return
        dialog=Gtk.FileChooserDialog(title='Set '+kind+' image',parent=self.window,action=Gtk.FileChooserAction.OPEN)
        dialog.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Choose',Gtk.ResponseType.OK)
        filter_=Gtk.FileFilter();filter_.set_name('Images');filter_.add_pixbuf_formats();dialog.add_filter(filter_)
        if dialog.run()==Gtk.ResponseType.OK:
            try:
                path=Path(dialog.get_filename())
                if path.stat().st_size>20_000_000: raise ValueError('Choose an image under 20 MB.')
                pix=GdkPixbuf.Pixbuf.new_from_file_at_scale(str(path),400,400,True)
                folder=self.backend.directory/'images';folder.mkdir(parents=True,exist_ok=True,mode=0o700)
                key=kind+':'+str(identity)
                name=kind+'-'+str(identity)+'.png'
                pix.savev(str(folder/name),'png',[],[])
                os.chmod(folder/name,0o600)
                self.backend.config['images'][key]=name;self.backend.save()
                self.send('images',self.backend.images())
                self.notify('Saved custom '+kind+' image.')
            except Exception as e: self.notify('Could not save image: '+str(e))
        dialog.destroy()

    def scan_client(self,verify=False):
        if self.busy: self.notify('Please wait for the current refresh.');return
        self.busy=True
        self.notify('Verifying patch checksum…' if verify else 'Scanning client addons…')
        def work():
            try: result=self.backend.client(force=True,verify=verify)
            except Exception as e: result={'valid':False,'addons':[],'patch':{'status':'not_checked'},'error':str(e)}
            GLib.idle_add(self.client_done,result)
        threading.Thread(target=work,daemon=True).start()

    def client_done(self,result):
        self.busy=False
        self.send('client',result)
        if self.last: self.last['client']=result
        self.notify(result.get('error') or 'Client scan complete.')
        return False

    def patch_hash(self):
        dialog=Gtk.Dialog(title='Expected Patch-Z SHA-256',transient_for=self.window,modal=True)
        dialog.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Save',Gtk.ResponseType.OK)
        entry=Gtk.Entry();entry.set_width_chars(66);entry.set_text(self.backend.config.get('patch_sha256',''))
        box=dialog.get_content_area();box.set_spacing(12);box.set_border_width(18)
        box.add(Gtk.Label(label='Paste the trusted SHA-256 supplied with your repack release.\nLeave blank to remove it.'))
        box.add(entry);dialog.show_all()
        if dialog.run()==Gtk.ResponseType.OK:
            value=entry.get_text().strip().lower()
            if value and not re.fullmatch('[0-9a-f]{64}',value): self.notify('SHA-256 must contain exactly 64 hexadecimal characters.')
            else:
                self.backend.config['patch_sha256']=value;self.backend._client_cache=None;self.backend.save();self.refresh()
        dialog.destroy()

    def operation(self,action,argument=None):
        if self.job:
            if action=='stop' and self.job_action in ('account','guild'):
                if self.confirm('Cancel the current request and stop the server?','Both worldserver and authentication will stop.'):
                    self.stop_after_account=True;self.terminal.terminate()
                return
            self.notify('A server operation is already running.');return
        allowed={'start','stop','restart','play','backup','update','rebuild','population','database-restart','repair-reader','install'}
        if action not in allowed: raise ValueError('Unsupported operation')
        lifecycle=(self.last or {}).get('lifecycle',{})
        if action=='play' and not (self.last or {}).get('client',{}).get('valid'): raise ValueError('Choose the WoW folder in Settings before playing.')
        if action=='play':
            if self.backend.lifecycle().get('state')!='READY':
                self.notify('Start the server and wait until it is fully ready before playing.');return
            argument=self.backend.config['client_dir']
        disruptive={'stop':'Stop the world and authentication services?','restart':'Restart the server?','update':'Back up, update sources, rebuild, and restart?','rebuild':'Rebuild the server and modules?','population':'Apply world population '+str(argument)+'?','database-restart':'Restart the database safely?','install':'Install or resume the native server?' }
        if action in disruptive and not self.confirm(disruptive[action],'Players may be disconnected. Population changes preserve progression-owned level settings. Logs will remain available in the launcher.'): return
        if self.smoke: raise ValueError('Operations are disabled in smoke-test mode.')
        self.start_hidden(action,argument)

    def start_hidden(self,action,argument=None,credentials=None,context=None):
        job=self.backend.directory/'jobs'/uuid.uuid4().hex
        job.mkdir(parents=True,mode=0o700)
        record={'root':str(self.backend.root),'action':action,'argument':argument}
        if context:record.update(context)
        if action=='play':
            prefix=self.backend.config.get('wine_prefix') or os.environ.get('WINEPREFIX')
            candidate=Path(self.backend.config['client_dir']).parent/'WineGames'
            if not prefix and (candidate/'system.reg').is_file() and (candidate/'drive_c').is_dir():prefix=str(candidate)
            if prefix:record['wine_prefix']=prefix
        if action=='install':
            installer=self.backend.root/'install-wow-native.sh'
            if not installer.is_file():installer=HERE.parent/'install-wow-native.sh'
            if not installer.is_file():installer=HERE/'native-scripts/install-wow-native.sh'
            if not installer.is_file():raise ValueError('The native installer is not available beside this app or in the server folder.')
            record['installer']=str(installer)
        atomic_json(job/'request.json',record)
        self.terminal=subprocess.Popen([sys.executable,str(HERE/'job.py'),str(job)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,bufsize=1)
        self.job=job
        self.job_action=action
        self.terminal.stdin.write(json.dumps(credentials or {})+'\n');self.terminal.stdin.flush()
        self.send('job',{'running':True,'action':action,'log':'Starting operation…'})
        if action=='guild':
            self.notify({'save':'Saving custom roster…','gear':'Reconciling earned equipment…','canonical':'Assembling canonical raid…','assemble':'Assembling custom roster…','resolve':'Checking roster availability…','rename-guild':'Renaming guild…','rename-member':'Renaming member…'}.get(record.get('guild_action'),'Working on guild…'))
        def read_events():
            for line in self.terminal.stdout:
                try:event=json.loads(line)
                except ValueError:continue
                GLib.idle_add(self.operation_event,event,job)
        threading.Thread(target=read_events,daemon=True).start()

    def operation_event(self,event,job):
        if self.job!=job:return False
        kind=event.get('kind')
        if kind=='progress':self.send('progress',event.get('text','Working…'))
        elif kind=='prompt':
            dialog=Gtk.Dialog(title='Cyclops setup',transient_for=self.window,modal=True)
            dialog.add_buttons('Cancel operation',Gtk.ResponseType.CANCEL,'Continue',Gtk.ResponseType.OK)
            box=dialog.get_content_area();box.set_border_width(18);box.set_spacing(12)
            label=Gtk.Label(label=event.get('text','Continue?'));label.set_line_wrap(True);label.set_max_width_chars(70);box.add(label)
            entry=Gtk.Entry();entry.set_activates_default(True);box.add(entry);dialog.set_default_response(Gtk.ResponseType.OK);dialog.show_all();response=dialog.run()
            answer=entry.get_text();dialog.destroy()
            if self.job==job and self.terminal.poll() is None:
                self.terminal.stdin.write(json.dumps({'answer':answer,'cancel':response!=Gtk.ResponseType.OK})+'\n');self.terminal.stdin.flush()
        elif kind=='done':
            self.send('job',{'running':False,'log':event.get('message','Operation finished'),'exit_code':event.get('exit_code',1)})
            self.job=None;self.refresh()
            if self.stop_after_account:
                self.stop_after_account=False;self.start_hidden('stop');return False
            if event.get('action')=='install' and event.get('exit_code')==0:
                self.notify('Server installed. Click Start Server, wait for Ready, then Create Account.')
            elif event.get('action') in ('account','guild'):
                dialog=Gtk.MessageDialog(transient_for=self.window,modal=True,message_type=Gtk.MessageType.INFO,buttons=Gtk.ButtonsType.OK,text=event.get('message','Account operation finished.'))
                dialog.run();dialog.destroy()
        return False

    def create_account(self):
        if self.job:self.notify('Wait for the current operation to finish.');return
        if self.backend.lifecycle().get('state')!='READY':
            self.notify('Start the server and wait until it is fully ready before creating an account.');return
        script=self.backend.root/'cyclops.sh'
        if not script.is_file() or 'account-console)' not in script.read_text():
            self.notify('Account console integration is not installed for this server.');return
        dialog=Gtk.Dialog(title='Create WoW Account',transient_for=self.window,modal=True)
        dialog.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Create Account',Gtk.ResponseType.OK)
        box=dialog.get_content_area();box.set_border_width(22);box.set_spacing(12)
        name=Gtk.Entry();name.set_placeholder_text('Username (1–17 letters, numbers, underscores)');name.set_max_length(17)
        password=Gtk.Entry();password.set_placeholder_text('Password (1–16 characters)');password.set_visibility(False);password.set_max_length(16)
        confirm=Gtk.Entry();confirm.set_placeholder_text('Repeat password');confirm.set_visibility(False);confirm.set_max_length(16)
        gm=Gtk.CheckButton(label='GM account — administrator level 3 on all realms')
        for widget in [Gtk.Label(label='Username'),name,Gtk.Label(label='Password'),password,confirm,gm]:box.add(widget)
        label=Gtk.Label(label='Creates the account on your running server. Players stay connected. GM grants administrator level 3 on all realms.');label.set_line_wrap(True);label.set_max_width_chars(60);box.add(label)
        error=Gtk.Label();error.set_line_wrap(True);box.add(error)
        dialog.show_all()
        while dialog.run()==Gtk.ResponseType.OK:
            try:
                user,pwd=validate_account(name.get_text().strip(),password.get_text())
                if pwd!=confirm.get_text():raise ValueError('Passwords do not match.')
                if self.smoke:raise ValueError('Account writes are disabled in smoke tests.')
                credentials={'name':user,'password':pwd,'gm':gm.get_active()}
                password.set_text('');confirm.set_text('');dialog.destroy()
                if self.backend.lifecycle().get('state')!='READY':
                    self.notify('The server is no longer ready. Start it and wait before creating an account.');return
                self.start_hidden('account',credentials=credentials)
                return
            except ValueError as e:error.set_text(str(e))
        password.set_text('');confirm.set_text('');dialog.destroy()

    def poll_job(self):
        if self.job and self.terminal.poll() is not None:
            # Schedule after pending stdout events to avoid losing the normal done event.
            GLib.timeout_add(250,self.check_worker_exit,self.job)
        return True

    def check_worker_exit(self,job):
        if self.job==job:
            try:
                result=json.loads((job/'result.json').read_text())
            except (OSError,ValueError):
                result={'exit_code':1,'message':'Operation ended unexpectedly. Check server status.'}
            self.operation_event({'kind':'done',**result},job)
        return False

    def open_folder(self,path):
        if not path.is_dir(): self.notify('Folder does not exist: '+str(path));return
        subprocess.Popen(['xdg-open',str(path)],env=host_env())

    def close(self,*_):
        if self.job:
            self.notify('An operation is running. Keep the launcher open until it finishes.')
            return True
        return False

    def capture_smoke(self):
        # The smoke run only loads the local UI and reads state. It never starts services.
        script="JSON.stringify({title:document.title, tabs:document.querySelectorAll('[data-tab]').length, ready:!!window.Cyclops, overflow:document.documentElement.scrollWidth>innerWidth})"
        def done(web,result,*_):
            try: print('UI_SMOKE',web.run_javascript_finish(result).get_js_value().to_string(),flush=True)
            except Exception as e: print('UI_SMOKE_ERROR',str(e),flush=True)
            pix=Gdk.pixbuf_get_from_window(self.window.get_window(),0,0,self.window.get_allocated_width(),self.window.get_allocated_height())
            try:
                self.backend.directory.mkdir(parents=True,exist_ok=True)
                if pix: pix.savev(str(self.backend.directory/'smoke.png'),'png',[],[])
            finally: self.window.destroy()
        self.web.run_javascript(script,None,done,None)
        return False

if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--config-dir');parser.add_argument('--smoke-test',action='store_true');args=parser.parse_args()
    if not args.smoke_test and not args.config_dir:
        try:
            from package_integration import register_appimage
            register_appimage()
        except OSError: pass  # Menu registration must not prevent launching.
    app=Launcher(args.config_dir,args.smoke_test)
    Gtk.main()
