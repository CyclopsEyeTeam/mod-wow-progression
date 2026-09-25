"""Native, narrowly scoped Guild Headquarters interactions."""
from gi.repository import Gtk
from backend import CLASSES


def headquarters(app):
    if app.job:raise ValueError('Wait for the current operation to finish.')
    snapshot=app.last or {};hq=snapshot.get('headquarters') or {};character=(snapshot.get('game') or {}).get('character') or {}
    if not hq.get('can_manage'):raise ValueError('Select the character who owns this canonical progression guild.')
    selected=int(app.backend.config.get('character_guid',0))
    if selected and selected!=character.get('guid'):raise ValueError('Wait for the selected character to refresh.')
    if snapshot.get('lifecycle',{}).get('state')!='READY':raise ValueError('Start the server and wait for Ready before using guild actions.')
    if not hq.get('backend'):raise ValueError('The new Guild Headquarters backend is not active yet. Start the upgraded server to enable it.')
    return hq,character


def submit(app,action,payload=None):
    hq,character=headquarters(app)
    if app.smoke:raise ValueError('Guild changes are disabled in smoke-test mode.')
    app.start_hidden('guild',context={'owner':int(character['guid']),'guild':int(hq['guild']),
        'account':int(app.backend.config['account_id']),'guild_action':action,'payload':payload or {}})


def rename(app,guid=None):
    hq,character=headquarters(app)
    member=next((m for m in hq['members'] if int(m['guid'])==int(guid)),None) if guid else None
    if guid and not member:raise ValueError('Canonical roster member is no longer available.')
    current=member['name'] if member else character.get('guild','')
    dialog=Gtk.Dialog(title='Rename Guild Member' if member else 'Rename Guild',transient_for=app.window,modal=True)
    dialog.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Rename',Gtk.ResponseType.OK)
    box=dialog.get_content_area();box.set_border_width(20);box.set_spacing(12)
    box.add(Gtk.Label(label='Current: '+current,xalign=0))
    name=Gtk.Entry();name.set_text(current);name.set_max_length(12 if member else 24);name.set_width_chars(36);box.add(name)
    label=Gtk.Label(label='Offline members can be renamed safely. Online members will be rejected without kicking them.' if member else 'Guild identity, members, ranks, and earned progression stay intact.')
    label.set_line_wrap(True);label.set_max_width_chars(55);box.add(label)
    dialog.show_all();response=dialog.run();value=name.get_text().strip();dialog.destroy()
    if response==Gtk.ResponseType.OK:
        if not value or value==current:raise ValueError('Enter a different name.')
        submit(app,'rename-member' if member else 'rename-guild',{'guid':int(guid),'name':value} if member else {'name':value})


def create_roster(app):
    hq,character=headquarters(app)
    dialog=Gtk.Dialog(title='Create Custom Roster',transient_for=app.window,modal=True)
    dialog.set_default_size(550,680)
    dialog.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Save Custom Roster',Gtk.ResponseType.OK)
    box=dialog.get_content_area();box.set_border_width(18);box.set_spacing(10)
    description=Gtk.Label(label='A saved formation for fun and experimentation. Your canonical roster and progression remain protected.')
    description.set_line_wrap(True);description.set_max_width_chars(65);box.add(description)
    name=Gtk.Entry();name.set_placeholder_text('30 Mage Madness');name.set_max_length(48)
    box.add(Gtk.Label(label='Roster name',xalign=0));box.add(name)
    settings=Gtk.Box(spacing=12)
    settings.pack_start(Gtk.Label(label='Total players'),False,False,0)
    size=Gtk.SpinButton.new_with_range(2,40,1);size.set_value(30);settings.pack_start(size,False,False,0)
    settings.pack_start(Gtk.Label(label='including '+character['name']),False,False,0);box.add(settings)
    source=Gtk.ComboBoxText();source.append('guild','Progression guild members');source.append('world','Eligible world Playerbots');source.set_active_id('guild');box.add(source)
    scroll=Gtk.ScrolledWindow();scroll.set_min_content_height(310);scroll.set_policy(Gtk.PolicyType.NEVER,Gtk.PolicyType.AUTOMATIC)
    grid=Gtk.Grid(column_spacing=18,row_spacing=6);grid.set_border_width(6)
    for col,title in enumerate(['Class','Count','Optional role']):grid.attach(Gtk.Label(label=title,xalign=0),col,0,1,1)
    controls=[]
    for row,(class_id,label) in enumerate(CLASSES.items(),1):
        grid.attach(Gtk.Label(label=label,xalign=0),0,row,1,1)
        count=Gtk.SpinButton.new_with_range(0,40,1);grid.attach(count,1,row,1,1)
        role=Gtk.ComboBoxText()
        for key,title in [('any','Any role'),('tank','Tank'),('healer','Healer'),('damage','Damage')]:role.append(key,title)
        role.set_active_id('any');grid.attach(role,2,row,1,1);controls.append((class_id,count,role))
    scroll.add(grid);box.pack_start(scroll,True,True,0)
    hint=Gtk.Label(label='Counts must equal total size, including your class. Availability is checked by the module; missing classes are never substituted. Only eligible online bots are used.')
    hint.set_line_wrap(True);hint.set_max_width_chars(65);box.add(hint)
    error=Gtk.Label();error.set_line_wrap(True);box.add(error);dialog.show_all()
    while dialog.run()==Gtk.ResponseType.OK:
        composition=[{'class':cid,'count':count.get_value_as_int(),'role':role.get_active_id()} for cid,count,role in controls if count.get_value_as_int()]
        title=name.get_text().strip();total=size.get_value_as_int()
        if not title or any(ord(c)<32 or ord(c)>126 for c in title):error.set_text('Use a printable roster name of 1–48 characters.');continue
        if sum(row['count'] for row in composition)!=total:error.set_text('Class counts must add up to the total player count.');continue
        payload={'name':title,'size':total,'source':source.get_active_id(),'composition':composition}
        dialog.destroy();submit(app,'save',payload);return
    dialog.destroy()


def remove_image(app):
    character=(app.last or {}).get('game',{}).get('character') or {};guild=character.get('guild_id')
    if not guild:raise ValueError('Select a guild first.')
    app.backend.config['images'].pop('guild:'+str(guild),None);app.backend.save()
    app.send('images',app.backend.images());app.notify('Removed the launcher guild image.')
