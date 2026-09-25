"""Local, read-only game data and client inspection for the Cyclops desktop UI."""
from __future__ import annotations
from runtime_env import host_env
import base64
import hashlib
import json
import os
import re
import shlex
import subprocess
import tempfile
import time
from collections import Counter, deque
from pathlib import Path

DEFAULT_ROOT = '/mnt/e0c1f9cf-dfe9-4135-9aa1-9697141a36d9/wow-server-playerbots-native'
CLASSES = {1:'Warrior',2:'Paladin',3:'Hunter',4:'Rogue',5:'Priest',6:'Death Knight',7:'Shaman',8:'Mage',9:'Warlock',11:'Druid'}
RACES = {1:'Human',2:'Orc',3:'Dwarf',4:'Night Elf',5:'Undead',6:'Tauren',7:'Gnome',8:'Troll',10:'Blood Elf',11:'Draenei'}
PROGRESSION_FIELDS = 'managedGuildId ownerGuid realGuildId guildName statusVersion bracket currentRaidKey currentRaidName raidActive raidPhase bossCount bossRequired clearCount requiredClears nextObjective nextUnlock guildGearTier guildGearStage rosterTotal rosterActive rosterBench rosterVeteran rosterOnline rosterAlive rosterGrouped updatedAt'.split()


def atomic_json(path: Path, value):
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    fd, name = tempfile.mkstemp(dir=path.parent, prefix=path.name+'.')
    try:
        with os.fdopen(fd, 'w') as f:
            json.dump(value, f, indent=2)
            f.flush()
            os.fsync(f.fileno())
        os.replace(name, path)
    finally:
        if os.path.exists(name): os.unlink(name)


def shell_settings(path):
    """Parse saved assignments as data; never source/execute a settings file."""
    result = {}
    try:
        for line in Path(path).read_text().splitlines():
            key, sep, value = line.partition('=')
            if sep and re.fullmatch(r'[A-Z_]+', key):
                try:
                    words = shlex.split(value)
                    if len(words) == 1: result[key] = words[0]
                except ValueError: pass
    except OSError: pass
    return result


