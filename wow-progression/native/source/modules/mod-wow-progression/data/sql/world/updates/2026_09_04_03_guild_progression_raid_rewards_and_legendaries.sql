-- Guild Progression raid feat reward plus a smoother legendary-material pass.
-- Raider's Thunderfury is a distinct item entry and name, while intentionally
-- retaining the authentic Thunderfury model, stats, and proc.

DELETE FROM `item_template` WHERE `entry` = 990203;
INSERT INTO `item_template` VALUES
(990203, 2, 7, -1, 'Raider''s Thunderfury', 30606, 5, 0, 0, 1,
 615704, 123140, 13, -1, -1, 80, 60, 0, 0, 0, 0, 0, 0, 0,
 1, 1, 0, 3, 5, 7, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
 0, 0, 0, 0, 0, 0, 0, 44, 115, 0, 16, 30, 3, 0, 0, 8, 9,
 0, 0, 0, 1900, 0, 0, 21992, 2, 0, 4, -1, 0, -1, 0, 2, 0,
 0, -1, 0, -1, 0, 0, 0, 0, -1, 0, -1, 0, 0, 0, 0, -1,
 0, -1, 0, 0, 0, 0, -1, 0, -1, 1, '', 0, 0, 0, 0, 0,
 1, 1, 0, 0, 0, 0, 125, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
 0, 0, -1, -20, 0, 0, 0, '', 0, 0, 0, 0, 0, 12340);

-- The original legendary paths remain quests and still require their defining
-- raids. This removes lottery-length repetition without turning them into free
-- vendor items.
UPDATE `creature_loot_template`
SET `Chance` = GREATEST(`Chance`, 20)
WHERE `Item` IN (18563, 18564, 17204, 32837, 32838);

UPDATE `creature_loot_template`
SET `Chance` = GREATEST(`Chance`, 50)
WHERE `Item` = 17203;

UPDATE `creature_loot_template`
SET `Chance` = GREATEST(`Chance`, 25)
WHERE `Item` IN (18562, 45038);

UPDATE `gameobject_loot_template`
SET `Chance` = GREATEST(`Chance`, 25)
WHERE `Item` = 45038;

UPDATE `creature_loot_template`
SET `Chance` = GREATEST(`Chance`, 75)
WHERE `Item` = 50274;

UPDATE `gameobject_loot_template`
SET `Chance` = GREATEST(`Chance`, 75)
WHERE `Item` = 50274;

-- Thunderfury keeps both bindings, Ragnaros, and Elementium in its story, but
-- asks for three bars rather than ten. Shadowmourne keeps its full ICC chain
-- while reducing the shard grind from fifty to twenty-five.
UPDATE `quest_template`
SET `RequiredItemCount1` = 3
WHERE `ID` = 7786 AND `RequiredItemId1` = 17771;

UPDATE `quest_template`
SET `RequiredItemCount1` = 25
WHERE `ID` = 24548 AND `RequiredItemId1` = 50274;
