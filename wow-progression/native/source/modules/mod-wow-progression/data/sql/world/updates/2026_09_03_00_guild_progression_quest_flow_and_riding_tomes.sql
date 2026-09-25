-- mod-playerbot-guild-progression -- Ondrik quest-flow refresh and riding tomes.
--
-- This is an incremental, idempotent migration for worlds which have already applied
-- 2026_09_02_00_guild_progression_ondrik_quests.sql. It deliberately preserves the real level
-- gates on the milestone rewards: lowering MinLevel on a zero-objective quest would allow a
-- level-one character to claim every later reward. Instead, Ondrik now offers an introductory
-- quest at level 1, a follow-up at level 3, and two extra group/raid preparation chapters.

UPDATE `creature_template`
SET `npcflag` = `npcflag` | 2
WHERE `entry` IN (990110, 990111) AND (`npcflag` & 2) = 0;

-- Riding tomes use the same native learn-item layout as Tome of Cold Weather Flight (49177):
-- spell 483 is the generic item-use teaching spell and trigger 6 identifies the spell learned.
-- 33388 and 33391 are the persistent Apprentice/Journeyman Riding spells respectively.
DELETE FROM `item_template` WHERE `entry` IN (990201, 990202);
INSERT INTO `item_template`
    (`entry`, `class`, `subclass`, `SoundOverrideSubclass`, `name`, `displayid`, `Quality`, `Flags`,
     `FlagsExtra`, `BuyCount`, `BuyPrice`, `SellPrice`, `InventoryType`, `AllowableClass`,
     `AllowableRace`, `ItemLevel`, `RequiredLevel`, `RequiredSkill`, `RequiredSkillRank`,
     `maxcount`, `stackable`, `spellid_1`, `spelltrigger_1`, `spellcharges_1`,
     `spellcooldown_1`, `spellcategorycooldown_1`, `spellid_2`, `spelltrigger_2`,
     `spellcharges_2`, `spellcooldown_2`, `spellcategorycooldown_2`, `bonding`,
     `description`, `Material`, `RequiredDisenchantSkill`, `VerifiedBuild`)
VALUES
    (990201, 9, 0, -1, 'Tome of Apprentice Riding', 61330, 2, 134217792,
     0, 1, 0, 0, 0, -1,
     -1, 20, 20, 0, 0,
     1, 1, 483, 0, -1,
     -1, -1, 33388, 6,
     0, -1, -1, 1,
     'Teaches Apprentice Riding. The tome is consumed when read.', 8, -1, NULL),
    (990202, 9, 0, -1, 'Tome of Journeyman Riding', 61330, 3, 134217792,
     0, 1, 0, 0, 0, -1,
     -1, 40, 40, 0, 0,
     1, 1, 483, 0, -1,
     -1, -1, 33391, 6,
     0, -1, -1, 1,
     'Teaches Journeyman Riding. The tome is consumed when read.', 8, -1, NULL);

-- Put the appropriate lesson beside each faction mount in the existing level 20/40 rewards.
UPDATE `quest_template`
SET `RewardItem2` = 990201, `RewardAmount2` = 1
WHERE `ID` IN (990303, 990323);

UPDATE `quest_template`
SET `RewardItem2` = 990202, `RewardAmount2` = 1
WHERE `ID` IN (990307, 990327);

-- Four additional chapters per faction. All remain short, objectives-free conversations with
-- Ondrik, matching the existing summoned-NPC design while giving the ladder a proper opening and
-- introducing party and raid organisation before endgame.
DELETE FROM `creature_queststarter` WHERE `quest` IN (990312, 990313, 990314, 990315, 990332, 990333, 990334, 990335);
DELETE FROM `creature_questender` WHERE `quest` IN (990312, 990313, 990314, 990315, 990332, 990333, 990334, 990335);
DELETE FROM `quest_template` WHERE `ID` IN (990312, 990313, 990314, 990315, 990332, 990333, 990334, 990335);

INSERT INTO `quest_template`
    (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `AllowableRaces`, `RewardMoney`,
     `LogTitle`, `LogDescription`, `QuestDescription`, `AreaDescription`, `QuestCompletionLog`)
