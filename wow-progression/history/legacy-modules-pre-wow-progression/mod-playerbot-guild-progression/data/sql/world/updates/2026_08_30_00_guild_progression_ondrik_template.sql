-- mod-playerbot-guild-progression -- Marshal Ondrik Cyclops, the Progression Spine guidance NPC
-- (PROGRESSIONSPINEDESIGN.md section 7, build order step 5). Gossip-only (npcflag = 1), entirely
-- code-driven (gossip_menu_id = 0, DEFAULT_GOSSIP_MESSAGE) so no npc_text/gossip_menu rows are
-- needed -- same shape as the existing Guild Progression Envoy rows
-- (2026_08_29_00_guild_progression_npc_template.sql), which this file's column list and style
-- copies verbatim.
--
-- Two rows (Alliance, Horde), same name/gossip/ScriptName, differing only in faction -- same
-- pattern the eight Envoy rows already use across starting zones, just two rows instead of eight
-- since Ondrik is a hub-city NPC, not a per-race one.
--
-- faction/model values are NOT guessed: both rows reuse the exact, already-verified-real
-- faction+CreatureDisplayID pairs from this project's own Envoy rows (990100 Human/Northshire for
-- the Alliance row, 990103 Orc-Troll/Valley-of-Trials for the Horde row) -- those values were
-- themselves confirmed real (reused from actual live quest givers, Deputy Willem and Kaltunk) in
-- the 2026-08-29 Envoy work. Faction and display model are purely cosmetic/interaction-permission
-- values, independent of where an NPC stands, so reusing an already-confirmed-real pair for a
-- different, differently-placed, differently-named NPC introduces no new unverified data -- it just
-- means Ondrik happens to share Deputy Willem's/Kaltunk's look, which is cosmetically fine.
--
-- Deliberately NO `creature` (spawn) row in this migration. Unlike the eight starting-zone Envoys
-- (where an authoritative source, playercreateinfo, gave real, exact spawn coordinates worth
-- importing), a hub-city placement is a "stand somewhere visible in Stormwind/Orgrimmar" judgment
-- call, not a coordinate this project has -- or needs -- to look up. This project's own standing
-- rule is to verify real data, never fabricate it (the Undead Envoy's original placement being
-- hundreds of units off is exactly the failure mode that rule exists to prevent) -- inventing
-- Stormwind/Orgrimmar coordinates here would repeat that mistake, not avoid it. Placing this NPC is
-- a two-command, zero-risk step instead: once this migration applies, `.npc add 990110` (Alliance)
-- or `.npc add 990111` (Horde) in-game, standing wherever the spawn should be (both entries are
-- named "Marshal Ondrik Cyclops" and require no further setup -- gossip is entirely code-driven).
-- The design doc's other placement note (a copy at each raid's entrance) is the same one-line
-- command repeated wherever a copy is wanted, whenever that's decided.
--
-- entry range 990110-990111: picked to sit just past the Envoy range (990100-990107) with a small
-- gap (990108-990109 left open) rather than immediately adjacent, so this NPC set stays visually
-- distinct from the Envoys' entry block in a raw `SELECT * FROM creature_template WHERE entry
-- BETWEEN ...` -- both ranges are still the same high, custom-repack-only band chosen to avoid
-- colliding with stock content. If `dbimport` reports a duplicate-key conflict, bump both entries to
-- a free range instead of editing the columns, same rule as the Envoy file.

DELETE FROM `creature_template` WHERE `entry` IN (990110,990111);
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
    -- 990110 Alliance -- faction/model reused from Envoy 990100 (Deputy Willem, Northshire Abbey; real).
    (990110,0,0,0,0,0,'Marshal Ondrik Cyclops','Progression Guide',NULL,0,1,1,0,12,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_ondrik',NULL),
    -- 990111 Horde -- faction/model reused from Envoy 990103 (Kaltunk, Valley of Trials; real).
    (990111,0,0,0,0,0,'Marshal Ondrik Cyclops','Progression Guide',NULL,0,1,1,0,29,1,
     1,1.14286,1,1,20,0,0,1,2000,2000,1,1,1,512,2048,0,0,7,0,0,0,0,0,0,0,0,'',0,1,1,1,1,1,0,0,1,0,2,'npc_guild_progression_ondrik',NULL);

-- Model per faction (creature_template_model is a separate one-to-many table in this schema, same
-- as the Envoy file).
DELETE FROM `creature_template_model` WHERE `CreatureID` IN (990110,990111);
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`)
VALUES
    (990110,0,2072,1,1,NULL),  -- Alliance: Deputy Willem's display id (reused from Envoy 990100)
    (990111,0,9470,1,1,NULL);  -- Horde: Kaltunk's display id (reused from Envoy 990103)
