-- One permanent profession tool for WoW Progression. Spell requirements are
-- narrowly redirected to this item by GuildProgressionMgr; its TotemCategory
-- also matches Wrath's standard multi-tool category for compatibility.

DELETE FROM `item_template` WHERE `entry` = 990204;
INSERT INTO `item_template`
    (`entry`, `class`, `subclass`, `SoundOverrideSubclass`, `name`, `displayid`,
     `Quality`, `Flags`, `BuyCount`, `BuyPrice`, `SellPrice`, `InventoryType`,
     `AllowableClass`, `AllowableRace`, `ItemLevel`, `RequiredLevel`, `maxcount`,
     `stackable`, `Material`, `BagFamily`, `TotemCategory`, `description`,
     `VerifiedBuild`)
VALUES
    (990204, 7, 3, -1, 'Cyclops Tool', 57379,
     2, 0, 1, 100, 25, 0,
     -1, -1, 1, 1, 0,
     1, 5, 0, 161,
     'Pick, knife, hammer, spanner, rod and firestarter. Keep the adventure; remove the errands.',
     12340);

-- Standard equipment for every newly created character. Existing characters
-- can obtain it with `.additem 990204` during this first test pass.
DELETE FROM `playercreateinfo_item` WHERE `itemid` = 990204;
INSERT INTO `playercreateinfo_item` (`race`, `class`, `itemid`, `amount`)
VALUES (0, 0, 990204, 1);
