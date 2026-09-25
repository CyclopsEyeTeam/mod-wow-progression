#!/usr/bin/python3
"""sudo askpass: password travels only through sudo's private stdout pipe."""
import sys
import gi
gi.require_version('Gtk','3.0')
from gi.repository import Gtk
window=Gtk.Dialog(title='Cyclops — permission required',modal=True)
window.set_position(Gtk.WindowPosition.CENTER)
window.add_buttons('Cancel',Gtk.ResponseType.CANCEL,'Continue',Gtk.ResponseType.OK)
box=window.get_content_area();box.set_border_width(20);box.set_spacing(12)
box.add(Gtk.Label(label='Enter your Linux password to continue this server operation.'))
entry=Gtk.Entry();entry.set_visibility(False);entry.set_input_purpose(Gtk.InputPurpose.PASSWORD)
entry.set_activates_default(True);box.add(entry);window.set_default_response(Gtk.ResponseType.OK)
window.show_all();response=window.run()
password=entry.get_text() if response==Gtk.ResponseType.OK else None
entry.set_text('');window.destroy()
if password is None:sys.exit(1)
sys.stdout.write(password+'\n');sys.stdout.flush()
