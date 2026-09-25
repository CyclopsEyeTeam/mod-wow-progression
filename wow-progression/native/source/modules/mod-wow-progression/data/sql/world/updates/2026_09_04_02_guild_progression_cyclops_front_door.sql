-- Guild Progression v0.5.4: the Cyclops Eye replaces static starting-zone Envoys.
-- Keep the old creature templates for save/content compatibility, but remove every world spawn.
-- Guild founding/binding now lives in Ondrik's gossip, opened directly by using the Eye.

DELETE FROM `creature`
WHERE `id` IN (990100, 990101, 990102, 990103, 990104, 990105, 990106, 990107);

-- "The Eye Opens" is the first quest in both faction ladders. Award the standard Guild Tabard;
-- Ondrik's new founding option appears in the same menu, allowing the player to establish the
-- guild before accepting or turning in this introductory quest.
UPDATE `quest_template`
SET `RewardItem1` = 5976, `RewardAmount1` = 1,
    `LogDescription` = 'Found or bind your Progression Guild through the Cyclops Eye and receive its first tabard.',
    `QuestDescription` = 'So, you are the newest name beneath the banner. Good.$B$BI have watched guilds begin with less than courage and become legends. I have also watched strong companies scatter because nobody remembered why they marched together. Use the Eye to found or bind your Progression Guild, then carry this tabard as the first visible sign of the company you are building.',
    `AreaDescription` = 'Establish your Progression Guild and receive its first guild tabard.',
    `QuestCompletionLog` = 'Your Progression Guild has its first banner. Equip the tabard and begin the climb.'
WHERE `ID` IN (990312, 990332);
