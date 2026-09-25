-- WoW Progression guidance is advisory. Quests and milestones may recommend the next activity,
-- but never hard-lock travel, instance entry, or Raid Leader startup.
UPDATE `guild_progression_milestone`
SET `advisoryOnly` = 1
WHERE `advisoryOnly` <> 1;
