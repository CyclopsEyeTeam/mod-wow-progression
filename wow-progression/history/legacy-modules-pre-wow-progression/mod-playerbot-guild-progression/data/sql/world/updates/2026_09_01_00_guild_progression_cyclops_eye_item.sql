-- mod-playerbot-guild-progression -- the "Cyclops Eye" item (PROGRESSIONSPINEDESIGN.md section 0g,
-- build order step 5/16). See item_guild_progression_cyclops_eye.cpp for the full technical
-- rationale (why spellid_1 has to be a real, reused spell id, and exactly which one). Summary here:
--
-- entry 990200 -- picked to sit just past this project's existing custom item/creature ranges
-- (990100-990111 are the Envoy + Ondrik creature_template rows) with room to grow, same convention
-- those already use. Confirmed free: no existing row at entry 990200 in this server's own
-- data/sql/base/db_world/item_template.sql.
--
-- Every column below except entry/name/description/spellcooldown_1/ScriptName is copied directly
-- from a REAL row in this server's own live world database, not guessed:
--   - class=15, subclass=0, displayid=30738 (a genuinely eye-shaped icon) are copied from item_template
--     entry 34823 ("Beautiful Glass Eye", a real WotLK 3.3.5a vendor-junk item) -- the closest real
--     analog for "a Misc/Junk-class trinket that looks like an eye."
--   - spellid_1=49844, spelltrigger_1=0 (Use), spellcharges_1=0 (not consumed), bonding=1
--     (BIND_WHEN_PICKED_UP) are copied from item_template entry 37863 ("Direbrew's Remote", a real
--     WotLK Brewfest item) -- the closest real analog for "a reusable, not-consumed Use: trinket
--     that fires a script effect rather than a combat spell." spellcooldown_1 is overridden below
--     (real Direbrew's Remote uses 3600000ms/1 hour; this item uses GuildProgression.CyclopsEyeReuseCooldownMs's
--     default of 60000ms/1 minute instead, per PROGRESSIONSPINEDESIGN.md section 0g's "a short reuse
--     cooldown ... not a balance concern" -- the C++ script re-applies the real configured value on
--     every use regardless of what's stored here; this column only has to be a sane fallback).
-- Quality is set to 1 (Common) rather than Direbrew's Remote's real Quality=3 (Rare) -- a deliberate,
-- disclosed choice for a plain starting utility item, not a reused/verified value.
--
-- ScriptName='item_guild_progression_cyclops_eye' binds this specific entry to that C++ ItemScript
-- (ItemScript::IsDatabaseBound() == true, confirmed from core source -- same name-dispatch pattern
-- already proven working for npc_guild_progression_ondrik's CreatureScript), so OnUse only ever
-- fires for this item, never for anything else in the game.
--
-- Known, disclosed cosmetic gap: the item's native tooltip "Use:" line will show spell 49844's own
-- real flavor text (Direbrew's Remote related), not anything about Ondrik -- fixing that needs a
-- client-side DBC edit, out of reach from this sandbox. `description` below (shown as separate
-- italic flavor text under the stats, not the same field) carries the real Cyclops Eye line.

DELETE FROM `item_template` WHERE `entry` = 990200;
INSERT INTO `item_template`
    (`entry`, `class`, `subclass`, `SoundOverrideSubclass`, `name`, `displayid`, `Quality`, `Flags`,
     `FlagsExtra`, `BuyCount`, `BuyPrice`, `SellPrice`, `InventoryType`, `AllowableClass`, `AllowableRace`,
     `ItemLevel`, `RequiredLevel`, `RequiredSkill`, `RequiredSkillRank`, `requiredspell`, `requiredhonorrank`,
     `RequiredCityRank`, `RequiredReputationFaction`, `RequiredReputationRank`, `maxcount`, `stackable`,
     `ContainerSlots`, `stat_type1`, `stat_value1`, `stat_type2`, `stat_value2`, `stat_type3`, `stat_value3`,
     `stat_type4`, `stat_value4`, `stat_type5`, `stat_value5`, `stat_type6`, `stat_value6`, `stat_type7`,
     `stat_value7`, `stat_type8`, `stat_value8`, `stat_type9`, `stat_value9`, `stat_type10`, `stat_value10`,
     `ScalingStatDistribution`, `ScalingStatValue`, `dmg_min1`, `dmg_max1`, `dmg_type1`, `dmg_min2`, `dmg_max2`,
     `dmg_type2`, `armor`, `holy_res`, `fire_res`, `nature_res`, `frost_res`, `shadow_res`, `arcane_res`,
     `delay`, `ammo_type`, `RangedModRange`, `spellid_1`, `spelltrigger_1`, `spellcharges_1`, `spellppmRate_1`,
     `spellcooldown_1`, `spellcategory_1`, `spellcategorycooldown_1`, `spellid_2`, `spelltrigger_2`,
     `spellcharges_2`, `spellppmRate_2`, `spellcooldown_2`, `spellcategory_2`, `spellcategorycooldown_2`,
     `spellid_3`, `spelltrigger_3`, `spellcharges_3`, `spellppmRate_3`, `spellcooldown_3`, `spellcategory_3`,
     `spellcategorycooldown_3`, `spellid_4`, `spelltrigger_4`, `spellcharges_4`, `spellppmRate_4`,
     `spellcooldown_4`, `spellcategory_4`, `spellcategorycooldown_4`, `spellid_5`, `spelltrigger_5`,
     `spellcharges_5`, `spellppmRate_5`, `spellcooldown_5`, `spellcategory_5`, `spellcategorycooldown_5`,
     `bonding`, `description`, `PageText`, `LanguageID`, `PageMaterial`, `startquest`, `lockid`, `Material`,
     `sheath`, `RandomProperty`, `RandomSuffix`, `block`, `itemset`, `MaxDurability`, `area`, `Map`,
     `BagFamily`, `TotemCategory`, `socketColor_1`, `socketContent_1`, `socketColor_2`, `socketContent_2`,
     `socketColor_3`, `socketContent_3`, `socketBonus`, `GemProperties`, `RequiredDisenchantSkill`,
     `ArmorDamageModifier`, `duration`, `ItemLimitCategory`, `HolidayId`, `ScriptName`, `DisenchantID`,
     `FoodType`, `minMoneyLoot`, `maxMoneyLoot`, `flagsCustom`, `VerifiedBuild`)
VALUES
    (990200, 15, 0, 0, 'Cyclops Eye', 30738,
     1, 0, 0, 1, 0, 0,
     0, -1, -1, 1, 0, 0,
     0, 0, 0, 0, 0, 0,
     1, 1, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 49844,
     0, 0, 0, 60000, 0, 0,
     -1, 0, 0, 0, 0, 0,
     0, -1, 0, 0, 0, 0,
     0, 0, -1, 0, 0, 0,
     0, 0, 0, -1, 0, 0,
     0, 0, 0, 0, 1, 'It''s seen every guild''s climb from level one to the Lich King. It''s not done watching yet.',
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     0, 0, 0, 0, 0, 0,
     -1, 0, 0, 0, 0, 'item_guild_progression_cyclops_eye',
     0, 0, 0, 0, 0, NULL);

-- Granted to every new character automatically, per the user's "all new character get one" -- native
-- AzerothCore mechanism (playercreateinfo_item, confirmed from ObjectMgr::LoadPlayerInfo source: a
-- race=0 and/or class=0 row is treated as a wildcard for "every race"/"every class", ~line 4492's
-- `if (!current_race || !current_class)` branch), applied automatically at character creation before
-- the character ever logs in for the first time. No C++ hook needed -- this table alone is the whole
-- mechanism, same one the game already uses for real class starting gear.
DELETE FROM `playercreateinfo_item` WHERE `itemid` = 990200;
INSERT INTO `playercreateinfo_item` (`race`, `class`, `itemid`, `amount`)
VALUES (0, 0, 990200, 1);
