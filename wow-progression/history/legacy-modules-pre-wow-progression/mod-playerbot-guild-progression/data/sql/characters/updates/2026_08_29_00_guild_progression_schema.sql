-- mod-playerbot-guild-progression — Phase 1 foundation schema.
-- Adds the persistent objects listed in GUILDPROGRESSIONPRIORITY.md Phase 1:
-- managed guild, guild member, boss kill, raid session, gear rule, profile slot.
-- No FOREIGN KEY constraints: referential integrity is enforced in the module
-- (GuildProgressionMgr), matching the "no destructive/fragile schema" and
-- "use transactions where practical" guidance in the design doc, and avoiding
-- any dependency on cross-file SQL apply ordering.

-- ---------------------------------------------------------------------------
-- guild_progression_guild — one row per managed progression guild.
-- ---------------------------------------------------------------------------
DROP TABLE IF EXISTS `guild_progression_guild`;
CREATE TABLE `guild_progression_guild` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `ownerGuid` INT(11) UNSIGNED NOT NULL COMMENT 'characters.characters.guid of the owning player',
  `guildId` INT(11) UNSIGNED NOT NULL COMMENT 'characters.guild.guildid of the bound real in-game guild',
  `name` VARCHAR(24) NOT NULL COMMENT 'cached copy of the bound guild''s name',
  `faction` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0 COMMENT '0=Alliance,1=Horde (Player::GetTeamId())',
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60 COMMENT 'active progression bracket: 60/70/80',
  `stage` INT(11) UNSIGNED NOT NULL DEFAULT 0 COMMENT 'current progression stage within the active bracket',
  `profileKey` VARCHAR(64) NOT NULL DEFAULT 'default' COMMENT 'roster profile used for drafting/composition',
  `state` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0 COMMENT '0=active,1=disbanded',
  `createdAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `updatedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  UNIQUE KEY `ownerGuid` (`ownerGuid`) COMMENT 'one managed guild per owning player',
  UNIQUE KEY `guildId` (`guildId`) COMMENT 'one managed guild per real in-game guild'
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: managed progression guilds';

-- ---------------------------------------------------------------------------
-- guild_progression_member — persistent roster members bound to real characters.
-- ---------------------------------------------------------------------------
DROP TABLE IF EXISTS `guild_progression_member`;
CREATE TABLE `guild_progression_member` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `characterGuid` INT(11) UNSIGNED NOT NULL COMMENT 'characters.characters.guid of the bound Playerbot character',
  `name` VARCHAR(12) NOT NULL COMMENT 'persistent character name, cached for reporting while offline',
  `race` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0,
  `class` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0,
  `role` VARCHAR(16) NOT NULL DEFAULT 'MeleeDamage' COMMENT 'MainTank|Tank|Healer|RangedDamage|MeleeDamage',
  `rosterState` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0 COMMENT '0=active,1=bench,2=veteran',
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `gearStage` INT(11) UNSIGNED NOT NULL DEFAULT 0 COMMENT 'highest gear-rule stage applied to this member',
  `joinedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `notes` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`id`),
  UNIQUE KEY `characterGuid` (`characterGuid`) COMMENT 'a character GUID belongs to at most one managed roster',
  KEY `managedGuildId` (`managedGuildId`),
  KEY `managedGuildId_role` (`managedGuildId`, `role`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: persistent guild roster members';

-- ---------------------------------------------------------------------------
-- guild_progression_raid_session — one row per raid formation/attempt.
-- ---------------------------------------------------------------------------
DROP TABLE IF EXISTS `guild_progression_raid_session`;
CREATE TABLE `guild_progression_raid_session` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `raidKey` VARCHAR(64) NOT NULL COMMENT 'e.g. molten-core (mirrors RaidLeaderRaidFlowProfile::key)',
  `mapId` INT(11) UNSIGNED NOT NULL,
  `instanceId` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `state` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0 COMMENT '0=forming,1=staged,2=active,3=complete,4=aborted',
  `startedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `endedAt` INT(11) UNSIGNED DEFAULT NULL,
  PRIMARY KEY (`id`),
  KEY `managedGuildId_raidKey` (`managedGuildId`, `raidKey`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: one row per raid formation/attempt';

-- ---------------------------------------------------------------------------
-- guild_progression_boss_kill — persisted boss kills for milestone tracking.
-- ---------------------------------------------------------------------------
DROP TABLE IF EXISTS `guild_progression_boss_kill`;
CREATE TABLE `guild_progression_boss_kill` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `managedGuildId` INT(11) UNSIGNED NOT NULL,
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `mapId` INT(11) UNSIGNED NOT NULL,
  `bossEntry` INT(11) UNSIGNED NOT NULL,
  `bossKey` VARCHAR(64) NOT NULL COMMENT 'catalog key, e.g. mc-ragnaros (mirrors RaidLeaderProfile::key)',
  `raidSessionId` INT(11) UNSIGNED DEFAULT NULL COMMENT 'guild_progression_raid_session.id, looked up in the module (no FK)',
  `killedAt` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `progressionCredit` TINYINT(3) UNSIGNED NOT NULL DEFAULT 1 COMMENT '0 = practice/test kill, does not advance progression',
  PRIMARY KEY (`id`),
  KEY `managedGuildId_bossKey` (`managedGuildId`, `bossKey`),
  KEY `raidSessionId` (`raidSessionId`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: persisted boss kills for milestone tracking';

-- ---------------------------------------------------------------------------
-- guild_progression_gear_rule — data-driven bot gear-upgrade library.
-- ---------------------------------------------------------------------------
DROP TABLE IF EXISTS `guild_progression_gear_rule`;
CREATE TABLE `guild_progression_gear_rule` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `stage` INT(11) UNSIGNED NOT NULL DEFAULT 0,
  `role` VARCHAR(16) NOT NULL DEFAULT '*' COMMENT 'MainTank|Tank|Healer|RangedDamage|MeleeDamage|* (any role)',
  `class` TINYINT(3) UNSIGNED DEFAULT NULL COMMENT 'NULL = applies to any class in the role',
  `itemEntry` INT(11) UNSIGNED NOT NULL,
  `count` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 1,
  `slot` VARCHAR(32) NOT NULL DEFAULT '' COMMENT 'optional equip-slot hint for the applier',
  `comment` VARCHAR(255) NOT NULL DEFAULT '',
  PRIMARY KEY (`id`),
  KEY `lookup` (`bracket`, `stage`, `role`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: data-driven bot gear-upgrade library';

-- ---------------------------------------------------------------------------
-- guild_progression_profile_slot — desired roster composition per profile.
-- ---------------------------------------------------------------------------
DROP TABLE IF EXISTS `guild_progression_profile_slot`;
CREATE TABLE `guild_progression_profile_slot` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `profileKey` VARCHAR(64) NOT NULL DEFAULT 'default',
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60,
  `role` VARCHAR(16) NOT NULL DEFAULT 'MeleeDamage',
  `class` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0,
  `count` SMALLINT(5) UNSIGNED NOT NULL DEFAULT 1,
  `name` VARCHAR(12) DEFAULT NULL COMMENT 'optional deterministic named-slot identity (design doc section 8 Phase B); NULL = drafted from any adopted character matching bracket/role/class',
  PRIMARY KEY (`id`),
  KEY `profileKey_bracket` (`profileKey`, `bracket`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: desired roster composition per profile (design, not specific bots)';
