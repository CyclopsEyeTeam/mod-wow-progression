-- mod-playerbot-guild-progression -- Marshal Ondrik Cyclops' level-milestone quest ladder.
-- (User: "start filling out the cyclops npc with quests. Quests like get level 5 get bags,
-- level 10 mount etc fill it out with revelant content and rewards up to level 60.")
--
-- Twelve milestones, every 5 levels from 5 to 60, one quest per milestone per faction (24
-- quest_template rows total). Each is a zero-objective quest (all RequiredNpcOrGo1-4 and
-- RequiredItemId1-6 = 0) -- deliberately so, on the same reasoning as the Cyclops Eye item's
-- own design: Ondrik is a summoned/hub NPC a player may only be standing near for a couple of
-- minutes, so "accept, then immediately turn back in to the same NPC" has to work in one visit.
-- With no objectives, Player::CanCompleteQuest is trivially satisfied the instant the quest is
-- accepted -- confirmed real AzerothCore quest-completion behavior (an objectives-free quest
-- reads as already-complete), not a custom mechanic. No quest_template_addon rows are used:
-- LoadQuests() in ObjectMgr.cpp LEFT JOINs that table (`quest_template_addon LEFT JOIN
-- quest_mail_sender`) and every field we'd otherwise set there (MaxLevel, AllowableClasses,
-- PrevQuestID/NextQuestID, SpecialFlags, ...) defaults to "no restriction / not repeatable /
-- not chained" when the row is simply absent, which is exactly what this design wants -- so
-- omitting it isn't a shortcut, it's the correct minimal row set for the design.
--
-- Column order for `quest_template` (104 columns) and the `id`/`quest` shape of
-- `creature_queststarter`/`creature_questender` were both extracted directly from this
-- session's own read of src/server/game/Globals/ObjectMgr.cpp (LoadQuests(),
-- LoadCreatureQuestStarters/Enders() -> LoadQuestRelationsHelper()), not guessed. Every reward
-- item (bags, mounts) is a real, verified row from data/sql/base/db_world/item_template.sql,
-- already staged locally from the earlier Cyclops Eye item work -- entries and their
-- AllowableClass/AllowableRace/RequiredLevel/RequiredSkill fields were read directly from that
-- file, not invented. AllowableRaces on each quest (1101 Alliance / 690 Horde) reuses the exact
-- race-mask values already confirmed real from those same item_template rows (Chestnut Mare
-- Bridle etc. carry AllowableRace=1101, Horn of the Brown Wolf etc. carry AllowableRace=690 --
-- both masks decode exactly to "all five Alliance races" / "all five Horde races" respectively).
--
-- Quest IDs 990300-990311 (Alliance) and 990320-990331 (Horde): continuing this project's own
-- established custom-content numbering (creatures 990100s, items 990200s), with the same
-- deliberate small gap (990312-990319) between the two faction blocks this project has used
-- between every other custom range. VERIFIED: diffed directly against a live `quest_template`
-- dump once the device bridge reconnected this session (a Python regex scan of the real
-- data/sql/base/db_world/quest_template.sql for every existing ID in 990300-990311 and
-- 990320-990331) -- zero collisions found. The highest real quest ID in the base dataset is
-- 26034, so this custom 990,000s range is clear by a wide margin, confirmed rather than assumed.
--
-- Two engineering decisions worth flagging plainly rather than burying in the numbers below:
--   1. The user's own example was "level 10 mount." A basic (60%-speed) mount's summon spell in
--      real WotLK 3.3.5a data carries its own level-20 gate (RequiredLevel=20, RequiredSkillRank
--      =75 "Apprentice Riding" -- confirmed directly from the Brown Horse Bridle/Horn of the
--      Brown Wolf item_template rows), independent of anything this quest's own MinLevel field
--      can override; a 100%-speed "epic" mount is gated the same way at level 40 (RequiredSkillRank
--      =150 "Journeyman Riding", confirmed from White Stallion Bridle/Horn of the Red Wolf). This
--      migration moves the mount milestones to level 20 and 40 rather than 10, matching WotLK's
--      real, unmodifiable riding-skill gates, so the reward actually works the moment it's
--      received instead of sitting inert in the player's spellbook until they separately reach
--      the real functional level. (Lowering the reward ITEM's own RequiredLevel field would let a
--      level-10 character learn the mount spell early, but the mount's own spell-level gate --
--      baked into spell.dbc, outside this project's custom SQL/module scope -- would still block
--      summoning it until 20, so lowering just the item's field would not actually deliver a
--      working level-10 mount; changing that gate would mean editing client-side DBC data, which
--      is out of scope for a world-database/module change like this one.)
--   2. `UNIT_NPC_FLAG_QUESTGIVER` (bit value 2) is added to Ondrik's existing npcflag=1
--      (gossip-only) below via a bitwise OR, not a flat overwrite, so his existing gossip-only
--      behavior (PROGRESSIONSPINEDESIGN.md section 7 / v0.4.0-v0.4.9) is preserved exactly --
--      confirmed necessary and sufficient from this repo's own Unit.h (`IsQuestGiver()` checks
--      exactly this flag, line ~806) and ObjectMgr.cpp's own LoadCreatureQuestStarters/Enders(),
--      which logs an error (not a hard failure, but a real one worth avoiding) for any
--      creature_queststarter/questender row whose creature_template doesn't carry this flag.
--      Idempotent (`AND (npcflag & 2) = 0`) so re-running this file is safe.

