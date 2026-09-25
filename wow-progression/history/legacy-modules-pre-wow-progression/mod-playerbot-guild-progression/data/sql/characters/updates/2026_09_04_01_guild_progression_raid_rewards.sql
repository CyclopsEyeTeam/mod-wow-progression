-- Repeatable raid clears and durable one-time rewards for Guild Progression.
-- A clear is unique per managed guild, raid key, and instance lockout. This
-- deliberately differs from guild_progression_boss_kill, whose first-clear
-- credit answers the Progression Spine's simpler "have we done this?" question.

CREATE TABLE IF NOT EXISTS `guild_progression_raid_clear` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `bracket` TINYINT(3) UNSIGNED NOT NULL,
  `raidKey` VARCHAR(64) NOT NULL,
  `mapId` INT(11) UNSIGNED NOT NULL,
  `instanceId` INT(11) UNSIGNED NOT NULL,
  `bossEntry` INT(11) UNSIGNED NOT NULL,
  `raidSessionId` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `clearedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  UNIQUE KEY `guild_raid_lockout` (`managedGuildId`, `raidKey`, `instanceId`),
  KEY `guild_bracket_raid` (`managedGuildId`, `bracket`, `raidKey`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: repeatable full raid clears by lockout';

CREATE TABLE IF NOT EXISTS `guild_progression_reward_claim` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `recipientGuid` INT(11) UNSIGNED NOT NULL,
  `rewardKey` VARCHAR(96) NOT NULL,
  `itemEntry` INT(11) UNSIGNED NOT NULL,
  `claimedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  UNIQUE KEY `guild_reward` (`managedGuildId`, `rewardKey`),
  KEY `recipientGuid` (`recipientGuid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: idempotent feat and player gear rewards';

-- Earlier Guild Progression versions retained only one lifetime final-boss
-- credit per raid key. Preserve that confirmed clear as one synthetic legacy
-- lockout so an already-completed Molten Core is not forgotten by this update.
DELETE `raidClear`
FROM `guild_progression_raid_clear` AS `raidClear`
INNER JOIN `guild_progression_boss_kill` AS `bossKill`
    ON `raidClear`.`instanceId` = 2147483648 + `bossKill`.`id`
WHERE `bossKill`.`progressionCredit` = 1
  AND `bossKill`.`bossKey` IN ('mc', 'zg', 'bwl');

INSERT IGNORE INTO `guild_progression_raid_clear`
    (`managedGuildId`, `bracket`, `raidKey`, `mapId`, `instanceId`, `bossEntry`,
     `raidSessionId`, `clearedAt`)
SELECT `managedGuildId`, `bracket`, `bossKey`, `mapId`, 2147483648 + `id`,
       `bossEntry`, COALESCE(`raidSessionId`, 0), `killedAt`
FROM `guild_progression_boss_kill`
WHERE `progressionCredit` = 1 AND `bossKey` IN ('mc', 'zg', 'bwl');
