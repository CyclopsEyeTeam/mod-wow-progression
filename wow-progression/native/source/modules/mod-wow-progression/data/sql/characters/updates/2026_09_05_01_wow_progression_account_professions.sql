-- Account-wide profession skill ledger for WoW Progression 0.2.1.
-- Values only are shared. Spell/recipe knowledge remains on each character.

CREATE TABLE IF NOT EXISTS `guild_progression_account_profession` (
  `accountId` INT UNSIGNED NOT NULL,
  `skillId` SMALLINT UNSIGNED NOT NULL,
  `value` SMALLINT UNSIGNED NOT NULL DEFAULT 1,
  `maxValue` SMALLINT UNSIGNED NOT NULL DEFAULT 75,
  `skillStep` TINYINT UNSIGNED NOT NULL DEFAULT 1,
  `updatedAt` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (`accountId`, `skillId`),
  KEY `idx_guild_progression_account_profession_skill` (`skillId`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- Seed the ledger from every existing character, retaining the highest level
-- already earned anywhere on each account. Future changes are kept current by
-- PlayerScript skill hooks and login reconciliation.
INSERT INTO `guild_progression_account_profession`
  (`accountId`, `skillId`, `value`, `maxValue`, `skillStep`)
SELECT
  `c`.`account`,
  `cs`.`skill`,
  MAX(`cs`.`value`),
  MAX(`cs`.`max`),
  LEAST(6, GREATEST(1, CEIL(MAX(`cs`.`max`) / 75)))
FROM `character_skills` AS `cs`
INNER JOIN `characters` AS `c` ON `c`.`guid` = `cs`.`guid`
WHERE `cs`.`skill` IN (129, 164, 165, 171, 182, 185, 186, 197, 202, 333, 356, 393, 755, 773)
GROUP BY `c`.`account`, `cs`.`skill`
ON DUPLICATE KEY UPDATE
  `value` = GREATEST(`value`, VALUES(`value`)),
  `maxValue` = GREATEST(`maxValue`, VALUES(`maxValue`)),
  `skillStep` = GREATEST(`skillStep`, VALUES(`skillStep`));
