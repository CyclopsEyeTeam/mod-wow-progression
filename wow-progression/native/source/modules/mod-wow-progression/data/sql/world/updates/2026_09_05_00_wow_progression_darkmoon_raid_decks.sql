-- Finished level-60 Darkmoon decks can drop from Molten Core and Blackwing
-- Lair bosses. Each deck is an independent 5% roll; the deck itself starts
-- its stock quest and is turned in to Professor Thaddeus Paleo (entry 14847)
-- while the Darkmoon Faire is active in Elwynn Forest or Mulgore.
--
-- Deck -> stock reward:
--   Beasts (19228)     -> Darkmoon Card: Blue Dragon (19288)
--   Warlords (19257)   -> Darkmoon Card: Heroism (19287)
--   Elementals (19267) -> Darkmoon Card: Maelstrom (19289)
--   Portals (19277)    -> Darkmoon Card: Twisting Nether (19290)

DELETE FROM `creature_loot_template`
WHERE `Item` IN (19228, 19257, 19267, 19277)
  AND `Entry` IN
      (12118, 11982, 12259, 12057, 12056, 12264, 12098, 11988, 12018, 11502,
       12435, 13020, 12017, 11983, 14601, 11981, 14020, 11583);

INSERT INTO `creature_loot_template`
    (`Entry`, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`,
     `GroupId`, `MinCount`, `MaxCount`, `Comment`)
SELECT bosses.`Entry`, decks.`Item`, 0, 5.0, 0, 1, 0, 1, 1,
       CONCAT('WoW Progression: ', decks.`Label`)
FROM
    (SELECT 12118 AS `Entry` UNION ALL SELECT 11982 UNION ALL SELECT 12259
     UNION ALL SELECT 12057 UNION ALL SELECT 12056 UNION ALL SELECT 12264
     UNION ALL SELECT 12098 UNION ALL SELECT 11988 UNION ALL SELECT 12018
     UNION ALL SELECT 11502 UNION ALL SELECT 12435 UNION ALL SELECT 13020
     UNION ALL SELECT 12017 UNION ALL SELECT 11983 UNION ALL SELECT 14601
     UNION ALL SELECT 11981 UNION ALL SELECT 14020 UNION ALL SELECT 11583) bosses
CROSS JOIN
    (SELECT 19228 AS `Item`, 'Beasts Deck' AS `Label`
     UNION ALL SELECT 19257, 'Warlords Deck'
     UNION ALL SELECT 19267, 'Elementals Deck'
     UNION ALL SELECT 19277, 'Portals Deck') decks;

