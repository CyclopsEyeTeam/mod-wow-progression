-- mod-playerbot-guild-progression -- EXAMPLE roster profile, NOT auto-applied.
--
-- This file lives in data/sql/characters/examples/, a sibling of data/sql/characters/updates/
-- that dbimport does NOT scan (only the updates/ subfolder is registered in include.sh /
-- DB_CHARACTERS_CUSTOM_PATHS -- AzerothCore's db-updater only applies files it finds under a
-- registered path's own updates/ directory). Nothing here runs on its own. Copy the INSERT
-- below into a real file under data/sql/characters/updates/ (with a fresh dated filename) if
-- you actually want to apply it, or just paste the statement directly into a MySQL client
-- against your `acore_characters` database.
--
-- What this answers: "should we open the roster up to 50 members?" -- you already can, with
-- zero code changes. GuildProgressionMgr::FillRoster() has no hard cap on total roster size;
-- it only ever fills to whatever `guild_progression_profile_slot` asks for (bracket 60/70/80 x
-- profileKey), falling back to the built-in 39-member default ONLY when a profileKey/bracket
-- has no rows of its own. Insert your own rows for profileKey='default' bracket=60 (or a new
-- profileKey, then pass it as the third argument to `.guildprog create <bracket> <profileKey>`)
-- and .guildprog fill will adopt to THAT composition instead -- no rebuild required, no code
-- change, just data. This is exactly the mechanism a future install-script/launcher step should
-- write to when it asks "how many roster members, who's Main Tank, any custom names?" -- see
-- docs/DESIGN.md section 19b for that captured design.
--
-- This example is the same default 39-member composition (see GuildProgressionMgr.cpp's
-- DefaultComposition()) with 10 extra bench members added on top (5 more Ranged, 5 more Melee)
-- to reach 49 bots + 1 human player = 50 -- headroom against ever coming up short on a raid
-- night, at the cost of nothing but 10 more AddClass-pool accounts being used (raise
-- AiPlayerbot.AddClassAccountPoolSize in mod_playerbots.conf if you don't have 50 free accounts
-- already; the pool default is already 50).
--
-- Class ids (standard WotLK 3.3.5a): 1 Warrior, 2 Paladin, 3 Hunter, 4 Rogue, 5 Priest,
-- 7 Shaman, 8 Mage, 9 Warlock, 11 Druid. (6 = Death Knight is deliberately never used here --
-- GUILDPROGRESSIONDESIGN.md section 21 makes it a level-80 unlock, not an ordinary roster class.)

DELETE FROM `guild_progression_profile_slot` WHERE `profileKey` = 'default' AND `bracket` = 60;
INSERT INTO `guild_progression_profile_slot` (`profileKey`, `bracket`, `role`, `class`, `count`, `name`)
VALUES
    ('default', 60, 'MainTank',     1, 1, NULL),  -- 1 Warrior MainTank
    ('default', 60, 'Tank',         1, 2, NULL),  -- 2 Warrior Tanks
    ('default', 60, 'Healer',       5, 6, NULL),  -- 6 Priest Healers
    ('default', 60, 'Healer',       2, 3, NULL),  -- 3 Paladin Healers
    ('default', 60, 'Healer',      11, 2, NULL),  -- 2 Druid Healers
    ('default', 60, 'RangedDamage', 8, 9, NULL),  -- 9 Mage Ranged DPS  (default 7 + 2 bench)
    ('default', 60, 'RangedDamage', 9, 7, NULL),  -- 7 Warlock Ranged DPS (default 5 + 2 bench)
    ('default', 60, 'RangedDamage', 3, 6, NULL),  -- 6 Hunter Ranged DPS (default 5 + 1 bench)
    ('default', 60, 'MeleeDamage',  4, 6, NULL),  -- 6 Rogue Melee DPS (default 4 + 2 bench)
    ('default', 60, 'MeleeDamage',  1, 7, NULL);  -- 7 Warrior Melee DPS (default 4 + 3 bench)
-- Total: 1 + 2 + 6 + 3 + 2 + 9 + 7 + 6 + 6 + 7 = 49 bots. +1 human player = 50.