VALUES
    (990312, 0, 1, 1, 1101, 500,
     'The Eye Opens',
     'Speak with Marshal Ondrik about the road your guild is beginning.',
     'So, you are the newest name beneath the banner. Good.$B$BI have watched guilds begin with less than courage and become legends. I have also watched strong companies scatter because nobody remembered why they marched together. Your road will be measured in more than levels: people, supplies, preparation, and the battles you choose will all matter.$B$BTake a breath. Look at the road ahead. Then take the first step.',
     'Hear Marshal Ondrik''s counsel about guild progression.',
     'The Eye has marked the beginning of your guild''s climb.'),
    (990313, 0, 3, 3, 1101, 1500,
     'Raise the Banner',
     'Return to Marshal Ondrik and learn what turns a roster into a guild.',
     'A name in a ledger is not yet a companion.$B$BA guild becomes real when its members travel together, share victories, and recover from mistakes without abandoning one another. Learn who stands beside you. A small, dependable company will carry you farther than a crowd that cannot move as one.',
     'Receive Ondrik''s second lesson on building a dependable guild.',
     'Your banner has names beneath it now. Give those names a reason to remain.'),
    (990314, 0, 12, 12, 1101, 12000,
     'Five Stand Together',
     'Ask Marshal Ondrik how to prepare a five-person party.',
     'The first true measure of a guild is not a battlefield filled with banners. It is five people entering danger with clear roles and leaving together.$B$BChoose someone to hold the enemy''s attention, someone to keep the company standing, and companions who know when to strike. Form the party before the road demands it; confusion at the dungeon door is already too late.',
     'Learn how Ondrik expects a guild party to be formed and prepared.',
     'Five who trust their places can defeat what twenty strangers cannot.'),
    (990315, 0, 32, 32, 1101, 45000,
     'The Warband Awaits',
     'Speak with Marshal Ondrik about preparing the guild for raids.',
     'A raid is not merely a larger party. It needs a clear main tank, replacements for every vital duty, and enough patience to gather before anyone reaches for the first enemy.$B$BWhen the time comes, form the raid deliberately. Let the main tank lead the road, keep the company together, and make every pull a decision instead of an accident.',
     'Receive Ondrik''s guidance on forming and leading a raid group.',
     'A prepared warband wins its first battle before the first pull.'),
    (990332, 0, 1, 1, 690, 500,
     'The Eye Opens',
     'Speak with Marshal Ondrik about the road your guild is beginning.',
     'So, you are the newest name beneath the banner. Good.$B$BI have watched guilds begin with less than courage and become legends. I have also watched strong companies scatter because nobody remembered why they marched together. Your road will be measured in more than levels: people, supplies, preparation, and the battles you choose will all matter.$B$BTake a breath. Look at the road ahead. Then take the first step.',
     'Hear Marshal Ondrik''s counsel about guild progression.',
     'The Eye has marked the beginning of your guild''s climb.'),
    (990333, 0, 3, 3, 690, 1500,
     'Raise the Banner',
     'Return to Marshal Ondrik and learn what turns a roster into a guild.',
     'A name in a ledger is not yet a companion.$B$BA guild becomes real when its members travel together, share victories, and recover from mistakes without abandoning one another. Learn who stands beside you. A small, dependable company will carry you farther than a crowd that cannot move as one.',
     'Receive Ondrik''s second lesson on building a dependable guild.',
     'Your banner has names beneath it now. Give those names a reason to remain.'),
    (990334, 0, 12, 12, 690, 12000,
     'Five Stand Together',
     'Ask Marshal Ondrik how to prepare a five-person party.',
     'The first true measure of a guild is not a battlefield filled with banners. It is five people entering danger with clear roles and leaving together.$B$BChoose someone to hold the enemy''s attention, someone to keep the company standing, and companions who know when to strike. Form the party before the road demands it; confusion at the dungeon door is already too late.',
     'Learn how Ondrik expects a guild party to be formed and prepared.',
     'Five who trust their places can defeat what twenty strangers cannot.'),
    (990335, 0, 32, 32, 690, 45000,
     'The Warband Awaits',
     'Speak with Marshal Ondrik about preparing the guild for raids.',
     'A raid is not merely a larger party. It needs a clear main tank, replacements for every vital duty, and enough patience to gather before anyone reaches for the first enemy.$B$BWhen the time comes, form the raid deliberately. Let the main tank lead the road, keep the company together, and make every pull a decision instead of an accident.',
     'Receive Ondrik''s guidance on forming and leading a raid group.',
     'A prepared warband wins its first battle before the first pull.');

INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES
    (990110, 990312), (990110, 990313), (990110, 990314), (990110, 990315),
    (990111, 990332), (990111, 990333), (990111, 990334), (990111, 990335);

INSERT INTO `creature_questender` (`id`, `quest`) VALUES
    (990110, 990312), (990110, 990313), (990110, 990314), (990110, 990315),
    (990111, 990332), (990111, 990333), (990111, 990334), (990111, 990335);

-- Expand every original milestone's journal copy. Pairing faction IDs keeps both ladders identical.
UPDATE `quest_template` SET
    `LogDescription` = 'Claim two field bags and the first supplies for your guild journey.',
    `QuestDescription` = 'Level five is where the road begins to feel longer than your pockets.$B$BA guild adventurer carries spare food, quest trophies, trade goods, and whatever the company needs next. Take these two field bags and keep one rule in mind: leave home with room for the unexpected.',
    `AreaDescription` = 'Collect Ondrik''s field bags for the road ahead.',
    `QuestCompletionLog` = 'Your first supplies are packed. The guild road can properly begin.'
WHERE `ID` IN (990300, 990320);

UPDATE `quest_template` SET
    `LogDescription` = 'Claim a larger pack as your responsibilities begin to grow.',
    `QuestDescription` = 'Ten levels teach the same lesson to every adventurer: preparation takes space.$B$BThis pack is large enough for dungeon supplies, gathered materials, and a few mistakes. Keep it organised. The person who can find a potion when the fight turns is worth more than the one carrying twenty forgotten trophies.',
    `AreaDescription` = 'Receive a larger pack from Marshal Ondrik.',
    `QuestCompletionLog` = 'You now have room to carry your share of the guild''s work.'
WHERE `ID` IN (990301, 990321);

UPDATE `quest_template` SET
    `LogDescription` = 'Take Ondrik''s contribution to your growing war chest.',
    `QuestDescription` = 'A guild cannot live on courage alone. Repairs, reagents, training, and travel all demand coin.$B$BTake this contribution, but remember what it represents. Spend to keep the company moving, not merely to make one member shine.',
    `AreaDescription` = 'Accept funds for training, repairs, and shared preparation.',
    `QuestCompletionLog` = 'The war chest is small, but it has begun.'
WHERE `ID` IN (990302, 990322);

UPDATE `quest_template` SET
    `LogDescription` = 'Claim a faction mount and the Tome of Apprentice Riding.',
    `QuestDescription` = 'The company''s road is growing too long to walk.$B$BThis mount will carry you, and the accompanying tome contains the first riding lesson. Read the tome before learning the mount. Once you are in the saddle, use that speed to reach your companions—not to leave them behind.',
    `AreaDescription` = 'Receive your mount and learn Apprentice Riding from Ondrik''s tome.',
    `QuestCompletionLog` = 'The first long road now lies beneath your mount''s hooves.'
WHERE `ID` IN (990303, 990323);

UPDATE `quest_template` SET
    `LogDescription` = 'Receive supplies for the next stage of the guild''s climb.',
    `QuestDescription` = 'Twenty-five levels is enough time to discover which habits carry a company and which ones slow it down.$B$BKeep the habits that bring people home: prepare before departure, share what others need, and do not mistake haste for progress. Take this coin and put those lessons to work.',
    `AreaDescription` = 'Accept Ondrik''s support for the next stage of progression.',
    `QuestCompletionLog` = 'Steady preparation keeps the guild moving forward.'
WHERE `ID` IN (990304, 990324);