UPDATE `creature_template` SET `npcflag` = `npcflag` | 2 WHERE `entry` IN (990110,990111) AND (`npcflag` & 2) = 0;

DELETE FROM `quest_template` WHERE `ID` BETWEEN 990300 AND 990311 OR `ID` BETWEEN 990320 AND 990331;
INSERT INTO `quest_template`
    (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `QuestSortID`, `QuestInfoID`, `SuggestedGroupNum`, `TimeAllowed`, `AllowableRaces`, `RequiredFactionId1`, `RequiredFactionId2`, `RequiredFactionValue1`, `RequiredFactionValue2`, `RewardNextQuest`, `RewardXPDifficulty`, `RewardMoney`, `RewardMoneyDifficulty`, `RewardDisplaySpell`, `RewardSpell`, `RewardHonor`, `RewardKillHonor`, `StartItem`, `Flags`, `RewardTitle`, `RequiredPlayerKills`, `RewardTalents`, `RewardArenaPoints`, `RewardItem1`, `RewardAmount1`, `RewardItem2`, `RewardAmount2`, `RewardItem3`, `RewardAmount3`, `RewardItem4`, `RewardAmount4`, `RewardChoiceItemID1`, `RewardChoiceItemQuantity1`, `RewardChoiceItemID2`, `RewardChoiceItemQuantity2`, `RewardChoiceItemID3`, `RewardChoiceItemQuantity3`, `RewardChoiceItemID4`, `RewardChoiceItemQuantity4`, `RewardChoiceItemID5`, `RewardChoiceItemQuantity5`, `RewardChoiceItemID6`, `RewardChoiceItemQuantity6`, `RewardFactionID1`, `RewardFactionValue1`, `RewardFactionOverride1`, `RewardFactionID2`, `RewardFactionValue2`, `RewardFactionOverride2`, `RewardFactionID3`, `RewardFactionValue3`, `RewardFactionOverride3`, `RewardFactionID4`, `RewardFactionValue4`, `RewardFactionOverride4`, `RewardFactionID5`, `RewardFactionValue5`, `RewardFactionOverride5`, `POIContinent`, `POIx`, `POIy`, `POIPriority`, `LogTitle`, `LogDescription`, `QuestDescription`, `AreaDescription`, `QuestCompletionLog`, `RequiredNpcOrGo1`, `RequiredNpcOrGo2`, `RequiredNpcOrGo3`, `RequiredNpcOrGo4`, `RequiredNpcOrGoCount1`, `RequiredNpcOrGoCount2`, `RequiredNpcOrGoCount3`, `RequiredNpcOrGoCount4`, `ItemDrop1`, `ItemDrop2`, `ItemDrop3`, `ItemDrop4`, `ItemDropQuantity1`, `ItemDropQuantity2`, `ItemDropQuantity3`, `ItemDropQuantity4`, `RequiredItemId1`, `RequiredItemId2`, `RequiredItemId3`, `RequiredItemId4`, `RequiredItemId5`, `RequiredItemId6`, `RequiredItemCount1`, `RequiredItemCount2`, `RequiredItemCount3`, `RequiredItemCount4`, `RequiredItemCount5`, `RequiredItemCount6`, `Unknown0`, `ObjectiveText1`, `ObjectiveText2`, `ObjectiveText3`, `ObjectiveText4`)
