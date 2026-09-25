Cyclops Raid Leader (v1.1.1)
=============================

A dedicated control panel for the Raid Leader module -- on/off/go, spectate,
spectate-through-a-bot, group summon, and raid teleports, all as one-click
buttons instead of typing ".raidleader ..." by hand every time. The same panel now
forms Guild Progression parties and canonical 40-player raids.

INSTALL
-------
1. Copy the whole "CyclopsRaidLeader" folder into your WoW client's
   Interface\AddOns\ folder, so you end up with:
     Interface\AddOns\CyclopsRaidLeader\CyclopsRaidLeader.toc
     Interface\AddOns\CyclopsRaidLeader\CyclopsRaidLeader.lua
2. Fully restart the WoW client (or log out to character select and back in).
3. At the character-select AddOns list, make sure "Cyclops Raid Leader" is
   ticked on.

USE
---
- A small gold-bordered launcher icon (the Cyclops eye) appears on screen
  (drag it anywhere you like -- its position is saved). Click it to
  open/close the main panel. It swaps between the blue "Active" and orange
  "Disabled" versions of the icon based on whichever of "Raid Leader ON" /
  "Raid Leader OFF" you clicked most recently in this panel -- that's a
  local click memory only, not a live server readout, since this addon
  doesn't parse chat output. Use "Status" for ground truth.
- You can also type /crl or /raidleader to toggle the panel from anywhere.
- CORE FLOW: "Raid Leader ON" arms the module, "GO" starts the autonomous
  sequence, "Raid Leader OFF" disarms it, "Status" prints the current state
  to chat.
- SPECTATE: "Toggle Spectate" flips damage-immune/untargetable observer mode
  on your own character (same as ".raidleader spectate" with no argument).
  The "Spectate through" box lets you watch through a bot's own camera
  instead -- it stays synced to your current target automatically (pick a
  new target and it replaces whatever name was there, no manual clearing
  needed), but you can still type over it by hand for an offline alt you
  can't target directly. Click "Go" or press Enter to spectate through
  whatever name is in the box.
- GROUP: "Summon My Group To Me" always summons YOUR OWN group to your
  current location, regardless of what you have targeted.
- GUILD PROGRESSION: form a role-balanced 5-player party, form one 40-player
  raid for the selected content, or inspect whether every selected member has
  actually joined. Raid Leader GO accepts a managed-guild run only after this
  status becomes ready. "Fill Active Roster" and "Bring Roster Online" expose
  the recovery steps to use when formation reports too few available members.
  "Dismiss Guild Party / Raid" first switches Raid Leader off, then releases
  only Playerbots from your managed guild roster; real players and unrelated
  bots are left in place.
- TELEPORT: pick a raid from the dropdown to teleport straight there.
  Covers Molten Core through Icecrown Citadel. Molten Core uses a direct
  coordinate teleport (.go xyz) instead of a named .tele -- this server's own
  MoltenCore tele entry has the wrong map id and lands in Blackrock Depths
  instead, so the button skips it.

WHY THIS IS SAFE / HOW IT WORKS
--------------------------------
Same mechanism as CyclopsRaidControl: every button just builds the exact
".command args" text you'd type into chat yourself and sends it with the
normal SendChatMessage() function. AzerothCore/TrinityCore intercepts any
chat line starting with "." before it's broadcast and runs it as a
GM/module command instead -- true whether you typed it or an addon sent it.
Nothing is said aloud, and nothing here does anything you couldn't already
do by typing the command in yourself.

WHERE THE COMMANDS CAME FROM
------------------------------
Every command wired into a button here was checked directly against this
server's own source before being hardcoded, not guessed from general
WoW/AzerothCore knowledge:
  - .raidleader on/off/go/spectate/spectatebot/status -- read straight out
    of mod-playerbot-raid-leader's own cs_playerbot_raid_leader.cpp command
    table.
  - .groupsummon <name> -- a real AzerothCore core command (cs_misc.cpp);
    it summons the NAMED player's whole group to you. This addon always
    passes your own character name so the button reliably means "summon my
    group to me" no matter what you have targeted.
  - The raid teleport names in the dropdown are copied verbatim from this
    server's own data/sql/base/db_world/game_tele.sql seed data, not typed
    from memory.

RELATIONSHIP TO CyclopsRaidControl
------------------------------------
CyclopsRaidControl (the earlier addon) is the general-purpose panel --
Guild Progression roles plus a couple of core GM utilities, and a free-text
box that can run literally anything. This addon is the Raid Leader-specific
follow-up: dedicated buttons for the exact Raid Leader workflow instead of
typing full commands. Both can be installed side by side; they don't
conflict (different addon folders, different slash commands).

ICON SET
--------
v1.0.2 adds a Textures\ folder cut from the "Raid Leader -- Cyclops Edition"
icon sheet: the launcher icon and window-title icon above are two of the ten
full-size state icons in that set (Active/Enabled, Disabled, Scanning,
Strategy, Pull/Engage, Alert/Warning, Dead/Casualty, Resurrect, Leader/MT,
Navigation), all 64x64 TGA. The other eight aren't wired to anything yet --
they're sitting in Textures\ ready for the next panel feature that wants one
(e.g. an Alert icon on a stuck-route warning, a Resurrect icon next to a
future casualty-reintegration readout).

WHAT'S NOT IN v1.0 YET
-----------------------
Route-recording commands (.raidleader route ...) and the debug/guide/apply
commands aren't buttoned up yet -- they're used far less often during a
live run than on/off/go/spectate/summon/teleport. Type them directly into
chat with the leading dot for now; ask for buttons if you end up wanting
them.
