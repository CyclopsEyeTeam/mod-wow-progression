# Changelog

## 0.2.5 - Death-safe guild gearing reconciliation

- Prevented progression gearing from destroying equipment or recording a successful stage while a
  roster member is dead and cannot equip replacements.
- Added post-refit loadout validation and one bounded retry within the same earned gear era.
- Made Gear My Guild recognize missing equipment as repairable and report members pending
  resurrection separately from offline or wrong-level members.
- Added automatic idempotent gear reconciliation when a managed roster member is resurrected.

## 0.2.4 - Semantic route recording

- Replaced the route recorder's confusing public waypoint list with seven explicit authoring
  types: Move, Formation, Boss, MovingBoss, Interact, TrashSpawn and Steps.
- Added validation and compatibility aliases so old Rally/Regroup/Checkpoint/Trash inputs produce
  clean new-format recordings without breaking existing compiled routes.
- Made character XP prominent in the launcher's identity line and included it in character-list
  status data.

## 0.2.3 - Blackwing Lair formation and roster correction

- Added a faction-safe, role-compatible roster fill fallback so depleted exact
  Alliance class pools no longer leave an otherwise fillable guild short.
- Made the Razorgore controller ignore normal combat duties while travelling to
  the orb, with guaranteed strategy restoration after control or session reset.
- Added a pre-Grethok room formation gate and compact BWL-specific formation
  bands for the raid's narrow rooms and corners.
- Restored every follower movement strategy on Raid Leader disable, including
  sessions disabled while the flow was still in its Watching state.
- Corrected the three-clear Molten Core gear ceiling from item level 76 (Tier 2)
  to item level 75, retaining MC-quality epics while excluding Tier 2 sets.

## 0.2.2 - Read-only native launcher status

- Added the module-owned `wow_progression_launcher_status` projection. It is
  refreshed from live Guild Progression and Raid Leader state every five
  seconds, keeping progression rules out of launcher code.
- Added launcher display of the selected character's live character, guild,
  bracket, raid, boss/clear, objective, unlock, gear and roster state.
- Added persistent main-character selection and automatic fallback to the most
  recently active managed progression owner.
- Added an installer-managed `cyclops_launcher` MySQL identity with SELECT-only
  access to `acore_characters`; the launcher no longer uses server write
  credentials for database reads.

## 0.2.1 - Account professions and Guild Enchanter

- Capped three-clear Molten Core roster refits to item level 76 so the varied
  epic pool cannot jump into Naxxramas Tier 3. Manual Gear My Guild now repairs
  already-recorded stage members only when their equipped gear violates the
  earned era, preserving idempotence for compliant members.
- Removed addon-duplicated party formation, raid formation, and dismissal
  controls from Ondrik so his quest-bearing gossip menu retains capacity.
- Preserved mandatory Razorgore orb activation when linked Grethok combat puts
  Razorgore into combat before control is acquired.
- Full-wipe recovery now makes one bounded attempt to resurrect and safely
  reposition the real player. Missing/invalid corpse or recovery coordinates
  are logged and abandoned instead of blocking recovery indefinitely.
- Fixed Razorgore egg destruction repeatedly restarting a successful Destroy
  Egg cast before its effect completed. Raid Leader now yields the controlled
  boss until the core clears its casting state, then selects the next egg.
- Added a persistent account profession ledger. Profession rank, current value,
  and cap reconcile upward across characters on login and skill changes; recipe
  spell knowledge deliberately remains character-specific.
- Added **Enchant My Equipped Gear** to the Cyclops Eye/Ondrik menu and
  `.guildprog enchant`. The service selects the strongest available Active guild
  enchanter, considers only recipes that bot knows, respects progression-era
  recipe boundaries, and never downgrades an existing permanent enchant.
- Added configuration switches for both systems and an idempotent character DB
  migration that seeds existing accounts from their highest current skills.

## 0.2.0 - Progression brackets and Cyclops reconciliation

- Added idempotent `Gear My Guild` reconciliation to the Cyclops Eye and
  `.guildprog gear`, while retaining automatic login/milestone gearing.
- Added administrator-only, config-gated raid milestone simulation.
- Enforced 60/70/80 XP and raid-map brackets; Classic Naxxramas unlocks 70 and
  Sunwell unlocks 80.
- Added 1.33x leveling (including quests), all flight paths, and 15%/10%/6.5%
  open-world uncommon/rare/epic loot floors with instances excluded.
- Added finished level-60 Darkmoon decks to MC/BWL bosses for turn-in to
  Professor Thaddeus Paleo.
- Added distinct Cyclops Eye and Cyclops Tool icon masters for the future
  version-matched client patch.
- Added exact Razorgore Main Tank staging from the recorded BWL GPS point and
  removed the all-raiders-ready deadlock before the mandatory orb interaction.
- Fixed controlled Razorgore standing still and spamming Destroy Egg: egg selection
  is sticky, movement uses the spell's actual DBC range, stale combat motion is
  replaced with an egg path, and failed casts return to positioning.
- Decoupled 40-player roster formation from raid selection; an unassigned prepared
  raid now binds to the supported destination when Raid Leader starts there.

## 0.1.0 - Combined module baseline

- Consolidated Guild Progression 0.6.5 and Raid Leader 0.5.11 without changing their commands,
  configuration keys, database table names, NPC entries, item entries, or gameplay ownership.
- Added one module loader, SQL loader, config template, log hierarchy and `.wowprog status` command.
- Defined the version-compatible Cyclops client release contract for the native installer.