VALUES
    -- 990300: L5 Alliance -- "A Place to Put It All"
    (990300, 0, 5, 5, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 2000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4496, 1, 4241, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'A Place to Put It All', 'Marshal Ondrik has a couple of spare bags for you.', '"Level five already? Good. First lesson: you can\'t carry a guild\'s worth of loot in your pockets. Take these -- small start, but every adventurer\'s got to start somewhere."', '', '"There you go. Keep \'em full."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990301: L10 Alliance -- "Room to Grow"
    (990301, 0, 10, 10, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 10000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 21841, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Room to Grow', 'Marshal Ondrik has a proper bag for you.', '"Ten levels in and you\'re still fighting your own inventory, I\'d wager. Here -- sixteen slots. Won\'t solve everything, but it\'ll buy you some breathing room."', '', '"Good. Now go fill it with something worth carrying."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990302: L15 Alliance -- "Building the War Chest"
    (990302, 0, 15, 15, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 20000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Building the War Chest', 'Marshal Ondrik has some coin for you.', '"Fifteen levels, and not a copper saved, I\'d bet. Guild treasuries don\'t fill themselves -- neither do yours. Here\'s a start."', '', '"Spend it wisely. Or don\'t. Your coin, your call."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990303: L20 Alliance -- "Ready to Ride"
    (990303, 0, 20, 20, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 10000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5656, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Ready to Ride', 'Marshal Ondrik has a mount for you.', '"Twenty levels, and you\'re still running everywhere on your own two feet. Time that changed. Take this -- learn it, and you\'ll never walk a long road again."', '', '"There. Feels better already, doesn\'t it?"', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990304: L25 Alliance -- "Steady Progress"
    (990304, 0, 25, 25, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Steady Progress', 'Marshal Ondrik has some coin for you.', '"Twenty-five. You\'re past the point where most give up and start over on an alt. Keep at it -- here\'s something for the road."', '', '"Onward, then."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990305: L30 Alliance -- "A Bigger Pack"
    (990305, 0, 30, 30, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 40000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17966, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'A Bigger Pack', 'Marshal Ondrik has a bigger bag for you.', '"Thirty levels in, you\'ll have outgrown that first bag twice over by now. Here\'s an upgrade -- Onyxia hide, believe it or not. Don\'t ask how I came by it."', '', '"Wear it well. It\'s seen worse fights than yours."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990306: L35 Alliance -- "Halfway There"
    (990306, 0, 35, 35, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 50000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Halfway There', 'Marshal Ondrik has some coin for you.', '"Thirty-five. Not halfway to the Lich King yet, but closer than most ever get. Here."', '', '"Keep climbing."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990307: L40 Alliance -- "Full Speed Ahead"
    (990307, 0, 40, 40, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12353, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Full Speed Ahead', 'Marshal Ondrik has a faster mount for you.', '"Forty levels, and that first mount of yours is starting to feel slow, isn\'t it? Trade up -- this one won\'t leave you eating everyone else\'s dust."', '', '"That\'s more like it."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990308: L45 Alliance -- "Seasoned Adventurer"
    (990308, 0, 45, 45, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 80000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Seasoned Adventurer', 'Marshal Ondrik has some coin for you.', '"Forty-five. You\'ve the look of someone who\'s stopped dying to the easy things. Here\'s your due."', '', '"Earned, that."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990309: L50 Alliance -- "Deep Pockets"
    (990309, 0, 50, 50, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 60000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 14155, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Deep Pockets', 'Marshal Ondrik has another bag for you.', '"Fifty. Halfway to the top of this whole climb. Your pockets should match your progress -- take this."', '', '"Deep pockets for a deep run. Fitting."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990310: L55 Alliance -- "Almost There"
    (990310, 0, 55, 55, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 120000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Almost There', 'Marshal Ondrik has some coin for you.', '"Fifty-five. Whatever\'s waiting for you at the top, it\'s close now. Here -- last stretch money."', '', '"Nearly there."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990311: L60 Alliance -- "Marshal Ondrik's Salute"
    (990311, 0, 60, 60, 0, 0, 0, 0, 1101, 0, 0, 0, 0, 0, 0, 200000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 41599, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Marshal Ondrik\'s Salute', 'Marshal Ondrik has one last bag for you.', '"Sixty. Top of this climb, for now -- I\'ve watched a lot of guilds get exactly this far and call it a career. You won\'t be one of the quiet ones, I think. Take this -- best bag I\'ve got, and every copper I can spare. You\'ve earned both."', '', '"Sixty, and still standing. That\'s rarer than you\'d think. Well fought."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990320: L5 Horde -- "A Place to Put It All"
    (990320, 0, 5, 5, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 2000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4496, 1, 4241, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'A Place to Put It All', 'Marshal Ondrik has a couple of spare bags for you.', '"Level five already? Good. First lesson: you can\'t carry a guild\'s worth of loot in your pockets. Take these -- small start, but every adventurer\'s got to start somewhere."', '', '"There you go. Keep \'em full."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990321: L10 Horde -- "Room to Grow"
    (990321, 0, 10, 10, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 10000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 21841, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Room to Grow', 'Marshal Ondrik has a proper bag for you.', '"Ten levels in and you\'re still fighting your own inventory, I\'d wager. Here -- sixteen slots. Won\'t solve everything, but it\'ll buy you some breathing room."', '', '"Good. Now go fill it with something worth carrying."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990322: L15 Horde -- "Building the War Chest"
    (990322, 0, 15, 15, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 20000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Building the War Chest', 'Marshal Ondrik has some coin for you.', '"Fifteen levels, and not a copper saved, I\'d bet. Guild treasuries don\'t fill themselves -- neither do yours. Here\'s a start."', '', '"Spend it wisely. Or don\'t. Your coin, your call."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990323: L20 Horde -- "Ready to Ride"
    (990323, 0, 20, 20, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 10000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5668, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Ready to Ride', 'Marshal Ondrik has a mount for you.', '"Twenty levels, and you\'re still running everywhere on your own two feet. Time that changed. Take this -- learn it, and you\'ll never walk a long road again."', '', '"There. Feels better already, doesn\'t it?"', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990324: L25 Horde -- "Steady Progress"
    (990324, 0, 25, 25, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Steady Progress', 'Marshal Ondrik has some coin for you.', '"Twenty-five. You\'re past the point where most give up and start over on an alt. Keep at it -- here\'s something for the road."', '', '"Onward, then."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990325: L30 Horde -- "A Bigger Pack"
    (990325, 0, 30, 30, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 40000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17966, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'A Bigger Pack', 'Marshal Ondrik has a bigger bag for you.', '"Thirty levels in, you\'ll have outgrown that first bag twice over by now. Here\'s an upgrade -- Onyxia hide, believe it or not. Don\'t ask how I came by it."', '', '"Wear it well. It\'s seen worse fights than yours."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990326: L35 Horde -- "Halfway There"
    (990326, 0, 35, 35, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 50000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Halfway There', 'Marshal Ondrik has some coin for you.', '"Thirty-five. Not halfway to the Lich King yet, but closer than most ever get. Here."', '', '"Keep climbing."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990327: L40 Horde -- "Full Speed Ahead"
    (990327, 0, 40, 40, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 30000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12330, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Full Speed Ahead', 'Marshal Ondrik has a faster mount for you.', '"Forty levels, and that first mount of yours is starting to feel slow, isn\'t it? Trade up -- this one won\'t leave you eating everyone else\'s dust."', '', '"That\'s more like it."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990328: L45 Horde -- "Seasoned Adventurer"
    (990328, 0, 45, 45, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 80000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Seasoned Adventurer', 'Marshal Ondrik has some coin for you.', '"Forty-five. You\'ve the look of someone who\'s stopped dying to the easy things. Here\'s your due."', '', '"Earned, that."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990329: L50 Horde -- "Deep Pockets"
    (990329, 0, 50, 50, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 60000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 14155, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Deep Pockets', 'Marshal Ondrik has another bag for you.', '"Fifty. Halfway to the top of this whole climb. Your pockets should match your progress -- take this."', '', '"Deep pockets for a deep run. Fitting."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990330: L55 Horde -- "Almost There"
    (990330, 0, 55, 55, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 120000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Almost There', 'Marshal Ondrik has some coin for you.', '"Fifty-five. Whatever\'s waiting for you at the top, it\'s close now. Here -- last stretch money."', '', '"Nearly there."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', ''),
    -- 990331: L60 Horde -- "Marshal Ondrik's Salute"
    (990331, 0, 60, 60, 0, 0, 0, 0, 690, 0, 0, 0, 0, 0, 0, 200000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 41599, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0, 'Marshal Ondrik\'s Salute', 'Marshal Ondrik has one last bag for you.', '"Sixty. Top of this climb, for now -- I\'ve watched a lot of guilds get exactly this far and call it a career. You won\'t be one of the quiet ones, I think. Take this -- best bag I\'ve got, and every copper I can spare. You\'ve earned both."', '', '"Sixty, and still standing. That\'s rarer than you\'d think. Well fought."', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '', '', '', '');

-- Ondrik offers/accepts every milestone quest himself, both factions -- creature_queststarter
-- and creature_questender columns (`id`, `quest`) confirmed real from
-- ObjectMgr::LoadQuestRelationsHelper()'s own query.
DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 990300 AND 990311 OR `quest` BETWEEN 990320 AND 990331;
INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES
    (990110, 990300), (990110, 990301), (990110, 990302), (990110, 990303),
    (990110, 990304), (990110, 990305), (990110, 990306), (990110, 990307),
    (990110, 990308), (990110, 990309), (990110, 990310), (990110, 990311),
    (990111, 990320), (990111, 990321), (990111, 990322), (990111, 990323),
    (990111, 990324), (990111, 990325), (990111, 990326), (990111, 990327),
    (990111, 990328), (990111, 990329), (990111, 990330), (990111, 990331);

DELETE FROM `creature_questender` WHERE `quest` BETWEEN 990300 AND 990311 OR `quest` BETWEEN 990320 AND 990331;
INSERT INTO `creature_questender` (`id`, `quest`) VALUES
    (990110, 990300), (990110, 990301), (990110, 990302), (990110, 990303),
    (990110, 990304), (990110, 990305), (990110, 990306), (990110, 990307),
    (990110, 990308), (990110, 990309), (990110, 990310), (990110, 990311),
    (990111, 990320), (990111, 990321), (990111, 990322), (990111, 990323),
    (990111, 990324), (990111, 990325), (990111, 990326), (990111, 990327),
    (990111, 990328), (990111, 990329), (990111, 990330), (990111, 990331);
