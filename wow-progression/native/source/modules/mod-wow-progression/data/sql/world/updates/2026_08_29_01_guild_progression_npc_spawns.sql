-- mod-playerbot-guild-progression -- Guild Progression Envoy spawns.
--
-- One spawn per starting zone, matching the creature_template rows in
-- 2026_08_29_00_guild_progression_npc_template.sql (990100-990107).
--
-- Coordinates come from two different sources, and this file's 2026-08-29 revision
-- upgrades from the weaker one to the stronger one wherever the user has supplied real
-- data. The weaker source (v0.2.0/v0.2.1) was "the real spawn location of an existing,
-- already-live quest giver native to that zone" -- guaranteed real and walkable, but only
-- an approximation of where a brand-new character of that race actually appears. The
-- authoritative source is `playercreateinfo` (position_x/y/z, orientation, map), the exact
-- table AzerothCore itself reads to place a freshly-created character -- the user ran
-- `SELECT ... FROM playercreateinfo WHERE class = 1 ORDER BY race;` (Warrior is playable by
-- every race except Blood Elf, so this covers 9 of the 10 rows this file cares about) and
-- pasted the results back on 2026-08-29. Per-zone status after cross-checking against that:
--   990100 Human      -- ALREADY CORRECT (was Deputy Willem's spot; playercreateinfo agrees
--                        within ~4 units) -- no change.
--   990101 Dwarf/Gnome-- CORRECTED: quest-giver anchor (Grelin Whitebeard) was ~260 units
--                        from the real spawn point. Now playercreateinfo-exact, +2 X.
--   990102 Night Elf  -- ALREADY CORRECT (playercreateinfo agrees within ~5 units) -- no change.
--   990103 Orc/Troll  -- close enough (~10 units) -- left as the quest-giver anchor (Kaltunk).
--   990104 Tauren     -- ALREADY CORRECT (playercreateinfo agrees within ~7 units) -- no change.
--   990105 Undead     -- CORRECTED AGAIN: the 2026-08-29 Calvin Montague re-anchor (itself a
--                        fix for the original Deathguard Simmer anchor) was STILL ~450+ units
--                        from the real spawn point -- proof that even a real, same-zone NPC
--                        can be a bad proxy, and why playercreateinfo is worth getting instead
--                        of guessing a second/third anchor. Now playercreateinfo-exact, +2 X.
--   990106 Blood Elf  -- CORRECTED (2026-08-29, follow-up query): Blood Elves have no Warrior
--                        class, so the original `WHERE class = 1` query returned nothing for
--                        race 10 -- the user re-ran it as `WHERE race = 10 AND class = 5`
--                        (Priest) instead. The quest-giver anchor (Lanthan Perilon) was ~90
--                        units off the real Sunstrider Isle spawn point. Now playercreateinfo-
--                        exact, +2 X. This closes out every one of the eight Envoys against
--                        the authoritative source.
--   990107 Draenei    -- CORRECTED: quest-giver anchor (Vindicator Aldar) was ~300 units from
--                        the real spawn point. Now playercreateinfo-exact, +2 X.
--
-- Every corrected row is now +2 X on the exact playercreateinfo position/orientation for
-- that race -- guaranteed to be exactly where that race's characters actually spawn, not an
-- approximation. The one row still on the older quest-giver-anchor method (Orc/Troll) remains
-- real and walkable in the correct zone either way -- close enough (~10 units) that it wasn't
-- worth a dedicated follow-up query.
--
-- `guid` is left to AUTO_INCREMENT (the column list below omits it) specifically to
-- avoid colliding with any other static-guid spawn already in this world database.
--
-- Column list corrected 2026-08-29 after a real dbimport run against this server's actual
-- `acore_world` database: this fork's `creature` table has a single `id` column, not the
-- id1/id2/id3 multi-difficulty columns the base data/sql/base/db_world/creature.sql dump
-- implied (that dump apparently does not reflect this server's live schema). Verified via
-- `SHOW COLUMNS FROM creature;` on the user's real running database before this fix, per
-- this project's rule of confirming against real data over trusting a reference file a
-- second time.
--
-- DELETE-before-INSERT added 2026-08-29 (same day as the Human-position fix above): the
-- first version of this file had already applied successfully with the Goldshire spawn
-- for 990100, so re-applying the corrected file without first deleting the old rows would
-- have left two Envoys next to each other in Elwynn Forest instead of moving the one that
-- was already spawned. Safe to run on a database that never got the old version either --
-- the DELETE simply matches zero rows.

DELETE FROM `creature` WHERE `id` IN (990100,990101,990102,990103,990104,990105,990106,990107);
INSERT INTO `creature`
    (`id`, `map`, `zoneId`, `areaId`, `spawnMask`, `phaseMask`, `equipment_id`,
     `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecs`, `wander_distance`,
     `currentwaypoint`, `curhealth`, `curmana`, `MovementType`, `npcflag`, `unit_flags`, `dynamicflags`,
     `ScriptName`, `VerifiedBuild`, `CreateObject`, `Comment`)
VALUES
    (990100,0,0,0,1,1,0,-8945.64,-132.319,83.7199,3.33358,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Northshire Abbey)'),
    (990101,0,0,0,1,1,0,-6238.32,331.033,382.758,0,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Coldridge Valley) -- playercreateinfo-exact 2026-08-29'),
    (990102,1,0,0,1,1,0,10316.00,829.83,1326.48,2.54818,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Shadowglen)'),
    (990103,1,0,0,1,1,0,-608.073,-4253.52,39.0393,3.28122,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Valley of Trials)'),
    (990104,1,0,0,1,1,0,-2910.70,-257.54,53.0241,3.1765,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Camp Narache)'),
    (990105,0,0,0,1,1,0,1678.71,1678.31,121.67,2.70526,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Deathknell) -- playercreateinfo-exact 2026-08-29'),
    (990106,530,0,0,1,1,0,10351.6,-6357.29,33.4026,5.31605,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Sunstrider Isle) -- playercreateinfo-exact 2026-08-29'),
    (990107,530,0,0,1,1,0,-3959.64,-13931.2,100.615,2.08364,300,0,0,1,0,0,0,0,0,'',NULL,0,'WoW Progression: Guild Progression Envoy (Ammen Vale) -- playercreateinfo-exact 2026-08-29');
