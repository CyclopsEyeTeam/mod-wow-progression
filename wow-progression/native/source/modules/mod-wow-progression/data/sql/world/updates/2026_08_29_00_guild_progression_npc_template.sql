-- mod-playerbot-guild-progression -- Guild Progression Envoy (npc_guild_progression_founder)
--
-- One creature_template row per starting zone/race so a brand-new character can found
-- (or bind) their Progression Guild with no charter, no petition, no return trip --
-- speak to the Envoy, click "Found my Progression Guild", done. All eight rows share
-- one ScriptName and are handled by the same C++ gossip script
-- (src/npc_guild_progression_founder.cpp); only name/faction/flavor differ per zone.
--
-- Column list is copied verbatim from this fork's real `creature_template` CREATE TABLE
-- (data/sql/base/db_world/creature_template.sql) rather than assumed from memory --
-- this schema has been refactored since older AzerothCore tutorials (model data now
-- lives in creature_template_model, not modelid1-4 columns on this table).
--
-- faction/model values were not guessed either: each row reuses the exact faction and
-- CreatureDisplayID of a real, already-present quest giver native to that same zone
-- (Deputy Willem for Northshire Abbey, Kaltunk for Valley of Trials, etc. -- see the spawn
-- file's header comment for the full list and entry numbers), so every value below is
-- confirmed to exist and be appropriate for that zone in THIS world database.
--
-- 2026-08-29: the Human row's original anchor (Marshal Dughan) was corrected to Deputy
-- Willem after the user found the Envoy standing in Goldshire, a town Humans travel to a
-- few levels after character creation, not the actual Northshire Abbey starting area.
--
-- entry range 990100-990107 is a high, custom-repack-only range chosen to avoid
-- colliding with stock content; if `dbimport` reports a duplicate-key conflict here,
-- bump every entry (and the matching ids in the spawn file) to a free range instead of
-- editing the columns.

DELETE FROM `creature_template` WHERE `entry` IN (990100,990101,990102,990103,990104,990105,990106,990107);
INSERT INTO `creature_template`
    (`entry`, `difficulty_entry_1`, `difficulty_entry_2`, `difficulty_entry_3`, `KillCredit1`, `KillCredit2`,
     `name`, `subname`, `IconName`, `gossip_menu_id`, `minlevel`, `maxlevel`, `exp`, `faction`, `npcflag`,
     `speed_walk`, `speed_run`, `speed_swim`, `speed_flight`, `detection_range`, `rank`, `dmgschool`,
     `DamageModifier`, `BaseAttackTime`, `RangeAttackTime`, `BaseVariance`, `RangeVariance`, `unit_class`,
     `unit_flags`, `unit_flags2`, `dynamicflags`, `family`, `type`, `type_flags`, `lootid`, `pickpocketloot`,
     `skinloot`, `PetSpellDataId`, `VehicleId`, `mingold`, `maxgold`, `AIName`, `MovementType`, `HoverHeight`,
     `HealthModifier`, `ManaModifier`, `ArmorModifier`, `ExperienceModifier`, `RacialLeader`, `movementId`,
     `RegenHealth`, `CreatureImmunitiesId`, `flags_extra`, `ScriptName`, `VerifiedBuild`)
VALUES
    -- 990100 Human -- Northshire Abbey (corrected 2026-08-29: was placed at Goldshire/Marshal
    -- Dughan, a town Humans travel to a few levels later, not the actual starting zone).
    -- Faction reused from Deputy Willem (entry 823), who really is inside Northshire Abbey.
    (990100,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,12,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990101 Dwarf/Gnome -- Coldridge Valley. Faction/model reused from Grelin Whitebeard (entry 786).
    (990101,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,55,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990102 Night Elf -- Shadowglen. Faction/model reused from Conservator Ilthalaine (entry 2079).
    (990102,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,80,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990103 Orc/Troll -- Valley of Trials. Faction/model reused from Kaltunk (entry 10176).
    (990103,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,29,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990104 Tauren -- Camp Narache. Faction/model reused from Grull Hawkwind (entry 2980).
    (990104,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,104,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990105 Undead -- Deathknell. Faction reused from Calvin Montague (entry 6784), same
    -- faction (68) as the original Deathguard Simmer anchor. Re-anchored 2026-08-29:
    -- Simmer's real spawn turned out to be well past the actual Deathknell starting
    -- corridor (confirmed in-game -- zone tag read "Tirisfal Glades" there, not
    -- "Deathknell"); Montague sits at a meaningfully higher Z (53.99 vs 32.33), consistent
    -- with the elevated starting-chapel area new Undead characters actually spawn near.
    (990105,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,68,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990106 Blood Elf -- Sunstrider Isle. Faction/model reused from Lanthan Perilon (entry 15281).
    (990106,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,1604,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL),
    -- 990107 Draenei -- Ammen Vale. Faction/model reused from Vindicator Aldar (entry 16535).
    (990107,0,0,0,0,0,'Guild Progression Envoy','Guild Progression',NULL,0,1,1,0,1638,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_founder',NULL);

-- Model per zone (creature_template_model is a separate one-to-many table in this schema).
DELETE FROM `creature_template_model` WHERE `CreatureID` IN (990100,990101,990102,990103,990104,990105,990106,990107);
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`)
VALUES
    (990100,0,2072,1,1,NULL),  -- Human: Deputy Willem's display id (Northshire Abbey)
    (990101,0,1354,1,1,NULL),  -- Dwarf/Gnome: Grelin Whitebeard's display id
    (990102,0,1285,1,1,NULL),  -- Night Elf: Conservator Ilthalaine's display id
    (990103,0,9470,1,1,NULL),  -- Orc/Troll: Kaltunk's display id
    (990104,0,3808,1,1,NULL),  -- Tauren: Grull Hawkwind's display id
    (990105,0,5509,1,1,NULL),  -- Undead: Calvin Montague's display id (re-anchored, see above)
    (990106,0,15515,1,1,NULL), -- Blood Elf: Lanthan Perilon's display id
    (990107,0,16246,1,1,NULL); -- Draenei: Vindicator Aldar's display id
