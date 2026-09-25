-- Guild Progression v0.5.2: clearer Cyclops level-60 guidance and compact
-- trade-good storage. Tool/workstation removal is performed against loaded DBC
-- spell data by GuildProgressionMgr at startup; spell_dbc is only an override
-- table and therefore cannot reliably express that rule by UPDATE alone.

UPDATE `item_template`
SET `stackable` = 100
WHERE `class` = 7 AND `stackable` BETWEEN 1 AND 99;

UPDATE `quest_template` SET
    `LogTitle` = 'The Pre-Raid Muster',
    `LogDescription` = 'Prepare the guild by completing three different level-sixty endgame dungeons.',
    `QuestDescription` = 'Level sixty opens the raid doors, but a roster should not cross the threshold wearing the scraps of the levelling road.$B$BTake the guild through three different endgame dungeons: Blackrock Depths, Blackrock Spire, Dire Maul, Scholomance, or Stratholme. Defeating a dungeon''s final master credits the whole managed guild once. When three different dungeons have fallen, the Cyclops progression system will refit every level-sixty roster member with a role-aware rare-quality pre-raid loadout.$B$BThis quest is counsel, not a gate. Use .guildprog progression to see the shared tally.',
    `AreaDescription` = 'Complete three distinct level-sixty dungeons with your managed guild.',
    `QuestCompletionLog` = 'The muster has begun. The shared dungeon tally—not this advisory conversation—prepares the roster.'
WHERE `ID` IN (990311, 990331);

