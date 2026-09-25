import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from backend import Backend
from guild_commands import command

class GuildTests(unittest.TestCase):
    def test_protocol_encodes_names_without_console_injection(self):
        payload={'name':'Test\nserver shutdown 1; "hello"'}
        line=command('a'*32,1002,7,'rename-guild',payload).decode()
        self.assertEqual(line.count('\n'),1)
        self.assertEqual(json.loads(bytes.fromhex(line.split()[-1])),payload)
        for request in ('x'*32,'a\nserver shutdown',''):
            with self.assertRaises(ValueError):command(request,1002,7,'gear',{})
        for action in ('server shutdown','account',''):
            with self.assertRaises(ValueError):command('a'*32,1002,7,action,{})
        with self.assertRaises(ValueError):command('a'*32,1002,7,'save',{'name':'x'*1400})

    def test_rosters_are_scoped_to_owner_and_real_guild(self):
        with tempfile.TemporaryDirectory() as d:
            backend=Backend(Path(d)/'config');backend.config['server_root']=d
            etc=Path(d)/'server/etc';etc.mkdir(parents=True)
            (etc/'cyclops-custom-rosters.json').write_text(json.dumps({'rosters':[{'owner':1002,'guild':7,'id':1},{'owner':1003,'guild':7,'id':2},{'owner':1002,'guild':8,'id':3}], 'customGuilds':[2]}))
            game={'character':{'guid':1002,'guild_id':7},'progression':{'ownerGuid':1002,'realGuildId':7,'managedGuildId':2}}
            with patch.object(backend,'sql',return_value=[]) as sql:
                result=backend.headquarters(game,{})
                self.assertIn('m.managedGuildId=2',sql.call_args.args[0])
            self.assertTrue(result['can_manage']);self.assertTrue(result['custom_active'])
            self.assertEqual([r['id'] for r in result['formations']],[1])
            game['character']['guid']=1003
            with patch.object(backend,'sql',return_value=[]):self.assertFalse(backend.headquarters(game,{})['can_manage'])
            (etc/'cyclops-custom-rosters.json').write_text('invalid')
            with patch.object(backend,'sql',return_value=[]):self.assertTrue(backend.headquarters(game,{})['error'])
            self.assertFalse(backend.headquarters({'progression':{'ownerGuid':None}}, {})['can_manage'])

    def test_capabilities_must_match_current_world_invocation(self):
        with tempfile.TemporaryDirectory() as d:
            backend=Backend(Path(d)/'config');backend.config['server_root']=d
            etc=Path(d)/'server/etc';etc.mkdir(parents=True)
            (etc/'cyclops-guild-capabilities.json').write_text(json.dumps({'version':1,'enabled':'true','invocation':'new'}))
            self.assertTrue(backend.guild_capability({'invocation':'new'}))
            self.assertFalse(backend.guild_capability({'invocation':'old'}))
            self.assertFalse(backend.guild_capability({}))