UPDATE `quest_template` SET
    `LogDescription` = 'Claim a durable pack for longer dungeon expeditions.',
    `QuestDescription` = 'At thirty, the journeys grow longer and the trophies heavier.$B$BThis pack has survived dangers worse than a crowded bank. Fill it with what keeps your group alive first, what makes you rich second, and curiosities only if there is room left.',
    `AreaDescription` = 'Take Ondrik''s expedition pack.',
    `QuestCompletionLog` = 'You are equipped for longer journeys away from safe roads.'
WHERE `ID` IN (990305, 990325);

UPDATE `quest_template` SET
    `LogDescription` = 'Mark the midpoint of the climb and prepare for harder company.',
    `QuestDescription` = 'Thirty-five levels have sharpened your skills, but the next battles will test the company rather than the individual.$B$BWatch how your companions move. Learn who can lead, who can recover a failing fight, and who stays calm when the plan breaks. Those answers matter more than another blade.',
    `AreaDescription` = 'Hear Ondrik''s lesson about the harder road ahead.',
    `QuestCompletionLog` = 'The climb continues, now with the whole company in view.'
WHERE `ID` IN (990306, 990326);

UPDATE `quest_template` SET
    `LogDescription` = 'Claim a faster faction mount and the Tome of Journeyman Riding.',
    `QuestDescription` = 'You have earned a faster road.$B$BRead the Journeyman tome, then learn the mount beside it. Speed changes how quickly a guild can gather, recover, and answer a call—but only when its riders remember that arriving together is the point.',
    `AreaDescription` = 'Receive your swift mount and learn Journeyman Riding.',
    `QuestCompletionLog` = 'The road grows shorter, though the guild must still travel it together.'
WHERE `ID` IN (990307, 990327);

UPDATE `quest_template` SET
    `LogDescription` = 'Accept recognition for becoming a dependable guild adventurer.',
    `QuestDescription` = 'By forty-five, survival is no longer an accident.$B$BYou know when to press forward, when to wait for the group, and when a retreat saves more time than pride. Those are the instincts a guild builds its difficult victories upon. Take this coin as recognition of dependable work.',
    `AreaDescription` = 'Receive Ondrik''s recognition of your experience.',
    `QuestCompletionLog` = 'Experience has made you one of the company''s dependable hands.'
WHERE `ID` IN (990308, 990328);

UPDATE `quest_template` SET
    `LogDescription` = 'Claim a deep pack for the supplies demanded by endgame preparation.',
    `QuestDescription` = 'At fifty, every expedition seems to demand another set of supplies.$B$BUse this pack for the things the group cannot afford to forget: consumables, resistance gear, spare equipment, and the tools needed after a defeat. Prepared players turn recovery into another attempt instead of the end of the night.',
    `AreaDescription` = 'Receive Ondrik''s endgame supply pack.',
    `QuestCompletionLog` = 'Your supplies now match the weight of the challenges ahead.'
WHERE `ID` IN (990309, 990329);

UPDATE `quest_template` SET
    `LogDescription` = 'Take Ondrik''s final travelling funds before the level-sixty campaign.',
    `QuestDescription` = 'Only five levels remain before the old world opens its most dangerous doors.$B$BUse this money to finish your training and replace neglected equipment. More importantly, make sure the guild is not relying on a single tank, a single healer, or a single plan. A company ready for casualties is a company ready to continue.',
    `AreaDescription` = 'Prepare your training, equipment, and roster for level sixty.',
    `QuestCompletionLog` = 'The final preparations are underway.'
WHERE `ID` IN (990310, 990330);

UPDATE `quest_template` SET
    `LogDescription` = 'Receive Ondrik''s salute and prepare the guild for its first level-sixty raid.',
    `QuestDescription` = 'Level sixty is not the end of the climb. It is where the guild begins to be measured as one force.$B$BGather deliberately. Choose the main tank before moving, let that tank lead the physical route, and examine each pull before committing. Once battle begins, trust every member to perform their role. This pack and coin are for the first campaign beyond the levelling road.',
    `AreaDescription` = 'Accept Ondrik''s final levelling reward and prepare for the first raid.',
    `QuestCompletionLog` = 'The levelling road is complete. The guild campaign begins.'
WHERE `ID` IN (990311, 990331);
