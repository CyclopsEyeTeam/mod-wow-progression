"""Strict console command sequencing; no password is written to a file or argument."""
import re


def validate_account(name,password):
    if not re.fullmatch(r'[A-Za-z0-9_]{1,17}',name):
        raise ValueError('Username must use 1–17 letters, numbers, or underscores.')
    if not 1<=len(password)<=16 or any(ord(c)<33 or ord(c)>126 for c in password):
        raise ValueError('WoW 3.3.5a passwords must use 1–16 printable ASCII characters without spaces.')
    return name.upper(),password


class AccountFlow:
    def __init__(self,name,password,gm=False,managed=False):
        self.name,self.password=validate_account(name,password)
        self.managed=managed
        self.gm=bool(gm);self.stage='waiting';self.console=False
        self.created=False;self.promoted=False;self.error='';self.finished=False

    def accept(self,text):
        """Return console input only in response to observed readiness/results."""
        if 'INTERACTIVE WORLDSERVER CONSOLE' in text:self.console=True
        if self.console and self.stage=='waiting' and '(worldserver-daemon) ready...' in text:
            self.stage='create'
            return f'account create {self.name} {self.password}\n'
        low=text.lower()
        if self.stage=='closing' and 'could not restore' in low:
            self.error='Account operation finished, but the managed server could not be restored. Check server status.'
        if self.stage=='create':
            if re.search(r'Account created:\s*'+re.escape(self.name)+r'(?:\s|$)',text,re.I):
                self.created=True
                if self.gm:
                    self.stage='gm'
                    return f'account set gm {self.name} 3 -1\n'
                return self.shutdown()
            if any(x in low for x in ['already exist','account not created','account creation failed','syntax:']):
                self.error='Account was not created. The name may already exist or the server rejected it.'
                return self.shutdown()
        if self.stage=='gm':
            if re.search(r'change security level of account\s+'+re.escape(self.name)+r'\s+to\s+3',text,re.I):
                self.promoted=True
                return self.shutdown()
            if any(x in low for x in ['syntax:','error','not exist','low security','security is low','no such','command not found','unknown command']):
                self.error='Account created, but GM access was not confirmed. No other account was changed.'
                return self.shutdown()
        if self.stage=='closing' and 'Returning to the Cyclops main menu' in text:
            self.finished=True
            return ''
        return ''

    def shutdown(self):
        self.stage='closing'
        if self.managed:
            self.finished=True
            return ''
        return 'server shutdown 0\n'

    def result(self):
        if self.error:return self.error
        if not self.created:return 'The server did not confirm account creation.'
        if self.gm and not self.promoted:return 'Account created; GM access was not confirmed.'
        return 'GM account created successfully.' if self.gm else 'Account created successfully.'
