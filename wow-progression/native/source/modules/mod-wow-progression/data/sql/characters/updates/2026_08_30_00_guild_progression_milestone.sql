-- mod-playerbot-guild-progression — Progression Spine milestone catalog.
-- Adds PROGRESSIONSPINEDESIGN.md sections 2/3's guild_progression_milestone table and
-- seeds the bracket 60/70/80 spine exactly as designed there. Deliberately DATA, not
-- code (that doc's own section 2: "adding, reordering, or retuning a stage is a SQL
-- row change, never a recompile") — same discipline as guild_progression_profile_slot
-- and guild_progression_gear_rule in the Phase 1 schema.
--
-- No FOREIGN KEY constraints, matching every other guild_progression_* table in this
-- module — referential integrity (a milestone's requirementValue naming a real raid
-- key) is a content-authoring concern, not something the DB enforces here.
--
-- RaidClear-typed rows are checked live against guild_progression_boss_kill
-- (GuildProgressionMgr::HasBossKillCredit) — that table already existed from the
-- Phase 1 schema but had no writer until this pass added
-- GuildProgressionMgr::RecordBossKill; see that function's own comment for what
-- still needs to call it (Raid Leader's own "expose completion to Guild Progression"
-- hook, not yet wired — see project-status.md).
--
-- IMPORTANT — requirementValue accuracy: only "mc" (Molten Core) is a raid key this
-- session actually confirmed exists as a real RaidLeaderRaidFlowProfile::key in
-- mod-playerbot-raid-leader's own RaidLeaderCatalog.cpp. Every other raidKey below
-- (ony, bwl, zg, aq20, aq40, naxx40, kara, gruul, mag, ssc, tk, hyjal, bt, za,
-- sunwell, naxx80, os, eoe, ulduar, toc, icc, rs) is the naming PROGRESSIONSPINEDESIGN.md
-- section 3 itself proposes, not yet cross-checked against a real Raid Leader profile
-- for that raid (most of those raids have no Raid Leader profile built yet at all).
-- If/when a raid's real profile key ends up different once it's actually built, this
-- migration's requirementValue for that row needs a matching update — a SQL edit, not
-- a recompile, per this table's whole point.
--
-- WARM-UP stages (PROGRESSIONSPINEDESIGN.md section 6): "3 dungeons OR 15 elites"
-- either satisfies the same pacing stage, represented here as two rows sharing one
-- orderIndex (both advisoryOnly) rather than one row with dual semantics the schema
-- doesn't otherwise support. Neither is functionally checkable yet — see
-- GuildProgressionMgr::PrintProgressionStatus's own comment on why DungeonCount/
-- EliteKillCount report "not yet tracked" rather than a guessed pass/fail.

DROP TABLE IF EXISTS `guild_progression_milestone`;
CREATE TABLE `guild_progression_milestone` (
  `id` INT(11) UNSIGNED NOT NULL AUTO_INCREMENT,
  `bracket` TINYINT(3) UNSIGNED NOT NULL DEFAULT 60 COMMENT '60/70/80',
  `orderIndex` INT(11) UNSIGNED NOT NULL DEFAULT 0 COMMENT 'position in the linear spine for this bracket; two rows may share one orderIndex (e.g. WARM-UP''s dungeon/elite alternatives)',
  `key` VARCHAR(64) NOT NULL COMMENT 'e.g. mc, warmup_60_dungeon -- unique within a bracket',
  `label` VARCHAR(64) NOT NULL COMMENT 'display text only, e.g. Molten Core',
  `requirementType` VARCHAR(16) NOT NULL DEFAULT 'LEVEL' COMMENT 'LEVEL|RAID_CLEAR|DUNGEON_COUNT|ELITE_KILL_COUNT|ITEM',
  `requirementValue` VARCHAR(64) NOT NULL DEFAULT '' COMMENT 'level number, raid key, or item entry as text -- meaning depends on requirementType',
  `requirementCount` INT(11) UNSIGNED NOT NULL DEFAULT 1 COMMENT 'only meaningful for DUNGEON_COUNT/ELITE_KILL_COUNT',
  `advisoryOnly` TINYINT(3) UNSIGNED NOT NULL DEFAULT 0 COMMENT '1 = informational only, never blocks progress to the next required stage',
  PRIMARY KEY (`id`),
  UNIQUE KEY `bracket_key` (`bracket`, `key`),
  KEY `bracket_orderIndex` (`bracket`, `orderIndex`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8 COMMENT='WoW Progression: Progression Spine milestone catalog (PROGRESSIONSPINEDESIGN.md section 2)';

-- ---------------------------------------------------------------------------
-- Bracket 60 (Vanilla) — PROGRESSIONSPINEDESIGN.md section 3.
-- ---------------------------------------------------------------------------
INSERT INTO `guild_progression_milestone`
  (`bracket`, `orderIndex`, `key`, `label`, `requirementType`, `requirementValue`, `requirementCount`, `advisoryOnly`)
VALUES
  (60, 0, 'level_60',           'Level 60',                  'LEVEL',           '60',    1,  0),
  (60, 1, 'warmup_60_dungeon',  'Warm-up (dungeons)',        'DUNGEON_COUNT',   '',      3,  1),
  (60, 1, 'warmup_60_elite',    'Warm-up (elite kills)',     'ELITE_KILL_COUNT','',      15, 1),
  (60, 2, 'mc',                 'Molten Core',                'RAID_CLEAR',      'mc',    1,  0),
  (60, 3, 'ony',                'Onyxia''s Lair',             'RAID_CLEAR',      'ony',   1,  0),
  (60, 4, 'bwl',                'Blackwing Lair',             'RAID_CLEAR',      'bwl',   1,  0),
  (60, 5, 'zg',                 'Zul''Gurub',                 'RAID_CLEAR',      'zg',    1,  1),
  (60, 6, 'aq20',               'Ruins of Ahn''Qiraj',        'RAID_CLEAR',      'aq20',  1,  1),
  (60, 7, 'aq40',               'Temple of Ahn''Qiraj',       'RAID_CLEAR',      'aq40',  1,  0),
  (60, 8, 'naxx40',             'Naxxramas',                  'RAID_CLEAR',      'naxx40',1,  1);

-- ---------------------------------------------------------------------------
-- Bracket 70 (TBC) — PROGRESSIONSPINEDESIGN.md section 3.
-- ---------------------------------------------------------------------------
INSERT INTO `guild_progression_milestone`
  (`bracket`, `orderIndex`, `key`, `label`, `requirementType`, `requirementValue`, `requirementCount`, `advisoryOnly`)
VALUES
  (70, 0,  'level_70',          'Level 70',                  'LEVEL',           '70',    1,  0),
  (70, 1,  'warmup_70_dungeon', 'Warm-up (dungeons)',        'DUNGEON_COUNT',   '',      3,  1),
  (70, 1,  'warmup_70_elite',   'Warm-up (elite kills)',     'ELITE_KILL_COUNT','',      15, 1),
  (70, 2,  'kara',              'Karazhan',                  'RAID_CLEAR',      'kara',  1,  0),
  (70, 3,  'gruul',             'Gruul''s Lair',              'RAID_CLEAR',      'gruul', 1,  1),
  (70, 4,  'mag',               'Magtheridon''s Lair',        'RAID_CLEAR',      'mag',   1,  1),
  (70, 5,  'ssc',               'Serpentshrine Cavern',       'RAID_CLEAR',      'ssc',   1,  0),
  (70, 6,  'tk',                'Tempest Keep',               'RAID_CLEAR',      'tk',    1,  0),
  (70, 7,  'hyjal',             'Mount Hyjal',                'RAID_CLEAR',      'hyjal', 1,  0),
  (70, 8,  'bt',                'Black Temple',               'RAID_CLEAR',      'bt',    1,  0),
  (70, 9,  'za',                'Zul''Aman',                  'RAID_CLEAR',      'za',    1,  1),
  (70, 10, 'sunwell',           'Sunwell Plateau',            'RAID_CLEAR',      'sunwell',1, 0);

-- ---------------------------------------------------------------------------
-- Bracket 80 (Wrath) — PROGRESSIONSPINEDESIGN.md section 3. Naxxramas (80) is the
-- primary (non-advisory) stage here for now; per that doc's own note, this drops to
-- advisory once UNDERBELLYOFNORTHRENDDESIGN.md's custom raid replaces it as the real
-- level-80 opener -- a future SQL update to this row, not a schema change.
-- ---------------------------------------------------------------------------
INSERT INTO `guild_progression_milestone`
  (`bracket`, `orderIndex`, `key`, `label`, `requirementType`, `requirementValue`, `requirementCount`, `advisoryOnly`)
VALUES
  (80, 0, 'level_80',           'Level 80',                  'LEVEL',           '80',     1,  0),
  (80, 1, 'warmup_80_dungeon',  'Warm-up (dungeons)',        'DUNGEON_COUNT',   '',       3,  1),
  (80, 1, 'warmup_80_elite',    'Warm-up (elite kills)',     'ELITE_KILL_COUNT','',       15, 1),
  (80, 2, 'naxx80',             'Naxxramas',                  'RAID_CLEAR',      'naxx80', 1,  0),
  (80, 3, 'os',                 'Obsidian Sanctum',           'RAID_CLEAR',      'os',     1,  1),
  (80, 4, 'eoe',                'Eye of Eternity',            'RAID_CLEAR',      'eoe',    1,  1),
  (80, 5, 'ulduar',             'Ulduar',                     'RAID_CLEAR',      'ulduar', 1,  0),
  (80, 6, 'toc',                'Trial of the Crusader',      'RAID_CLEAR',      'toc',    1,  0),
  (80, 7, 'icc',                'Icecrown Citadel',           'RAID_CLEAR',      'icc',    1,  0),
  (80, 8, 'rs',                 'The Ruby Sanctum',           'RAID_CLEAR',      'rs',     1,  1);
