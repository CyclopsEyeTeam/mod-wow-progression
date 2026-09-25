#pragma once

// Pure data model + pure logic for Guild Progression's persistent objects.
// Deliberately depends on nothing but Define.h/STL so it can be unit-tested
// without an AzerothCore/mod-playerbots build (see
// tests/GuildProgressionTypesTest.cpp), the same pattern
// RaidLeaderCatalog.h/RaidLeaderFlowPolicy.h use in the Raid Leader subsystem.

#include "Define.h"

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Progression roles (design doc GUILDPROGRESSIONDESIGN.md section 6).
// ---------------------------------------------------------------------------
enum class GuildProgressionRole {
  MainTank,
  Tank,
  Healer,
  RangedDamage,
  MeleeDamage
};

char const *GuildProgressionRoleToString(GuildProgressionRole role);

// Parses a role name (case-sensitive, matches GuildProgressionRoleToString's
// output). Returns false and leaves outRole unchanged on an unrecognized value.
bool GuildProgressionRoleFromString(std::string const &value,
                                    GuildProgressionRole &outRole);

// ---------------------------------------------------------------------------
// Roster membership state (design doc section 4/5: active roster vs
// bench/veteran).
// ---------------------------------------------------------------------------
enum class GuildProgressionRosterState : uint8 {
  Active = 0,
  Bench = 1,
  Veteran = 2
};

// ---------------------------------------------------------------------------
// Managed guild lifecycle state.
// ---------------------------------------------------------------------------
enum class GuildProgressionGuildState : uint8 { Active = 0, Disbanded = 1 };

// Progression brackets are exactly 60/70/80 (design doc section 2.2). Never
// silently accept anything else — the priority doc is explicit that under-level
// content must FAIL rather than be quietly substituted, and the same strictness
// applies to brackets.
bool IsValidGuildProgressionBracket(uint32 bracket);
uint32 NextGuildProgressionBracket(uint32 bracket);
char const *FinalRaidForGuildProgressionBracket(uint32 bracket);

// ---------------------------------------------------------------------------
// Persistent objects (design doc sections 4, 11, 12; priority doc Phase 1).
// Field names mirror the guild_progression_* table columns 1:1.
// ---------------------------------------------------------------------------

struct GuildProgressionGuild {
  uint32 id = 0;
  uint32 ownerGuidLow = 0; // characters.characters.guid of the owning player
  uint32 realGuildId =
      0; // characters.guild.guildid of the bound real in-game guild
  std::string name;
  uint8 faction = 0; // TeamId: TEAM_ALLIANCE=0, TEAM_HORDE=1
  uint32 bracket = 60;
  uint32 stage = 0;
  std::string profileKey = "default";
  GuildProgressionGuildState state = GuildProgressionGuildState::Active;
  uint32 createdAt = 0;
  uint32 updatedAt = 0;
};

struct GuildProgressionMember {
  uint32 id = 0;
  uint32 managedGuildId = 0;
  uint32 characterGuidLow =
      0; // characters.characters.guid of the bound Playerbot character
  std::string name;
  uint8 race = 0;
  uint8 playerClass = 0;
  GuildProgressionRole role = GuildProgressionRole::MeleeDamage;
  GuildProgressionRosterState rosterState = GuildProgressionRosterState::Active;
  uint32 bracket = 60;
  uint32 gearStage = 0;
  uint32 joinedAt = 0;
  std::string notes;
};

enum class GuildProgressionGroupPreparationState : uint8 {
  Queued = 0,
  Assembling = 1,
  Ready = 2,
  Active = 3,
  Complete = 4,
  Failed = 5
};

// Runtime handoff owned by Guild Progression. Raid Leader consumes this only
// after all selected characters have actually joined; queued login/invite work
// is never presented as a ready raid.
struct GuildProgressionPreparedGroup {
  uint32 managedGuildId = 0;
  uint32 ownerGuidLow = 0;
  std::string contentKey;
  uint32 requiredSize = 0;
  bool raid = false;
  GuildProgressionGroupPreparationState state =
      GuildProgressionGroupPreparationState::Queued;
  uint32 mainTankGuidLow = 0;
  uint32 observedMembers = 0;
  uint32 raidSessionId = 0;
  uint32 dismissalGraceMs = 0;
  std::vector<uint32> selectedMemberGuids;
  std::string detail;
};

// ---------------------------------------------------------------------------
// Progression spine milestones (PROGRESSIONSPINEDESIGN.md sections 2/3, added
// 2026-08-30). Pure catalog data -- one row per stage in a bracket's linear
// spine, loaded from guild_progression_milestone. Deliberately DATA, not code
// (that doc's own section 2: "adding, reordering, or retuning a stage is a
// SQL row change, never a recompile") -- mirrors how RaidLeaderRouteCatalog.cpp
// treats route data in the sibling Raid Leader subsystem.
// ---------------------------------------------------------------------------
enum class GuildProgressionMilestoneRequirementType : uint8 {
  Level = 0,        // requirementValue = character level, as text (e.g. "60")
  RaidClear = 1,    // requirementValue = raid key (e.g. "mc"), checked against
                    // guild_progression_boss_kill via HasBossKillCredit()
  DungeonCount = 2, // requirementCount = how many distinct dungeon completion
                    // keys have been credited to the managed guild
  EliteKillCount = 3, // requirementCount = how many elite kills -- same
                      // not-yet-tracked status as DungeonCount above
  Item = 4            // requirementValue = item entry, as text (not yet used by
                      // any seeded milestone; reserved per the design doc's own
                      // schema)
};

char const *GuildProgressionMilestoneRequirementTypeToString(
    GuildProgressionMilestoneRequirementType type);
bool GuildProgressionMilestoneRequirementTypeFromString(
    std::string const &value,
    GuildProgressionMilestoneRequirementType &outType);

struct GuildProgressionMilestone {
  uint32 id = 0;
  uint32 bracket = 60;
  uint32 orderIndex = 0;
  std::string key; // e.g. "mc", "warmup_60_dungeon" -- unique within a bracket
  std::string label; // e.g. "Molten Core" -- display text only
  GuildProgressionMilestoneRequirementType requirementType =
      GuildProgressionMilestoneRequirementType::Level;
  std::string requirementValue; // meaning depends on requirementType -- see the
                                // enum above
  uint32 requirementCount =
      1; // only meaningful for DungeonCount/EliteKillCount
  // Informational only -- an advisory stage is shown in status output and can
  // be reported as "not yet cleared," but never blocks progress to the next
  // non-advisory stage, and (once section 0a/0f's instance-entry gating is
  // built) never blocks raid entry either.
  bool advisoryOnly = false;
};
