import sys,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from backend import Backend
class Accounts(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup)
        self.b=Backend(Path(self.tmp.name));self.b.accounts=lambda:[{'id':1,'name':'FIRST'},{'id':2,'name':'SECOND'}]
    def test_account_required_no_global_character_fallback(self):
        with patch.object(self.b,'sql') as sql:
            result=self.b.game()
        sql.assert_not_called();self.assertIsNone(result['character'])
    def test_foreign_saved_character_cannot_leak_into_other_account(self):
        self.b.config.update(account_id=2,character_guid=11)
        queries=[]
        def sql(q):
            queries.append(q)
            if 'FROM characters WHERE account=2' in q:return [{'guid':22,'name':'Second','level':10,'online':0}]
            if 'FROM characters c LEFT JOIN' in q:
                self.assertIn('c.guid=22 AND c.account=2',q)
                return [{'guid':22,'name':'Second','class':1,'race':1,'guild_id':None}]
            return []
        with patch.object(self.b,'sql',side_effect=sql):result=self.b.game()
        self.assertEqual(result['character']['guid'],22)
        self.assertTrue(all('ownerGuid=11' not in q for q in queries))
    def test_empty_account_clears_every_character_panel(self):
        self.b.config.update(account_id=2,character_guid=11)
        with patch.object(self.b,'sql',return_value=[]):result=self.b.game()
        self.assertEqual(result['characters'],[]);self.assertIsNone(result['character']);self.assertIsNone(result['progression']);self.assertEqual(result['roster'],[])
    def test_character_selection_requires_ownership_and_remembers_per_account(self):
        self.b.select_account(1)
        with patch.object(self.b,'sql',return_value=[]):
            with self.assertRaises(ValueError):self.b.select_character(22)
        with patch.object(self.b,'sql',return_value=[{'guid':11}]):self.b.select_character(11)
        self.b.select_account(2);self.assertEqual(self.b.config['character_guid'],0)
        self.b.select_account(1);self.assertEqual(self.b.config['character_guid'],11)
