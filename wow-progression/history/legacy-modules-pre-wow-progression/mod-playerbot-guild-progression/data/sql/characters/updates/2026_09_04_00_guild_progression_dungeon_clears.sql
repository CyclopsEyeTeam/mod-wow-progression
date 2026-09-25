-- Persistent, distinct level-60 dungeon completion credits for the shared
-- Guild Progression warm-up milestone. Repeating the same dungeon can still
-- yield normal loot, but the unique key prevents it counting twice here.

CREATE TABLE IF NOT EXISTS `guild_progression_dungeon_clear` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `mapId` INT(11) UNSIGNED NOT NULL,
  `bossEntry` INT(11) UNSIGNED NOT NULL,
  `dungeonKey` VARCHAR(64) NOT NULL,
  `clearedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  UNIQUE KEY `managedGuildId_dungeonKey` (`managedGuildId`, `dungeonKey`),
  KEY `managedGuildId_bracket` (`managedGuildId`, `bracket`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: distinct dungeon clears credited to a managed guild';

