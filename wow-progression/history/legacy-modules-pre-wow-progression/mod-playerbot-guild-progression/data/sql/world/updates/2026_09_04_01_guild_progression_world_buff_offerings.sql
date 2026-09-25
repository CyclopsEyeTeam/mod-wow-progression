-- Guild Progression v0.5.3: repeatable level-60 war offerings at Marshal Ondrik.
-- One player supplies the materials and gold; the NPC script applies the selected authentic
-- vanilla world buff to every living, online member of that player's current party or raid.

DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 990340 AND 990344;
DELETE FROM `creature_questender` WHERE `quest` BETWEEN 990340 AND 990344;
DELETE FROM `quest_template_addon` WHERE `ID` BETWEEN 990340 AND 990344;
DELETE FROM `quest_template` WHERE `ID` BETWEEN 990340 AND 990344;

INSERT INTO `quest_template`
    (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `SuggestedGroupNum`, `RewardMoney`,
     `AllowableRaces`, `LogTitle`, `LogDescription`, `QuestDescription`, `AreaDescription`,
     `QuestCompletionLog`, `RequiredItemId1`, `RequiredItemCount1`)
VALUES
    (990340, 2, 60, 60, 0, -20000,
     0, 'War Offering: Dragonslayer',
     'Bring 5 Rugged Leather and 2 gold to prepare a Dragonslayer blessing for your company.',
     'A dragon''s victory becomes more than a trophy when a whole company carries its courage.$B$BBring me five pieces of Rugged Leather and two gold for the heralds, messengers, and ceremony. When the offering is complete, every living member of your current party or raid will receive Rallying Cry of the Dragonslayer.',
     'Bring 5 Rugged Leather and 2 gold to Marshal Ondrik.',
     'The company stands beneath the Rallying Cry of the Dragonslayer.',
     8170, 5),
    (990341, 2, 60, 60, 0, -20000,
     0, 'War Offering: Zandalar',
     'Bring 5 Dreamfoil and 2 gold to prepare the Spirit of Zandalar for your company.',
     'The old island rites demand worthy incense and a tribute honestly given.$B$BBring me five Dreamfoil and two gold. I will bind the offering to the Eye and call the Spirit of Zandalar upon every living member of your current party or raid.',
     'Bring 5 Dreamfoil and 2 gold to Marshal Ondrik.',
     'The Spirit of Zandalar strengthens the company.',
     13463, 5),
    (990342, 2, 60, 60, 0, -20000,
     0, 'War Offering: Songflower',
     'Bring 5 Golden Sansam and 2 gold to prepare a Songflower blessing for your company.',
     'Felwood''s flowers remember harmony even where the forest has forgotten it.$B$BBring me five Golden Sansam and two gold to steady the ritual. Completing the offering will grant Songflower Serenade to every living member of your current party or raid.',
     'Bring 5 Golden Sansam and 2 gold to Marshal Ondrik.',
     'The Songflower Serenade moves through the company.',
     13464, 5),
    (990343, 2, 60, 60, 0, -20000,
     0, 'War Offering: The Warchief',
     'Bring 10 Runecloth and 2 gold to prepare the Warchief''s Blessing for your company.',
     'This blessing belongs to the strength of a warband, not to a factional queue in a distant city.$B$BBring me ten Runecloth for the company''s standards and two gold for their fittings. Every living member of your current party or raid will receive the Warchief''s Blessing when the offering is complete.',
     'Bring 10 Runecloth and 2 gold to Marshal Ondrik.',
     'The Warchief''s Blessing settles upon the assembled company.',
     14047, 10),
    (990344, 2, 60, 60, 0, -30000,
     0, 'War Offering: Dire Maul Tribute',
     'Bring 5 Thorium Bars and 3 gold to prepare the three Dire Maul tribute blessings.',
     'A proper tribute rewards nerve, strength, and cunning together.$B$BBring me five Thorium Bars and three gold to fashion a compact tribute worthy of the Gordok court. Every living member of your current party or raid will receive Mol''dar''s Moxie, Fengus'' Ferocity, and Slip''kik''s Savvy.',
     'Bring 5 Thorium Bars and 3 gold to Marshal Ondrik.',
     'The three blessings of the Dire Maul tribute pass through the company.',
     12359, 5);

-- SpecialFlags 1 is the core's native repeatable-quest flag. These are preparation sinks rather
-- than one-time progression gates, so a company may replace buffs lost to death by paying again.
INSERT INTO `quest_template_addon` (`ID`, `SpecialFlags`) VALUES
    (990340, 1),
    (990341, 1),
    (990342, 1),
    (990343, 1),
    (990344, 1);

INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES
    (990110, 990340), (990110, 990341), (990110, 990342), (990110, 990343), (990110, 990344),
    (990111, 990340), (990111, 990341), (990111, 990342), (990111, 990343), (990111, 990344);

INSERT INTO `creature_questender` (`id`, `quest`) VALUES
    (990110, 990340), (990110, 990341), (990110, 990342), (990110, 990343), (990110, 990344),
    (990111, 990340), (990111, 990341), (990111, 990342), (990111, 990343), (990111, 990344);
