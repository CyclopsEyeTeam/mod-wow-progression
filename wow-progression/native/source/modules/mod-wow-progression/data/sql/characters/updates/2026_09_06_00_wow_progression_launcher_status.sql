-- Read-only launcher projection owned and refreshed by mod-wow-progression.
-- The launcher may present these values but must never infer progression rules
-- from the underlying milestone/reward tables.
CREATE TABLE IF NOT EXISTS `wow_progression_launcher_status` (
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `ownerGuid` INT(11) UNSIGNED NOT NULL,
  `realGuildId` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `guildName` VARCHAR(24) NOT NULL DEFAULT '',
  `statusVersion` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 1,
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `currentRaidKey` VARCHAR(64) NOT NULL DEFAULT '',
  `currentRaidName` VARCHAR(96) NOT NULL DEFAULT '',
  `raidActive` TINYINT(1) UNSIGNED NOT NULL DEFAULT 0,
  `raidPhase` VARCHAR(32) NOT NULL DEFAULT '',
  `bossCount` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `bossRequired` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `clearCount` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `requiredClears` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `nextObjective` VARCHAR(128) NOT NULL DEFAULT '',
  `nextUnlock` VARCHAR(128) NOT NULL DEFAULT '',
  `guildGearStage` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `guildGearTier` VARCHAR(64) NOT NULL DEFAULT 'Baseline',
  `rosterTotal` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `rosterActive` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `rosterBench` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `rosterVeteran` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `rosterOnline` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `rosterAlive` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `rosterGrouped` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 0,
  `updatedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`managedGuildId`),
  UNIQUE KEY `ownerGuid` (`ownerGuid`),
  KEY `realGuildId` (`realGuildId`),
  KEY `updatedAt` (`updatedAt`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4
  COMMENT='Read-only launcher projection authored by mod-wow-progression';