class Backend:
    def __init__(self, config_dir=None):
        self.directory = Path(config_dir or Path(os.environ.get('XDG_CONFIG_HOME', Path.home()/'.config'))/'cyclops-wow-progression')
        self.path = self.directory/'desktop.json'
        self.config = {'server_root':os.environ.get('WOW_ROOT',DEFAULT_ROOT),'client_dir':'','wine_prefix':'','character_guid':0,'account_id':0,'account_characters':{},'auto_play':False,'images':{},'patch_sha256':''}
        legacy = shell_settings(self.directory/'launcher.conf')
        self.config['client_dir'] = legacy.get('WOW_GAME_DIR','')
        try: self.config['character_guid'] = int(legacy.get('MAIN_CHARACTER_GUID',0))
        except ValueError: pass
        try:
            saved = json.loads(self.path.read_text())
            if isinstance(saved,dict): self.config.update({k:v for k,v in saved.items() if k in self.config})
        except (OSError,ValueError): pass
        self.config['images'] = self.config['images'] if isinstance(self.config['images'],dict) else {}
        self._client_cache = None

    @property
    def root(self): return Path(self.config['server_root'])

    def save(self): atomic_json(self.path,self.config)

    def sql(self, query):
        cnf = self.root/'.installer/mysql-launcher-readonly.cnf'
        if not cnf.is_file(): raise RuntimeError('Read-only database access is not set up. Use Settings → Repair read-only access.')
        try:
            p = subprocess.run(['mysql',f'--defaults-extra-file={cnf}','--connect-timeout=3','--batch','--raw','--skip-column-names','acore_characters'], env=host_env(),input=query,text=True,capture_output=True,timeout=8)
        except (OSError,subprocess.TimeoutExpired): raise RuntimeError('The read-only game database did not respond.')
        if p.returncode: raise RuntimeError('Game data unavailable. Check the database and read-only account in Settings.')
        return [json.loads(line) for line in p.stdout.splitlines() if line.strip()]

    def lifecycle(self):
        script = self.root/'cyclops.sh'
        try:
            if '--gui-state)' not in script.read_text(): return {'state':'UNAVAILABLE','detail':'Desktop bridge not installed in cyclops.sh.'}
            p = subprocess.run(['bash',str(script),'--gui-state'],env={**host_env(),'WOW_ROOT':str(self.root)},capture_output=True,text=True,timeout=12)
            if p.returncode: return {'state':'UNAVAILABLE','detail':'Could not refresh launcher readiness. Check Settings and logs.'}
            data = dict(line.split('=',1) for line in p.stdout.splitlines() if '=' in line)
            state = data.get('STATE')
            if data.get('CYCLOPS_STATE_VERSION')!='1' or state not in ('STOPPED','STARTING','READY','FAILED'):
                return {'state':'UNAVAILABLE','detail':'Unrecognised launcher state.'}
            return {'state':state,'detail':data.get('DETAIL','').replace('_',' '),'observed_at':time.time(),'reported_at':data.get('UPDATED_AT'),'invocation':data.get('WORLD_INVOCATION_ID'),'mysql':data.get('MYSQL_ACTIVE')=='1','auth':data.get('AUTHSERVER_ACTIVE')=='1','world':data.get('WORLDSERVER_ACTIVE')=='1'}
        except (OSError,subprocess.TimeoutExpired): return {'state':'UNAVAILABLE','detail':'Launcher status timed out or is unavailable.'}

    def accounts(self):
        prefix='rndbot'
        try:
            matches=re.findall(r'^\s*AiPlayerbot.RandomBotAccountPrefix\s*=\s*"([^"\n]+)"',(self.root/'server/etc/modules/playerbots.conf').read_text(),re.M)
            if matches:prefix=matches[-1]
        except OSError:pass
        # Only public account identifiers are granted to the launcher, never credentials.
        literal='0x'+prefix.encode().hex()
        return self.sql(f"SELECT JSON_OBJECT('id',a.id,'name',a.username) FROM acore_auth.account a WHERE LEFT(LOWER(a.username),{len(prefix)})<>LOWER({literal}) ORDER BY a.id;")

    def select_account(self,account):
        account=int(account)
        if account not in {int(a['id']) for a in self.accounts()}:raise ValueError('Account is not available.')
        self.config['account_id']=account
        self.config['character_guid']=int(self.config.get('account_characters',{}).get(str(account),0))
        self.save()

    def select_character(self,guid):
        guid=int(guid);account=int(self.config.get('account_id',0))
        if not 0<guid<=4294967295 or account<=0:raise ValueError('Choose an account first.')
        rows=self.sql(f"SELECT JSON_OBJECT('guid',guid) FROM characters WHERE guid={guid} AND account={account} AND deleteDate IS NULL;")
        if not rows:raise ValueError('That character does not belong to the selected account.')
        self.config['character_guid']=guid
        self.config.setdefault('account_characters',{})[str(account)]=guid
        self.save()

    def game(self):
        result = {'account':None,'accounts':[],'character':None,'progression':None,'characters':[],'roster':[],'error':'','progression_error':''}
        try:
            accounts=self.accounts();result['accounts']=accounts
            account=int(self.config.get('account_id',0))
            if not account:
                result['error']='Choose your account to display its characters.'
                return result
            chosen=next((a for a in accounts if int(a['id'])==account),None)
            if not chosen:
                result['error']='Selected account is unavailable. Choose another account.'
                return result
            result['account']=chosen
            selected = int(self.config.get('character_guid',0))
            characters = self.sql(f"SELECT JSON_OBJECT('guid',guid,'name',name,'level',level,'online',online) FROM characters WHERE account={account} AND deleteDate IS NULL ORDER BY online DESC,logout_time DESC;")
            result['characters'] = characters
            if not characters:
                result['error']='No characters on this account yet. Create a character in WoW.'
                return result
            if selected not in {int(c['guid']) for c in characters}:selected=int(characters[0]['guid'])
            rows = self.sql(f"""SELECT JSON_OBJECT('guid',c.guid,'name',c.name,'level',c.level,'xp',c.xp,'class',c.class,'race',c.race,'online',c.online,'played',c.totaltime,'guild_id',g.guildid,'guild',g.name,'guild_members',(SELECT COUNT(*) FROM guild_member x WHERE x.guildid=g.guildid)) FROM characters c LEFT JOIN guild_member gm ON gm.guid=c.guid LEFT JOIN guild g ON g.guildid=gm.guildid WHERE c.guid={selected} AND c.account={account} AND c.deleteDate IS NULL;""")
            if not rows:
                result['error']='Selected character no longer exists. Choose another character.'
                return result
            result['character'] = rows[0]
            result['character']['class_name'] = CLASSES.get(rows[0]['class'],'Unknown class')
            result['character']['race_name'] = RACES.get(rows[0]['race'],'Unknown race')
            try:
                fields = ','.join(f"'{f}',`{f}`" for f in PROGRESSION_FIELDS)
                projection = self.sql(f'SELECT JSON_OBJECT({fields}) FROM wow_progression_launcher_status WHERE ownerGuid={selected};')
                if projection:
                    result['progression'] = projection[0]
                    result['progression']['age'] = max(0,int(time.time())-int(projection[0]['updatedAt']))
                else: result['progression_error']='No progression snapshot for this character yet.'
            except RuntimeError: result['progression_error']='Progression snapshot unavailable.'
            guild = rows[0].get('guild_id')
            if guild:
                result['roster'] = self.sql(f"SELECT JSON_OBJECT('name',c.name,'level',c.level,'class',c.class,'online',c.online) FROM guild_member gm JOIN characters c ON c.guid=gm.guid WHERE gm.guildid={int(guild)} ORDER BY c.online DESC,c.name LIMIT 500;")
            for member in result['roster']: member['class_name']=CLASSES.get(member['class'],'Unknown')
        except (RuntimeError,ValueError,KeyError) as e: result['error']=str(e)
        return result

    def population(self):
        conf = self.root/'server/etc/modules/playerbots.conf'
        result = {'target':None,'current':None,'report_age':None}
        try:
            match = re.findall(r'^\s*AiPlayerbot\.MaxRandomBots\s*=\s*"?(\d+)',conf.read_text(),re.M)
            if match: result['target']=int(match[-1])
        except OSError: pass
        for path in [self.root/'logs/server/player_location.csv',self.root/'server/bin/player_location.csv']:
            if not path.is_file(): continue
            try:
                # Seek only the tail of a potentially large runtime report.
                with path.open('rb') as f:
                    f.seek(max(0,path.stat().st_size-2_000_000))
                    rows=deque(f.read().decode('utf8','replace').splitlines(),maxlen=5000)
                rows=[r.split(',') for r in rows]
                random=[r for r in rows if len(r)>1 and r[1]=='RND']
                if random:
                    stamp=random[-1][0]
                    result['current']=sum(r[0]==stamp for r in random)
                    result['report_age']=max(0,int(time.time()-path.stat().st_mtime))
                    break
            except OSError: continue
        return result

    def client(self, force=False, verify=False):
        if self._client_cache and not force and not verify: return self._client_cache
        root = Path(self.config['client_dir']) if self.config['client_dir'] else None
        result={'valid':False,'addons':[],'patch':{'status':'not_checked'},'error':''}
        if root is None or not any((root/name).is_file() for name in ['Wow.exe','WoW.exe']):
            result['error']='Choose the WoW 3.3.5a folder containing Wow.exe in Settings.'
            return result
        result['valid']=True
        try:
            addon_root=root/'Interface/AddOns'
            if addon_root.is_dir():
                for folder in sorted(addon_root.iterdir(),key=lambda p:p.name.casefold()):
                    if not folder.is_dir(): continue
                    tocs=sorted(folder.glob('*.toc'))
                    toc=next((p for p in tocs if p.stem.casefold()==folder.name.casefold()),tocs[0] if tocs else None)
                    if toc is None: continue
                    meta={}
                    if toc.stat().st_size<=256000:
                        for line in toc.read_text(errors='replace').splitlines():
                            m=re.match(r'^##\s*(Title|Version|Notes|Author|Interface):\s*(.*)$',line,re.I)
                            if m: meta[m[1].lower()]=re.sub(r'\|c[0-9a-fA-F]{8}|\|r','',m[2])
                    result['addons'].append({'folder':folder.name,'name':meta.get('title',folder.name),'version':meta.get('version','Unknown'),'notes':meta.get('notes',''),'author':meta.get('author',''),'interface':meta.get('interface','Unknown')})
            data=root/'Data'
            patches=[p for p in data.iterdir() if p.is_file() and p.name.casefold()=='patch-z.mpq'] if data.is_dir() else []
            if len(patches)>1: result['patch']={'status':'ambiguous','detail':'Multiple case variants of Patch-Z found.'}
            elif not patches: result['patch']={'status':'missing'}
            else:
                patch=patches[0]
                result['patch']={'status':'present','size':patch.stat().st_size}
                expected=self.config.get('patch_sha256','')
                if verify:
                    digest=hashlib.sha256()
                    with patch.open('rb') as f:
                        for chunk in iter(lambda:f.read(1024*1024),b''): digest.update(chunk)
                    result['patch']['sha256']=digest.hexdigest()
                    if expected: result['patch']['status']='verified' if digest.hexdigest()==expected else 'mismatch'
        except OSError: result['error']='Some client files could not be read. Check folder access.'
        self._client_cache=result
        return result

    def modules(self):
        source=self.root/'source/modules'
        found=[]
        if source.is_dir():
            found=[p.name for p in source.iterdir() if p.is_dir() and (p/'CMakeLists.txt').is_file()]
        return {'core_binary':(self.root/'server/bin/worldserver').is_file(),'source_modules':sorted(found)}

    def images(self):
        result={}
        for key,name in self.config['images'].items():
            try:
                path=self.directory/'images'/Path(name).name
                if path.stat().st_size<10_000_000: result[key]='data:image/png;base64,'+base64.b64encode(path.read_bytes()).decode()
            except OSError: pass
        return result

    def guild_capability(self,state):
        try:
            data=json.loads((self.root/'server/etc/cyclops-guild-capabilities.json').read_text())
            return int(data.get('version',0))==1 and str(data.get('enabled')).lower() in ('true','1') and bool(state.get('invocation')) and data.get('invocation')==state['invocation']
        except (OSError,ValueError):return False

    def headquarters(self,game,state):
        character=game.get('character') or {};progress=game.get('progression') or {}
        owner=int(progress.get('ownerGuid') or 0);guild=int(progress.get('realGuildId') or 0);managed=int(progress.get('managedGuildId') or 0)
        result={'owner':owner,'guild':guild,'managed':managed,'can_manage':owner==character.get('guid') and guild==character.get('guild_id') and bool(managed),'backend':self.guild_capability(state),'members':[],'formations':[],'custom_active':False,'error':''}
        if not managed:return result
        try:
            result['members']=self.sql(f"SELECT JSON_OBJECT('guid',c.guid,'name',c.name,'class',c.class,'level',c.level,'online',c.online,'role',m.role,'gear_stage',m.gearStage,'slot',m.id,'state',m.rosterState) FROM guild_progression_member m JOIN characters c ON c.guid=m.characterGuid WHERE m.managedGuildId={managed} AND c.deleteDate IS NULL ORDER BY m.id;")
            for member in result['members']:member['class_name']=CLASSES.get(member['class'],'Unknown')
        except RuntimeError:result['error']='Canonical roster data is unavailable.'
        try:
            path=self.root/'server/etc/cyclops-custom-rosters.json'
            if path.stat().st_size>1024*1024:raise ValueError('Store too large')
            store=json.loads(path.read_text())
            result['formations']=[row for row in (store.get('rosters') or []) if int(row['owner'])==owner and int(row['guild'])==guild]
            result['custom_active']=managed in [int(x) for x in (store.get('customGuilds') or [])]
        except FileNotFoundError:pass
        except (OSError,ValueError,KeyError,TypeError):result['error']='Custom roster storage is unavailable; no substitute data was loaded.'
        return result

    def service_stats(self):
        """Read systemd afresh; never equate an active process with world readiness."""
        units=['mysql.service','mariadb.service','ac-authserver.service','ac-worldserver.service']
        result={}
        try:
            response=subprocess.run(['systemctl','show',*units,'--no-pager',
                '--property=Id,LoadState,ActiveState,SubState,MainPID,UnitFileState'],
                env=host_env(),capture_output=True,text=True,timeout=4)
            for block in response.stdout.strip().split('\n\n'):
                values=dict(line.split('=',1) for line in block.splitlines() if '=' in line)
                if values.get('Id'):result[values['Id']]=values
        except (OSError,subprocess.TimeoutExpired):pass
        def status(unit):
            value=result.get(unit,{})
            return {'state':value.get('ActiveState','unknown') if value.get('LoadState')=='loaded' else 'unknown',
                'pid':int(value.get('MainPID','0')) if value.get('MainPID','0').isdigit() else 0,
                'boot':value.get('UnitFileState','unknown')}
        database='mysql.service' if result.get('mysql.service',{}).get('LoadState')=='loaded' else 'mariadb.service'
        stats={'mysql':status(database),'auth':status('ac-authserver.service'),'world':status('ac-worldserver.service')}
        for key,filename,setting,default in [('auth','authserver.conf','RealmServerPort',3724),('world','worldserver.conf','WorldServerPort',8085)]:
            port=default
            try:
                matches=re.findall(r'^\s*'+setting+r'\s*=\s*(\d+)',(self.root/'server/etc'/filename).read_text(),re.M)
                if matches:port=int(matches[-1])
            except OSError:pass
            stats[key]['port']=port
        if stats['mysql']['state']=='active':
            try:stats['mysql']['version']=self.sql('SELECT JSON_OBJECT("version",VERSION());')[0]['version']
            except (RuntimeError,IndexError,KeyError):pass
        return stats

    def snapshot(self):
        state=self.lifecycle();game=self.game()
        return {'lifecycle':state,'headquarters':self.headquarters(game,state),'services':self.service_stats(),'game':game,'population':self.population(),'client':self.client(),'modules':self.modules(),'config':self.config,'time':time.time()}
