#include "GuildProgressionMgr.h"
#include "GuildHeadquarters.h"
#include "CharacterCache.h"

#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "DBCStructure.h"
#include "DatabaseEnv.h"
#include "Event.h"
#include "GameTime.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Item.h"
#include "ItemPackets.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

// Phase 2 (roster adoption + level sync): real mod-playerbots APIs. Only
// reachable when this module actually compiled, which CMakeLists.txt only
// allows once it has verified mod-playerbots' headers exist (PLAYERBOT_FOUND).
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotFactory.h"
#include "PlayerbotMgr.h"
#include "RandomPlayerbotMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StatsWeightCalculator.h"

// v0.4.12 (FormGroupForOwner, section 0j): AiFactory::GetPlayerRoles is the
// real, verified role lookup (works identically on a real player or a bot --
// pure class+spec-tab read, nothing bot-specific);
// GroupInviteOperation/PlayerbotWorldThreadProcessor are the real, already-used
// primitives mod-playerbots' own bot-login code queues a group invite through
// -- both header paths and every signature used below were staged and read
// directly from source this session, not guessed
// (modules/mod-playerbots/src/Bot/Factory/AiFactory.h and
// modules/mod-playerbots/src/Script/WorldThr/PlayerbotOperations.h /
// PlayerbotWorldThreadProcessor.h).
#include "AiFactory.h"
#include "PlayerbotOperations.h"
#include "PlayerbotWorldThreadProcessor.h"

#include "ObjectGuid.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <utility>

namespace {
class GuildProgressionGroupRemoveOperation : public PlayerbotOperation {
public:
  GuildProgressionGroupRemoveOperation(ObjectGuid ownerGuid,
                                       ObjectGuid memberGuid)
      : _ownerGuid(ownerGuid), _memberGuid(memberGuid) {}

  bool Execute() override {
    Player *owner = ObjectAccessor::FindConnectedPlayer(_ownerGuid);
    Group *group = owner ? owner->GetGroup() : nullptr;
    if (!group || !group->IsMember(_memberGuid))
      return false;

    group->RemoveMember(_memberGuid);
    return true;
  }

  ObjectGuid GetBotGuid() const override { return _ownerGuid; }
  uint32 GetPriority() const override { return 50; }
  std::string GetName() const override { return "GuildProgressionGroupRemove"; }
  bool IsValid() const override {
    return ObjectAccessor::FindConnectedPlayer(_ownerGuid) != nullptr;
  }

private:
  ObjectGuid _ownerGuid;
  ObjectGuid _memberGuid;
};

struct Level60DungeonCredit {
  uint32 mapId;
  uint32 finalBossEntry;
  char const *key;
  char const *name;
};

// Final-boss identities are sourced from this tree's world data
// (instance_encounters.sql and creature templates), not inferred from names at
// runtime. One clear of each key can count toward the shared guild warm-up.
constexpr std::array<Level60DungeonCredit, 5> LEVEL_60_DUNGEONS = {{
    {230, 9019, "blackrock-depths", "Blackrock Depths"},
    {229, 10363, "blackrock-spire", "Blackrock Spire"},
    {429, 11501, "dire-maul", "Dire Maul"},
    {289, 1853, "scholomance", "Scholomance"},
    {329, 10440, "stratholme", "Stratholme"},
}};

struct RaidCompletionCredit {
  uint32 bracket;
  uint32 mapId;
  uint32 finalBossEntry;
  char const *key;
  char const *name;
};

// A clear is credited only from the raid's real final boss. The bracket is
// explicit rather than inferred from player level, leaving later 70/80 reward
// and difficulty passes independent from the level-60 rules in this change.
constexpr std::array<RaidCompletionCredit, 15> RAID_COMPLETIONS = {{
    {60, 409, 11502, "mc", "Molten Core"},
    {60, 249, 10184, "ony", "Onyxia's Lair"},
    {60, 309, 14834, "zg", "Zul'Gurub"},
    {60, 469, 11583, "bwl", "Blackwing Lair"},
    {60, 531, 15727, "aq40", "Temple of Ahn'Qiraj"},
    {60, 533, 15990, "naxx40", "Classic Naxxramas"},
    {70, 532, 15690, "kara", "Karazhan"},
    {70, 565, 19044, "gruul", "Gruul's Lair"},
    {70, 544, 17257, "mag", "Magtheridon's Lair"},
    {70, 548, 21212, "ssc", "Serpentshrine Cavern"},
    {70, 550, 19622, "tk", "Tempest Keep"},
    {70, 534, 17968, "hyjal", "Mount Hyjal"},
    {70, 564, 22917, "bt", "Black Temple"},
    {70, 568, 23863, "za", "Zul'Aman"},
    {70, 580, 25315, "sunwell", "Sunwell Plateau"},
}};

constexpr uint32 RAIDERS_THUNDERFURY_ITEM = 990203;
constexpr uint32 CYCLOPS_TOOL_ITEM = 990204;

constexpr std::array<uint32, 7> BRACKET_60_RAIDS = {{249, 309, 409, 469, 509,
                                                      531, 533}};
constexpr std::array<uint32, 9> BRACKET_70_RAIDS = {{532, 534, 544, 548, 550,
                                                      564, 565, 568, 580}};
constexpr std::array<uint32, 7> BRACKET_80_RAIDS = {{603, 615, 616, 624, 631,
                                                      649, 724}};

template <std::size_t Size>
bool ContainsMap(std::array<uint32, Size> const &maps, uint32 mapId) {
  return std::find(maps.begin(), maps.end(), mapId) != maps.end();
}

// Three guaranteed, real Molten Core tier pieces per playable vanilla class.
// The clear number selects a different slot. PlayerbotFactory continues to
// build each bot's full role/spec loadout independently; these are exclusively
// for the human guild owner, who must never be omitted from guild rewards.
constexpr std::array<std::array<uint32, 3>, 12> MOLTEN_CORE_PLAYER_REWARDS = {{
    {{0, 0, 0}},             // class 0
    {{16861, 16862, 16863}}, // Warrior
    {{16853, 16854, 16855}}, // Paladin
    {{16845, 16846, 16847}}, // Hunter
    {{16820, 16821, 16822}}, // Rogue
    {{16811, 16812, 16813}}, // Priest
    {{19382, 19386, 19380}}, // Death Knight fallback (not a level-60 roster class)
    {{16837, 16838, 16839}}, // Shaman
    {{16795, 16796, 16797}}, // Mage
    {{16803, 16804, 16805}}, // Warlock
    {{0, 0, 0}},             // class 10
    {{16828, 16829, 16830}}, // Druid
}};

bool IsGuildProgressionProfessionSkill(uint32 skillLine) {
  switch (skillLine) {
  case SKILL_FIRST_AID:
  case SKILL_BLACKSMITHING:
  case SKILL_LEATHERWORKING:
  case SKILL_ALCHEMY:
  case SKILL_HERBALISM:
  case SKILL_COOKING:
  case SKILL_MINING:
  case SKILL_TAILORING:
  case SKILL_ENGINEERING:
  case SKILL_ENCHANTING:
  case SKILL_FISHING:
  case SKILL_SKINNING:
  case SKILL_JEWELCRAFTING:
  case SKILL_INSCRIPTION:
    return true;
  default:
    return false;
  }
}

bool HasOutOfEraProgressionGear(Player const* bot, uint32 gearStage) {
  if (!bot || bot->GetLevel() != 60 || !gearStage)
    return false;

  for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot) {
    Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    ItemTemplate const* itemTemplate = item ? item->GetTemplate() : nullptr;
    if (!itemTemplate)
      continue;

    if (gearStage == 1 && itemTemplate->Quality > ITEM_QUALITY_RARE)
      return true;
    if (gearStage >= 2 && itemTemplate->ItemLevel > 75)
      return true;
  }
  return false;
}

uint32 CountProgressionEquipment(Player const *bot) {
  if (!bot)
    return 0;

  uint32 equipped = 0;
  for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot) {
    if (slot == EQUIPMENT_SLOT_TABARD || slot == EQUIPMENT_SLOT_BODY)
      continue;
    if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
      ++equipped;
  }
  return equipped;
}

// Seventeen ordinary equipment positions remain after shirt/tabard. Off-hand and a couple of
// jewellery positions can legitimately vary by class, but a progression refit with fewer than
// fourteen pieces is not raid gear. In particular this catches a dead character after
// PlayerbotFactory refused every equip operation but the old implementation still recorded the
// stage as applied.
bool HasIncompleteProgressionGear(Player const *bot) {
  return CountProgressionEquipment(bot) < 14;
}

constexpr std::array<uint32, 14> GUILD_PROGRESSION_PROFESSION_SKILLS = {{
    SKILL_FIRST_AID,      SKILL_BLACKSMITHING, SKILL_LEATHERWORKING,
    SKILL_ALCHEMY,        SKILL_HERBALISM,      SKILL_COOKING,
    SKILL_MINING,         SKILL_TAILORING,      SKILL_ENGINEERING,
    SKILL_ENCHANTING,     SKILL_FISHING,        SKILL_SKINNING,
    SKILL_JEWELCRAFTING,  SKILL_INSCRIPTION,
}};

// Alliance race ids, reused verbatim from
// RandomPlayerbotMgr::PrepareAddclassCache's own isAlliance check rather than
// re-derived, so this module's faction split can never quietly drift from
// mod-playerbots' own.
bool IsAllianceRace(uint8 race) {
  return race == 1 || race == 3 || race == 4 || race == 7 || race == 11;
}

constexpr uint8 CLASS_WARRIOR = 1;
constexpr uint8 CLASS_PALADIN = 2;
constexpr uint8 CLASS_HUNTER = 3;
constexpr uint8 CLASS_ROGUE = 4;
constexpr uint8 CLASS_PRIEST = 5;
// Death Knight (class 6) is deliberately never part of ordinary roster
// composition -- GUILDPROGRESSIONDESIGN.md section 21 makes it a level-80
// progression *unlock*, not a normal early class.
constexpr uint8 CLASS_SHAMAN = 7;
constexpr uint8 CLASS_MAGE = 8;
constexpr uint8 CLASS_WARLOCK = 9;
constexpr uint8 CLASS_DRUID = 11;

// Built-in default 39-member composition -- GUILDPROGRESSIONDESIGN.md
// section 7's own example table, scaled down by one Mage (8 -> 7) so it sums
// to exactly 39 (1 human player + this roster = the canonical 40-player
// raid). Used only when the guild's profileKey/bracket has no rows of its
// own in guild_progression_profile_slot -- a custom profile always wins.
std::vector<GuildProgressionSlotTarget> const &DefaultComposition() {
  static std::vector<GuildProgressionSlotTarget> const composition = {
      {GuildProgressionRole::MainTank, CLASS_WARRIOR, 1},
      {GuildProgressionRole::Tank, CLASS_WARRIOR, 2},
      {GuildProgressionRole::Healer, CLASS_PRIEST, 6},
      {GuildProgressionRole::Healer, CLASS_PALADIN, 3},
      {GuildProgressionRole::Healer, CLASS_DRUID, 2},
      {GuildProgressionRole::RangedDamage, CLASS_MAGE, 7},
      {GuildProgressionRole::RangedDamage, CLASS_WARLOCK, 5},
      {GuildProgressionRole::RangedDamage, CLASS_HUNTER, 5},
      {GuildProgressionRole::MeleeDamage, CLASS_ROGUE, 4},
      {GuildProgressionRole::MeleeDamage, CLASS_WARRIOR, 4},
  };
  return composition;
}

// Best-effort target level when a roster member logs in and their guild
// owner happens to be offline too. Brackets are literally 60/70/80.
uint32 NominalBracketLevel(uint32 bracket) { return bracket; }
} // namespace

GuildProgressionMgr &GuildProgressionMgr::Instance() {
  static GuildProgressionMgr instance;
  return instance;
}

void GuildProgressionMgr::LoadConfig() {
  _config.enable = sConfigMgr->GetOption<bool>("GuildProgression.Enable", true);
  _config.debug = sConfigMgr->GetOption<bool>("GuildProgression.Debug", false);
  _config.defaultBracket =
      sConfigMgr->GetOption<uint32>("GuildProgression.DefaultBracket", 60);
  if (!IsValidGuildProgressionBracket(_config.defaultBracket)) {
    LOG_ERROR("module.wowprogression.guildprogression",
              "[GuildProgression] GuildProgression.DefaultBracket={} is not a "
              "valid bracket (60/70/80); falling back to 60.",
              _config.defaultBracket);
    _config.defaultBracket = 60;
  }
  _config.levelSync =
      sConfigMgr->GetOption<bool>("GuildProgression.LevelSync", true);
  _config.autoLoginOnAdopt =
      sConfigMgr->GetOption<bool>("GuildProgression.AutoLoginOnAdopt", true);
  _config.autoLoginWithOwner =
      sConfigMgr->GetOption<bool>("GuildProgression.AutoLoginWithOwner", true);
  _config.autoLoginPeriodicSweep = sConfigMgr->GetOption<bool>(
      "GuildProgression.AutoLoginPeriodicSweep", true);
  _config.autoLoginSweepIntervalMs = sConfigMgr->GetOption<uint32>(
      "GuildProgression.AutoLoginSweepIntervalMs", 30000);
  if (_config.autoLoginSweepIntervalMs < 5000) {
    LOG_ERROR(
        "module.wowprogression.guildprogression",
        "[GuildProgression] GuildProgression.AutoLoginSweepIntervalMs={} is "
        "too low (walks every online "
        "player and does real login work per owner found); clamping to 5000.",
        _config.autoLoginSweepIntervalMs);
    _config.autoLoginSweepIntervalMs = 5000;
  }
  _autoLoginSweepAccumMs = 0;
  _config.autoActivateIdleRoster = sConfigMgr->GetOption<bool>(
      "GuildProgression.AutoActivateIdleRoster", true);
  _config.autoForceRosterTravel = sConfigMgr->GetOption<bool>(
      "GuildProgression.AutoForceRosterTravel", true);
  _config.rosterTravelIntervalMs = sConfigMgr->GetOption<uint32>(
      "GuildProgression.RosterTravelIntervalMs", 300000);
  if (_config.rosterTravelIntervalMs < 30000) {
    LOG_ERROR("module.wowprogression.guildprogression",
              "[GuildProgression] RosterTravelIntervalMs={} is unreasonably "
              "short (would fight "
              "mod-playerbots' own per-teleport movement/loading work every "
              "sweep); clamping to 30000.",
              _config.rosterTravelIntervalMs);
    _config.rosterTravelIntervalMs = 30000;
  }
  _config.autoGrantAutonomy =
      sConfigMgr->GetOption<bool>("GuildProgression.AutoGrantAutonomy", true);
  _config.autoSyncTalents =
      sConfigMgr->GetOption<bool>("GuildProgression.AutoSyncTalents", true);
  _config.allProfessionsOnFirstLogin = sConfigMgr->GetOption<bool>(
      "GuildProgression.AllProfessionsOnFirstLogin", true);
  _config.portableProfessions =
      sConfigMgr->GetOption<bool>("GuildProgression.PortableProfessions", true);
  _config.accountBoundProfessionLevels = sConfigMgr->GetOption<bool>(
      "GuildProgression.AccountBoundProfessionLevels", true);
  _config.guildEnchanter =
      sConfigMgr->GetOption<bool>("GuildProgression.GuildEnchanter", true);
  _config.levelingMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "WowProgression.QualityOfLife.LevelingMultiplier", 1.33f),
      0.0f, 10.0f);
  _config.allFlightPaths = sConfigMgr->GetOption<bool>(
      "WowProgression.QualityOfLife.AllFlightPaths", true);
  _config.openWorldLootFloors = sConfigMgr->GetOption<bool>(
      "WowProgression.QualityOfLife.OpenWorldLootFloors.Enable", true);
  _config.openWorldUncommonChance = std::clamp(
      sConfigMgr->GetOption<float>(
          "WowProgression.QualityOfLife.OpenWorldLootFloors.Uncommon", 15.0f),
      0.0f, 100.0f);
  _config.openWorldRareChance = std::clamp(
      sConfigMgr->GetOption<float>(
          "WowProgression.QualityOfLife.OpenWorldLootFloors.Rare", 10.0f),
      0.0f, 100.0f);
  _config.openWorldEpicChance = std::clamp(
      sConfigMgr->GetOption<float>(
          "WowProgression.QualityOfLife.OpenWorldLootFloors.Epic", 6.5f),
      0.0f, 100.0f);
  _config.bracketLock = sConfigMgr->GetOption<bool>(
      "WowProgression.BracketLock.Enable", true);
  _config.adminMilestoneSimulation = sConfigMgr->GetOption<bool>(
      "WowProgression.AdminMilestoneSimulation.Enable", false);
  _config.bracketRelativeDifficulty = sConfigMgr->GetOption<bool>(
      "GuildProgression.BracketRelativeDifficulty.Enable", true);
  _config.bracket60HealthMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "GuildProgression.BracketRelativeDifficulty.60.HealthMultiplier",
          1.0f),
      0.25f, 5.0f);
  _config.bracket60DamageMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "GuildProgression.BracketRelativeDifficulty.60.DamageMultiplier",
          1.0f),
      0.25f, 5.0f);
  _config.bracket70HealthMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "GuildProgression.BracketRelativeDifficulty.70.HealthMultiplier",
          1.0f),
      0.25f, 5.0f);
  _config.bracket70DamageMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "GuildProgression.BracketRelativeDifficulty.70.DamageMultiplier",
          1.0f),
      0.25f, 5.0f);
  _config.bracket80HealthMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "GuildProgression.BracketRelativeDifficulty.80.HealthMultiplier",
          1.0f),
      0.25f, 5.0f);
  _config.bracket80DamageMultiplier = std::clamp(
      sConfigMgr->GetOption<float>(
          "GuildProgression.BracketRelativeDifficulty.80.DamageMultiplier",
          1.0f),
      0.25f, 5.0f);

  _config.cyclopsEyeSummonDurationMs = sConfigMgr->GetOption<uint32>(
      "GuildProgression.CyclopsEyeSummonDurationMs", 120000);
  _config.cyclopsEyeReuseCooldownMs = sConfigMgr->GetOption<uint32>(
      "GuildProgression.CyclopsEyeReuseCooldownMs", 60000);
  if (_config.cyclopsEyeReuseCooldownMs < 5000) {
    LOG_ERROR(
        "module.wowprogression.guildprogression",
        "[GuildProgression] GuildProgression.CyclopsEyeReuseCooldownMs={} is "
        "too low (this is only an "
        "anti-spam guard, not a balance dial); clamping to 5000.",
        _config.cyclopsEyeReuseCooldownMs);
    _config.cyclopsEyeReuseCooldownMs = 5000;
  }

  // These are intentional WoW Progression realm rules, applied after the
  // ordinary world configuration has loaded. A configuration reload restores
  // the core's base values first, so multiplying here does not compound.
  sWorld->setRate(RATE_XP_KILL,
                  sWorld->getRate(RATE_XP_KILL) * _config.levelingMultiplier);
  sWorld->setRate(RATE_XP_QUEST,
                  sWorld->getRate(RATE_XP_QUEST) * _config.levelingMultiplier);
  sWorld->setRate(RATE_XP_QUEST_DF,
                  sWorld->getRate(RATE_XP_QUEST_DF) * _config.levelingMultiplier);
  sWorld->setRate(RATE_XP_EXPLORE,
                  sWorld->getRate(RATE_XP_EXPLORE) * _config.levelingMultiplier);
  if (_config.allFlightPaths)
    sWorld->setBoolConfig(CONFIG_ALL_TAXI_PATHS, true);

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] config loaded: enabled={}, debug={}, "
           "defaultBracket={}, levelSync={}, autoLoginOnAdopt={}, "
           "autoLoginWithOwner={}, autoLoginPeriodicSweep={}, "
           "autoLoginSweepIntervalMs={}, autoActivateIdleRoster={}, "
           "autoForceRosterTravel={}, rosterTravelIntervalMs={}, "
           "autoGrantAutonomy={}, autoSyncTalents={}, "
           "allProfessionsOnFirstLogin={}, portableProfessions={}, "
           "cyclopsEyeSummonDurationMs={}, cyclopsEyeReuseCooldownMs={}, "
           "bracketDifficulty={} 60={}/{} 70={}/{} 80={}/{} "
           "levelingMultiplier={} allFlightPaths={} bracketLock={} "
           "openWorldLootFloors={} chances={}/{}/{} adminSimulation={}",
           _config.enable, _config.debug, _config.defaultBracket,
           _config.levelSync, _config.autoLoginOnAdopt,
           _config.autoLoginWithOwner, _config.autoLoginPeriodicSweep,
           _config.autoLoginSweepIntervalMs, _config.autoActivateIdleRoster,
           _config.autoForceRosterTravel, _config.rosterTravelIntervalMs,
           _config.autoGrantAutonomy, _config.autoSyncTalents,
           _config.allProfessionsOnFirstLogin, _config.portableProfessions,
           _config.cyclopsEyeSummonDurationMs,
           _config.cyclopsEyeReuseCooldownMs,
           _config.bracketRelativeDifficulty,
           _config.bracket60HealthMultiplier,
           _config.bracket60DamageMultiplier,
           _config.bracket70HealthMultiplier,
           _config.bracket70DamageMultiplier,
           _config.bracket80HealthMultiplier,
           _config.bracket80DamageMultiplier, _config.levelingMultiplier,
           _config.allFlightPaths, _config.bracketLock,
           _config.openWorldLootFloors, _config.openWorldUncommonChance,
           _config.openWorldRareChance, _config.openWorldEpicChance,
           _config.adminMilestoneSimulation);
}

uint32 GuildProgressionMgr::GetRaidBracketForMap(uint32 mapId) const {
  // Onyxia and Naxxramas are deliberately assigned to the level-60 progression
  // catalog. Their exact 3.3.5a-to-classic data conversion is a separate,
  // versioned content pack; this mapping establishes gating and tuning
  // ownership without pretending the stock Wrath encounters are already an
  // exact classic restoration.
  if (ContainsMap(BRACKET_80_RAIDS, mapId))
    return 80;
  if (ContainsMap(BRACKET_70_RAIDS, mapId))
    return 70;
  if (ContainsMap(BRACKET_60_RAIDS, mapId))
    return 60;
  return 0;
}

float GuildProgressionMgr::GetRaidHealthMultiplier(uint32 mapId) const {
  if (!_config.bracketRelativeDifficulty)
    return 1.0f;
  switch (GetRaidBracketForMap(mapId)) {
  case 60:
    return _config.bracket60HealthMultiplier;
  case 70:
    return _config.bracket70HealthMultiplier;
  case 80:
    return _config.bracket80HealthMultiplier;
  default:
    return 1.0f;
  }
}

float GuildProgressionMgr::GetRaidDamageMultiplier(uint32 mapId) const {
  if (!_config.bracketRelativeDifficulty)
    return 1.0f;
  switch (GetRaidBracketForMap(mapId)) {
  case 60:
    return _config.bracket60DamageMultiplier;
  case 70:
    return _config.bracket70DamageMultiplier;
  case 80:
    return _config.bracket80DamageMultiplier;
  default:
    return 1.0f;
  }
}

float GuildProgressionMgr::GetOpenWorldLootChance(
    Player const *player, uint32 itemEntry, float originalChance) const {
  if (!_config.enable || !_config.openWorldLootFloors || !player ||
      !player->GetMap() || player->GetMap()->IsDungeon())
    return originalChance;

  ItemTemplate const *item = sObjectMgr->GetItemTemplate(itemEntry);
  if (!item)
    return originalChance;

  float floor = 0.0f;
  switch (item->Quality) {
  case ITEM_QUALITY_UNCOMMON:
    floor = _config.openWorldUncommonChance;
    break;
  case ITEM_QUALITY_RARE:
    floor = _config.openWorldRareChance;
    break;
  case ITEM_QUALITY_EPIC:
    floor = _config.openWorldEpicChance;
    break;
  default:
    return originalChance;
  }

  return std::max(originalChance, floor);
}

uint32 GuildProgressionMgr::GetProgressionBracket(Player const *player) const {
  if (!player)
    return 0;

  uint32 guid = player->GetGUID().GetCounter();
  auto ownerIt = _guildIdByOwner.find(guid);
  if (ownerIt != _guildIdByOwner.end()) {
    auto guildIt = _guilds.find(ownerIt->second);
    return guildIt == _guilds.end() ? 0 : guildIt->second.bracket;
  }

  auto memberIt = _guildIdByMemberGuid.find(guid);
  if (memberIt == _guildIdByMemberGuid.end())
    return 0;
  auto guildIt = _guilds.find(memberIt->second);
  return guildIt == _guilds.end() ? 0 : guildIt->second.bracket;
}

void GuildProgressionMgr::OnPlayerGiveXP(Player *player,
                                         uint32 &amount) const {
  if (!_config.enable || !_config.bracketLock || !player || !amount)
    return;

  uint32 bracket = GetProgressionBracket(player);
  if (bracket && player->GetLevel() >= bracket)
    amount = 0;
}

bool GuildProgressionMgr::CanPlayerGiveLevel(Player *player,
                                             uint8 newLevel) const {
  if (!_config.enable || !_config.bracketLock || !player)
    return true;
  uint32 bracket = GetProgressionBracket(player);
  return !bracket || newLevel <= bracket;
}

bool GuildProgressionMgr::CanPlayerEnterMap(Player *player,
                                            MapEntry const *entry) const {
  if (!_config.enable || !_config.bracketLock || !player || !entry)
    return true;
  uint32 playerBracket = GetProgressionBracket(player);
  uint32 mapBracket = GetRaidBracketForMap(entry->MapID);
  return !playerBracket || !mapBracket || mapBracket <= playerBracket;
}

void GuildProgressionMgr::ApplyPortableProfessionRequirements() const {
  if (!_config.portableProfessions)
    return;

  uint32 changed = 0;
  uint32 toolRequirements = 0;
  uint32 stationRequirements = 0;
  for (uint32 spellId = 0; spellId < sSpellMgr->GetSpellInfoStoreSize();
       ++spellId) {
    SpellInfo const *spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
      continue;

    bool professionSpell = false;
    SkillLineAbilityMapBounds bounds =
        sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
    for (auto itr = bounds.first; itr != bounds.second; ++itr) {
      if (IsGuildProgressionProfessionSkill(itr->second->SkillLine)) {
        professionSpell = true;
        break;
      }
    }

    bool hasToolRequirement =
        spellInfo->Totem[0] || spellInfo->Totem[1] ||
        spellInfo->TotemCategory[0] || spellInfo->TotemCategory[1];
    bool hasStationRequirement = spellInfo->RequiresSpellFocus != 0;
    if (!professionSpell ||
        (!hasToolRequirement && !hasStationRequirement)) {
      continue;
    }

    // SpellMgr owns mutable SpellInfo objects; its public lookup is const so
    // ordinary gameplay callers cannot alter shared spell data. Startup is the
    // one safe point for this server-wide ruleset adjustment, before players
    // can cast anything and without a first-cast data race.
    SpellInfo *mutableSpellInfo = const_cast<SpellInfo *>(spellInfo);
    if (hasToolRequirement) {
      // Totem fields are non-consumed carried tools in Spell.dbc. Replace all
      // such profession-only checks with the one exact custom item; do not use
      // a broad inventory override that could affect quests, keys, or combat.
      mutableSpellInfo->Totem[0] = CYCLOPS_TOOL_ITEM;
      mutableSpellInfo->Totem[1] = 0;
      mutableSpellInfo->TotemCategory.fill(0);
      ++toolRequirements;
    }
    if (hasStationRequirement) {
      // This spell is known to be attached to a profession skill line, so its
      // focus is a profession station rather than an unrelated quest/object.
      mutableSpellInfo->RequiresSpellFocus = 0;
      ++stationRequirements;
    }
    ++changed;
  }

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] portable-professions enabled; rewrote {} "
           "profession spells ({} Cyclops Tool requirements, {} station "
           "requirements removed).",
           changed, toolRequirements, stationRequirements);
}

void GuildProgressionMgr::Load() {
  _guilds.clear();
  _guildIdByOwner.clear();
  _guildIdByRealGuild.clear();
  _membersByGuild.clear();
  _guildIdByMemberGuid.clear();
  _milestonesByBracket.clear();
  _bossKillCreditsByGuild.clear();
  _dungeonClearCreditsByGuild.clear();
  _raidClearInstancesByGuild.clear();
  _raidClearCountsByGuild.clear();
  _rewardClaimsByGuild.clear();
  _preparedGroupsByOwner.clear();
  _nextGuildId = 1;
  _nextRaidSessionId = 1;
  _groupPreparationAccumMs = 0;

  if (!_config.enable) {
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] module disabled; skipping load.");
    _loaded = true;
    return;
  }

  ApplyPortableProfessionRequirements();

  QueryResult guildResult = CharacterDatabase.Query(
      "SELECT id, ownerGuid, guildId, name, faction, bracket, stage, "
      "profileKey, state, createdAt, updatedAt "
      "FROM guild_progression_guild");

  uint32 guildCount = 0;
  if (guildResult) {
    do {
      Field *fields = guildResult->Fetch();

      GuildProgressionGuild guild;
      guild.id = fields[0].Get<uint32>();
      guild.ownerGuidLow = fields[1].Get<uint32>();
      guild.realGuildId = fields[2].Get<uint32>();
      guild.name = fields[3].Get<std::string>();
      guild.faction = fields[4].Get<uint8>();
      guild.bracket = fields[5].Get<uint32>();
      guild.stage = fields[6].Get<uint32>();
      guild.profileKey = fields[7].Get<std::string>();
      guild.state =
          static_cast<GuildProgressionGuildState>(fields[8].Get<uint8>());
      guild.createdAt = fields[9].Get<uint32>();
      guild.updatedAt = fields[10].Get<uint32>();

      _guildIdByOwner[guild.ownerGuidLow] = guild.id;
      _guildIdByRealGuild[guild.realGuildId] = guild.id;
      if (guild.id >= _nextGuildId)
        _nextGuildId = guild.id + 1;

      LOG_INFO("module.wowprogression.guildprogression",
               "[GuildProgression] guild-loaded id={} name={} ownerGuid={} "
               "guildId={} bracket={} stage={}",
               guild.id, guild.name, guild.ownerGuidLow, guild.realGuildId,
               guild.bracket, guild.stage);

      _guilds.emplace(guild.id, std::move(guild));
      ++guildCount;
    } while (guildResult->NextRow());
  }

  QueryResult memberResult = CharacterDatabase.Query(
      "SELECT id, managedGuildId, characterGuid, name, race, class, role, "
      "rosterState, bracket, gearStage, joinedAt, notes "
      "FROM guild_progression_member");

  uint32 memberCount = 0;
  if (memberResult) {
    do {
      Field *fields = memberResult->Fetch();

      GuildProgressionMember member;
      member.id = fields[0].Get<uint32>();
      member.managedGuildId = fields[1].Get<uint32>();
      member.characterGuidLow = fields[2].Get<uint32>();
      member.name = fields[3].Get<std::string>();
      member.race = fields[4].Get<uint8>();
      member.playerClass = fields[5].Get<uint8>();
      std::string roleStr = fields[6].Get<std::string>();
      if (!GuildProgressionRoleFromString(roleStr, member.role)) {
        LOG_ERROR("module.wowprogression.guildprogression",
                  "[GuildProgression] member id={} has unrecognized role '{}'; "
                  "defaulting to MeleeDamage.",
                  member.id, roleStr);
        member.role = GuildProgressionRole::MeleeDamage;
      }
      member.rosterState =
          static_cast<GuildProgressionRosterState>(fields[7].Get<uint8>());
      member.bracket = fields[8].Get<uint32>();
      member.gearStage = fields[9].Get<uint32>();
      member.joinedAt = fields[10].Get<uint32>();
      member.notes = fields[11].Get<std::string>();

      _guildIdByMemberGuid[member.characterGuidLow] = member.managedGuildId;
      _membersByGuild[member.managedGuildId].push_back(std::move(member));
      ++memberCount;
    } while (memberResult->NextRow());
  }

  // Progression Spine milestone catalog (PROGRESSIONSPINEDESIGN.md sections
  // 2/3, added 2026-08-30) -- pure reference data, loaded once and never
  // rewritten by this manager; a stage's ordering/requirement is edited in the
  // DB, not here.
  QueryResult milestoneResult = CharacterDatabase.Query(
      "SELECT id, bracket, orderIndex, `key`, label, requirementType, "
      "requirementValue, requirementCount, advisoryOnly "
      "FROM guild_progression_milestone ORDER BY bracket ASC, orderIndex ASC, "
      "id ASC");

  uint32 milestoneCount = 0;
  if (milestoneResult) {
    do {
      Field *fields = milestoneResult->Fetch();

      GuildProgressionMilestone milestone;
      milestone.id = fields[0].Get<uint32>();
      milestone.bracket = fields[1].Get<uint32>();
      milestone.orderIndex = fields[2].Get<uint32>();
      milestone.key = fields[3].Get<std::string>();
      milestone.label = fields[4].Get<std::string>();
      std::string requirementTypeStr = fields[5].Get<std::string>();
      if (!GuildProgressionMilestoneRequirementTypeFromString(
              requirementTypeStr, milestone.requirementType)) {
        LOG_ERROR("module.wowprogression.guildprogression",
                  "[GuildProgression] milestone id={} key={} has unrecognized "
                  "requirementType '{}'; defaulting to LEVEL.",
                  milestone.id, milestone.key, requirementTypeStr);
        milestone.requirementType =
            GuildProgressionMilestoneRequirementType::Level;
      }
      milestone.requirementValue = fields[6].Get<std::string>();
      milestone.requirementCount = fields[7].Get<uint32>();
      milestone.advisoryOnly = fields[8].Get<uint8>() != 0;

      _milestonesByBracket[milestone.bracket].push_back(std::move(milestone));
      ++milestoneCount;
    } while (milestoneResult->NextRow());
  }

  // In-memory mirror of credited (progressionCredit=1) boss kills, for
  // HasBossKillCredit's O(log n) lookups. guild_progression_boss_kill itself
  // has existed since the Phase 1 schema but had no reader until this pass.
  QueryResult bossKillResult = CharacterDatabase.Query(
      "SELECT managedGuildId, bossKey FROM guild_progression_boss_kill WHERE "
      "progressionCredit = 1");

  uint32 bossKillCreditCount = 0;
  if (bossKillResult) {
    do {
      Field *fields = bossKillResult->Fetch();
      uint32 managedGuildId = fields[0].Get<uint32>();
      std::string bossKey = fields[1].Get<std::string>();
      _bossKillCreditsByGuild[managedGuildId].insert(std::move(bossKey));
      ++bossKillCreditCount;
    } while (bossKillResult->NextRow());
  }

  QueryResult dungeonClearResult = CharacterDatabase.Query(
      "SELECT managedGuildId, dungeonKey FROM guild_progression_dungeon_clear");

  uint32 dungeonClearCreditCount = 0;
  if (dungeonClearResult) {
    do {
      Field *fields = dungeonClearResult->Fetch();
      _dungeonClearCreditsByGuild[fields[0].Get<uint32>()].insert(
          fields[1].Get<std::string>());
      ++dungeonClearCreditCount;
    } while (dungeonClearResult->NextRow());
  }

  QueryResult raidClearResult = CharacterDatabase.Query(
      "SELECT managedGuildId, raidKey, instanceId FROM "
      "guild_progression_raid_clear");

  uint32 raidClearCreditCount = 0;
  if (raidClearResult) {
    do {
      Field *fields = raidClearResult->Fetch();
      uint32 managedGuildId = fields[0].Get<uint32>();
      std::string raidKey = fields[1].Get<std::string>();
      uint32 instanceId = fields[2].Get<uint32>();
      _raidClearInstancesByGuild[managedGuildId].insert(
          raidKey + "#" + std::to_string(instanceId));
      ++_raidClearCountsByGuild[managedGuildId][raidKey];
      ++raidClearCreditCount;
    } while (raidClearResult->NextRow());
  }

  QueryResult rewardClaimResult = CharacterDatabase.Query(
      "SELECT managedGuildId, rewardKey FROM guild_progression_reward_claim");

  uint32 rewardClaimCount = 0;
  if (rewardClaimResult) {
    do {
      Field *fields = rewardClaimResult->Fetch();
      _rewardClaimsByGuild[fields[0].Get<uint32>()].insert(
          fields[1].Get<std::string>());
      ++rewardClaimCount;
    } while (rewardClaimResult->NextRow());
  }

  // Re-evaluate after both clear totals and durable claims are loaded. This
  // catches rewards earned before a restart (including the one legacy
  // first-clear record imported by the migration) without duplicating any
  // reward already delivered.
  for (auto const &guildPair : _guilds) {
    for (auto const &raidPair : _raidClearCountsByGuild[guildPair.first])
      EvaluateRaidRewards(guildPair.second, raidPair.first, raidPair.second);
  }

  if (QueryResult sessionResult = CharacterDatabase.Query(
          "SELECT COALESCE(MAX(id), 0) FROM guild_progression_raid_session")) {
    _nextRaidSessionId = sessionResult->Fetch()[0].Get<uint32>() + 1;
  }

  _loaded = true;
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] load-complete guilds={} members={} "
           "milestones={} bossKillCredits={} dungeonClearCredits={} "
           "raidClears={} rewardClaims={}",
           guildCount, memberCount, milestoneCount, bossKillCreditCount,
           dungeonClearCreditCount, raidClearCreditCount, rewardClaimCount);
}

std::string
GuildProgressionMgr::BuildFoundedGuildName(std::string const &ownerName,
                                           int attempt) {
  // Player names are already capped at 12 characters by the client, but clamp
  // defensively anyway: base(<=12) + "'s Guild"(8) + " N"(<=2) never exceeds
  // the 24-character guild name limit (client-enforced, and matches this
  // module's own guild_progression_guild.name VARCHAR(24) column).
  std::string base =
      ownerName.size() > 12 ? ownerName.substr(0, 12) : ownerName;
  std::string name = base + "'s Guild";
  if (attempt > 0)
    name += " " + std::to_string(attempt + 1);
  return name;
}

bool GuildProgressionMgr::FoundOrBindGuild(Player *owner, uint32 bracket,
                                           std::string const &profileKey,
                                           std::string *error,
                                           std::string const &customName) {
  if (!_config.enable) {
    if (error)
      *error = "GuildProgression.Enable is disabled in config.";
    return false;
  }
  if (!owner || !owner->GetSession()) {
    if (error)
      *error = "No valid player session.";
    return false;
  }
  if (!IsValidGuildProgressionBracket(bracket)) {
    if (error)
      *error = "Bracket must be 60, 70, or 80.";
    return false;
  }

  uint32 ownerGuidLow = owner->GetGUID().GetCounter();
  if (_guildIdByOwner.find(ownerGuidLow) != _guildIdByOwner.end()) {
    if (error)
      *error =
          "You already own a managed progression guild. Use .guildprog status.";
    return false;
  }

  uint32 realGuildId = owner->GetGuildId();
  Guild *realGuild = nullptr;

  if (realGuildId != 0) {
    // Owner already leads (or is a member of) a real guild: bind that one
    // as-is. Never silently rename or replace an existing guild.
    realGuild = sGuildMgr->GetGuildById(realGuildId);
    if (!realGuild) {
      if (error)
        *error = "Could not resolve your guild. Try again after relogging.";
      return false;
    }
    if (realGuild->GetLeaderGUID() != owner->GetGUID()) {
      if (error)
        *error = "Only the guild leader can found or bind a managed "
                 "progression guild. Ask your guild leader to do this, or "
                 "leave the guild to found your own.";
      return false;
    }
    if (_guildIdByRealGuild.find(realGuildId) != _guildIdByRealGuild.end()) {
      if (error)
        *error = "This guild is already bound to a managed progression guild.";
      return false;
    }
  } else {
    // No real guild at all: found one on the spot, the same way mod-playerbots
    // founds its own random bot guilds (Guild::Create + GuildMgr::AddGuild) --
    // no charter, no petition, no trip back to a guild trainer required.
    Guild *newGuild = nullptr;

    if (!customName.empty()) {
      // Player chose their own name. Guild names are capped at 24 characters
      // client-side (the same limit guild_progression_guild.name's VARCHAR(24)
      // column already assumes), so reject early with a clear reason instead of
      // letting Guild::Create() fail silently on a name that was never going to
      // work.
      if (customName.size() > 24) {
        if (error)
          *error = "Guild name must be 24 characters or fewer.";
        return false;
      }
      if (sGuildMgr->GetGuildByName(customName)) {
        if (error)
          *error = "That guild name is already taken. Try a different one.";
        return false;
      }

      Guild *guild = new Guild();
      if (!guild->Create(owner, customName)) {
        LOG_ERROR("module.wowprogression.guildprogression",
                  "[GuildProgression] Guild::Create failed for custom name "
                  "'{}' (owner={})",
                  customName, owner->GetName());
        delete guild;
        if (error)
          *error = "That name was rejected by the server (invalid characters "
                   "or a reserved word). Try a different one.";
        return false;
      }
      sGuildMgr->AddGuild(guild);
      newGuild = guild;
    } else {
      static constexpr int MAX_NAME_ATTEMPTS = 5;
      for (int attempt = 0; attempt < MAX_NAME_ATTEMPTS && !newGuild;
           ++attempt) {
        std::string tryName = BuildFoundedGuildName(owner->GetName(), attempt);
        if (sGuildMgr->GetGuildByName(tryName))
          continue; // name taken; try the next numbered suffix

        Guild *guild = new Guild();
        if (!guild->Create(owner, tryName)) {
          LOG_ERROR("module.wowprogression.guildprogression",
                    "[GuildProgression] Guild::Create failed for candidate "
                    "name '{}' (owner={})",
                    tryName, owner->GetName());
          delete guild;
          continue;
        }
        sGuildMgr->AddGuild(guild);
        newGuild = guild;
      }

      if (!newGuild) {
        if (error)
          *error = "Could not found a new guild automatically (name "
                   "conflicts). Try .guildprog create <bracket> <profileKey> "
                   "<YourGuildName> with your own name instead.";
        return false;
      }
    }

    realGuild = newGuild;
    realGuildId = newGuild->GetId();

    LOG_INFO(
        "module.wowprogression.guildprogression",
        "[GuildProgression] auto-founded real guild id={} name={} for owner={}",
        realGuildId, realGuild->GetName(), owner->GetName());
  }

  return BindManagedGuild(owner, realGuildId, realGuild->GetName(),
                          static_cast<uint8>(owner->GetTeamId()), bracket,
                          profileKey, error);
}

bool GuildProgressionMgr::BindManagedGuild(Player *owner, uint32 realGuildId,
                                           std::string const &guildName,
                                           uint8 faction, uint32 bracket,
                                           std::string const &profileKey,
                                           std::string *error) {
  GuildProgressionGuild guild;
  guild.id = _nextGuildId;
  guild.ownerGuidLow = owner->GetGUID().GetCounter();
  guild.realGuildId = realGuildId;
  guild.name = guildName;
  guild.faction = faction;
  guild.bracket = bracket;
  guild.stage = 0;
  guild.profileKey = profileKey.empty() ? "default" : profileKey;
  guild.state = GuildProgressionGuildState::Active;
  guild.createdAt = static_cast<uint32>(GameTime::GetGameTime().count());
  guild.updatedAt = guild.createdAt;

  std::string escapedName = guild.name;
  CharacterDatabase.EscapeString(escapedName);
  std::string escapedProfileKey = guild.profileKey;
  CharacterDatabase.EscapeString(escapedProfileKey);

  CharacterDatabase.DirectExecute(
      "INSERT INTO guild_progression_guild (id, ownerGuid, guildId, name, "
      "faction, bracket, stage, profileKey, state, createdAt, updatedAt) "
      "VALUES ({}, {}, {}, '{}', {}, {}, {}, '{}', {}, {}, {})",
      guild.id, guild.ownerGuidLow, guild.realGuildId, escapedName,
      guild.faction, guild.bracket, guild.stage, escapedProfileKey,
      static_cast<uint8>(guild.state), guild.createdAt, guild.updatedAt);

  ++_nextGuildId;
  _guildIdByOwner[guild.ownerGuidLow] = guild.id;
  _guildIdByRealGuild[guild.realGuildId] = guild.id;

  if (error)
    error->clear();

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] guild-bound id={} name={} owner={} ownerGuid={} "
           "guildId={} bracket={} profileKey={}",
           guild.id, guild.name, owner->GetName(), guild.ownerGuidLow,
           guild.realGuildId, guild.bracket, guild.profileKey);

  _guilds.emplace(guild.id, std::move(guild));
  return true;
}

GuildProgressionGuild const *
GuildProgressionMgr::GetGuildByOwner(uint32 ownerGuidLow) const {
  auto it = _guildIdByOwner.find(ownerGuidLow);
  if (it == _guildIdByOwner.end())
    return nullptr;
  return GetGuildById(it->second);
}

GuildProgressionGuild const *
GuildProgressionMgr::GetGuildById(uint32 guildId) const {
  auto it = _guilds.find(guildId);
  return it == _guilds.end() ? nullptr : &it->second;
}

std::vector<GuildProgressionMember> const &
GuildProgressionMgr::GetMembers(uint32 managedGuildId) const {
  static std::vector<GuildProgressionMember> const empty;
  auto it = _membersByGuild.find(managedGuildId);
  return it == _membersByGuild.end() ? empty : it->second;
}

void GuildProgressionMgr::PrintStatus(Player *player) const {
  if (!player)
    return;
  ChatHandler handler(player->GetSession());

  handler.PSendSysMessage("|cffd4af37[Guild Progression]|r module={} loaded={}",
                          _config.enable ? "enabled" : "disabled",
                          _loaded ? "yes" : "no");

  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild) {
    handler.SendSysMessage("No managed progression guild bound to you. Use "
                           ".guildprog create <bracket>, or speak to a Guild "
                           "Progression Envoy, to found or bind one.");
    return;
  }

  std::vector<GuildProgressionMember> const &members = GetMembers(guild->id);
  handler.PSendSysMessage(
      "Managed guild: {} (id {}) | bracket={} stage={} profile={} state={}",
      guild->name, guild->id, guild->bracket, guild->stage, guild->profileKey,
      guild->state == GuildProgressionGuildState::Active ? "active"
                                                         : "disbanded");
  handler.PSendSysMessage("Roster: {} bound member(s).", members.size());
}

void GuildProgressionMgr::Tell(Player *player,
                               std::string const &message) const {
  if (!player || !player->GetSession())
    return;
  ChatHandler handler(player->GetSession());
  handler.PSendSysMessage("|cffd4af37[Guild Progression]|r {}", message);
}

// ---------------------------------------------------------------------------
// Progression Spine (PROGRESSIONSPINEDESIGN.md sections 2/3/12, added
// 2026-08-30).
// ---------------------------------------------------------------------------

std::vector<GuildProgressionMilestone> const &
GuildProgressionMgr::GetMilestones(uint32 bracket) const {
  static std::vector<GuildProgressionMilestone> const empty;
  auto it = _milestonesByBracket.find(bracket);
  return it == _milestonesByBracket.end() ? empty : it->second;
}

bool GuildProgressionMgr::RecordBossKill(uint32 managedGuildId, uint32 bracket,
                                         uint32 mapId, uint32 bossEntry,
                                         std::string const &bossKey,
                                         uint32 raidSessionId,
                                         bool progressionCredit) {
  if (progressionCredit && GuildHeadquarters::IsCustomRun(managedGuildId))
    return false;

  if (_guilds.find(managedGuildId) == _guilds.end())
    return false;

  if (progressionCredit && HasBossKillCredit(managedGuildId, bossKey))
    return true;

  std::string escapedBossKey = bossKey;
  CharacterDatabase.EscapeString(escapedBossKey);

  CharacterDatabase.Execute(
      "INSERT INTO guild_progression_boss_kill (managedGuildId, bracket, "
      "mapId, bossEntry, bossKey, raidSessionId, killedAt, progressionCredit) "
      "VALUES ({}, {}, {}, {}, '{}', {}, {}, {})",
      managedGuildId, bracket, mapId, bossEntry, escapedBossKey, raidSessionId,
      static_cast<uint32>(GameTime::GetGameTime().count()),
      progressionCredit ? 1 : 0);

  if (progressionCredit)
    _bossKillCreditsByGuild[managedGuildId].insert(bossKey);

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] boss-kill-recorded guild={} bracket={} mapId={} "
           "bossEntry={} bossKey={} credit={}",
           managedGuildId, bracket, mapId, bossEntry, bossKey,
           progressionCredit ? "yes" : "no");
  return true;
}

bool GuildProgressionMgr::HasBossKillCredit(uint32 managedGuildId,
                                            std::string const &bossKey) const {
  auto it = _bossKillCreditsByGuild.find(managedGuildId);
  if (it == _bossKillCreditsByGuild.end())
    return false;
  return it->second.find(bossKey) != it->second.end();
}

uint32 GuildProgressionMgr::GetRaidClearCount(
    uint32 managedGuildId, std::string const &raidKey) const {
  auto guildIt = _raidClearCountsByGuild.find(managedGuildId);
  if (guildIt == _raidClearCountsByGuild.end())
    return 0;
  auto raidIt = guildIt->second.find(raidKey);
  return raidIt == guildIt->second.end() ? 0 : raidIt->second;
}

std::vector<GuildProgressionStatusSnapshot>
GuildProgressionMgr::GetStatusSnapshots() const {
  std::vector<GuildProgressionStatusSnapshot> snapshots;
  if (!_loaded || !_config.enable)
    return snapshots;

  snapshots.reserve(_guilds.size());
  for (auto const &[managedGuildId, guild] : _guilds) {
    if (guild.state != GuildProgressionGuildState::Active)
      continue;

    uint32 ownerLevel = guild.bracket;
    Player *owner = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, guild.ownerGuidLow));
    if (owner)
      ownerLevel = owner->GetLevel();
    else if (QueryResult result = CharacterDatabase.Query(
                 "SELECT level FROM characters WHERE guid = {}", guild.ownerGuidLow))
      ownerLevel = result->Fetch()[0].Get<uint32>();

    uint32 rosterTotal = 0, rosterActive = 0, rosterBench = 0,
           rosterVeteran = 0, rosterOnline = 0, rosterAlive = 0,
           rosterGrouped = 0;
    auto membersIt = _membersByGuild.find(managedGuildId);
    if (membersIt != _membersByGuild.end()) {
      rosterTotal = static_cast<uint32>(membersIt->second.size());
      for (GuildProgressionMember const &member : membersIt->second) {
        switch (member.rosterState) {
        case GuildProgressionRosterState::Active: ++rosterActive; break;
        case GuildProgressionRosterState::Bench: ++rosterBench; break;
        case GuildProgressionRosterState::Veteran: ++rosterVeteran; break;
        }
        Player *bot = ObjectAccessor::FindConnectedPlayer(
            ObjectGuid(HighGuid::Player, member.characterGuidLow));
        if (!bot)
          continue;
        ++rosterOnline;
        if (bot->IsAlive())
          ++rosterAlive;
        if (bot->GetGroup())
          ++rosterGrouped;
      }
    }

    auto milestoneComplete = [&](GuildProgressionMilestone const &milestone) {
      switch (milestone.requirementType) {
      case GuildProgressionMilestoneRequirementType::Level:
        try {
          return ownerLevel >= static_cast<uint32>(
                                   std::stoul(milestone.requirementValue));
        } catch (std::exception const &) {
          return false;
        }
      case GuildProgressionMilestoneRequirementType::RaidClear:
        return HasBossKillCredit(managedGuildId, milestone.requirementValue);
      case GuildProgressionMilestoneRequirementType::DungeonCount: {
        auto it = _dungeonClearCreditsByGuild.find(managedGuildId);
        uint32 count = it == _dungeonClearCreditsByGuild.end()
                           ? 0
                           : static_cast<uint32>(it->second.size());
        return count >= milestone.requirementCount;
      }
      case GuildProgressionMilestoneRequirementType::EliteKillCount:
      case GuildProgressionMilestoneRequirementType::Item:
        return false;
      }
      return false;
    };

    std::string nextObjective = "Bracket complete";
    GuildProgressionMilestone const *nextMilestone = nullptr;
    for (GuildProgressionMilestone const &milestone : GetMilestones(guild.bracket)) {
      if (!milestone.advisoryOnly && !milestoneComplete(milestone)) {
        nextMilestone = &milestone;
        nextObjective = milestone.label;
        break;
      }
    }

    std::string nextUnlock = "Final progression bracket active";
    if (uint32 nextBracket = NextGuildProgressionBracket(guild.bracket)) {
      std::string finalRaid = FinalRaidForGuildProgressionBracket(guild.bracket)
                                  ? FinalRaidForGuildProgressionBracket(guild.bracket)
                                  : "final raid";
      for (GuildProgressionMilestone const &milestone : GetMilestones(guild.bracket)) {
        if (milestone.key == finalRaid || milestone.requirementValue == finalRaid) {
          finalRaid = milestone.label;
          break;
        }
      }
      nextUnlock = finalRaid + " unlocks bracket " + std::to_string(nextBracket);
    }

    std::string currentRaidKey;
    std::string currentRaidName;
    if (nextMilestone &&
        nextMilestone->requirementType ==
            GuildProgressionMilestoneRequirementType::RaidClear) {
      currentRaidKey = nextMilestone->requirementValue;
      currentRaidName = nextMilestone->label;
    }
    if (currentRaidName.empty()) {
      auto knownRaid = std::find_if(
          RAID_COMPLETIONS.begin(), RAID_COMPLETIONS.end(),
          [&](RaidCompletionCredit const &candidate) {
            return currentRaidKey == candidate.key;
          });
      if (knownRaid != RAID_COMPLETIONS.end())
        currentRaidName = knownRaid->name;
    }

    uint32 clearCount = currentRaidKey.empty()
                            ? 0
                            : GetRaidClearCount(managedGuildId, currentRaidKey);
    uint32 requiredClears =
        GetRequiredRaidClears(managedGuildId, currentRaidKey);

    uint32 gearStage = GetEarnedGearStage(managedGuildId, guild.bracket);
    std::string gearTier = gearStage == 0 ? "Baseline"
                           : gearStage == 1 ? "Pre-raid"
                           : guild.bracket == 60 && gearStage == 2
                               ? "Molten Core raid gear"
                               : "Raid gear stage " + std::to_string(gearStage);

    GuildProgressionStatusSnapshot snapshot;
    snapshot.managedGuildId = managedGuildId;
    snapshot.ownerGuidLow = guild.ownerGuidLow;
    snapshot.realGuildId = guild.realGuildId;
    snapshot.guildName = guild.name;
    snapshot.bracket = guild.bracket;
    snapshot.plannedRaidKey = currentRaidKey;
    snapshot.plannedRaidName = currentRaidName;
    snapshot.clearCount = clearCount;
    snapshot.requiredClears = requiredClears;
    snapshot.nextObjective = nextObjective;
    snapshot.nextUnlock = nextUnlock;
    snapshot.guildGearStage = gearStage;
    snapshot.guildGearTier = gearTier;
    snapshot.rosterTotal = rosterTotal;
    snapshot.rosterActive = rosterActive;
    snapshot.rosterBench = rosterBench;
    snapshot.rosterVeteran = rosterVeteran;
    snapshot.rosterOnline = rosterOnline;
    snapshot.rosterAlive = rosterAlive;
    snapshot.rosterGrouped = rosterGrouped;
    snapshots.push_back(std::move(snapshot));
  }
  return snapshots;
}

uint32 GuildProgressionMgr::GetRequiredRaidClears(
    uint32 managedGuildId, std::string const &raidKey) const {
  GuildProgressionGuild const *guild = GetGuildById(managedGuildId);
  if (!guild || raidKey.empty())
    return 0;
  for (GuildProgressionMilestone const &milestone :
       GetMilestones(guild->bracket)) {
    if (milestone.requirementType ==
            GuildProgressionMilestoneRequirementType::RaidClear &&
        milestone.requirementValue == raidKey)
      return std::max(1u, milestone.requirementCount);
  }
  return 0;
}

bool GuildProgressionMgr::GrantRewardItem(
    uint32 managedGuildId, uint32 recipientGuidLow, uint32 itemEntry,
    std::string const &rewardKey, std::string const &subject,
    std::string const &body) {
  if (!recipientGuidLow || !itemEntry ||
      _rewardClaimsByGuild[managedGuildId].count(rewardKey))
    return false;

  Player *recipient = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, recipientGuidLow));
  bool deliveredToInventory = recipient && recipient->AddItem(itemEntry, 1);

  std::string escapedRewardKey = rewardKey;
  CharacterDatabase.EscapeString(escapedRewardKey);

  if (!deliveredToInventory) {
    Item *item = Item::CreateItem(itemEntry, 1, recipient);
    if (!item) {
      LOG_ERROR("module.wowprogression.guildprogression",
                "[GuildProgression] reward-create-failed guild={} "
                "recipient={} item={} reward={}",
                managedGuildId, recipientGuidLow, itemEntry, rewardKey);
      return false;
    }

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    trans->Append(
        "INSERT INTO guild_progression_reward_claim "
        "(managedGuildId, recipientGuid, rewardKey, itemEntry, claimedAt) "
        "VALUES ({}, {}, '{}', {}, {})",
        managedGuildId, recipientGuidLow, escapedRewardKey, itemEntry,
        static_cast<uint32>(GameTime::GetGameTime().count()));
    item->SaveToDB(trans);
    MailDraft draft(subject, body);
    draft.AddItem(item);
    draft.SendMailTo(trans, MailReceiver(recipient, recipientGuidLow),
                     MailSender(MAIL_CREATURE, 990110));
    CharacterDatabase.CommitTransaction(trans);
  } else {
    // This must be synchronous: the query immediately below must see this
    // character's latest skill values on the same login reconciliation pass.
    CharacterDatabase.DirectExecute(
        "INSERT INTO guild_progression_reward_claim "
        "(managedGuildId, recipientGuid, rewardKey, itemEntry, claimedAt) "
        "VALUES ({}, {}, '{}', {}, {})",
        managedGuildId, recipientGuidLow, escapedRewardKey, itemEntry,
        static_cast<uint32>(GameTime::GetGameTime().count()));
  }

  _rewardClaimsByGuild[managedGuildId].insert(rewardKey);
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] reward-granted guild={} recipient={} item={} "
           "reward={} delivery={}",
           managedGuildId, recipientGuidLow, itemEntry, rewardKey,
           deliveredToInventory ? "inventory" : "mail");
  return true;
}

void GuildProgressionMgr::EvaluateRaidRewards(
    GuildProgressionGuild const &guild, std::string const &raidKey,
    uint32 clearCount) {
  Player *owner = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, guild.ownerGuidLow));

  if (raidKey == "mc" && clearCount >= 1) {
    uint8 playerClass = owner ? owner->getClass() : 0;
    if (!playerClass) {
      if (QueryResult result = CharacterDatabase.Query(
              "SELECT class FROM characters WHERE guid = {}",
              guild.ownerGuidLow))
        playerClass = result->Fetch()[0].Get<uint8>();
    }

    for (uint32 rewardIndex = 0; rewardIndex < std::min(clearCount, 3u);
         ++rewardIndex) {
      uint32 itemEntry = 19382;
      if (playerClass < MOLTEN_CORE_PLAYER_REWARDS.size() &&
          MOLTEN_CORE_PLAYER_REWARDS[playerClass][rewardIndex])
        itemEntry = MOLTEN_CORE_PLAYER_REWARDS[playerClass][rewardIndex];

      std::string rewardKey =
          "mc-player-gear-" + std::to_string(rewardIndex + 1);
      if (GrantRewardItem(
              guild.id, guild.ownerGuidLow, itemEntry, rewardKey,
              "Cyclops: Molten Core service reward",
              "The company completed Molten Core. This class-appropriate "
              "raid piece belongs to its living commander, not only the "
              "roster."))
        Tell(owner, "Your guaranteed Molten Core gear reward has been placed "
                    "in your bags or mailed to you.");
    }
  }

  if (raidKey == "mc" && clearCount >= 3)
    ApplyRaidGearStage(guild.id, 2, "three Molten Core clears");

  if (GetRaidClearCount(guild.id, "mc") < 5 ||
      GetRaidClearCount(guild.id, "zg") < 1 ||
      GetRaidClearCount(guild.id, "bwl") < 1)
    return;
  auto claimsIt = _rewardClaimsByGuild.find(guild.id);
  if (claimsIt != _rewardClaimsByGuild.end() &&
      claimsIt->second.count("raiders-thunderfury"))
    return;

  auto membersIt = _membersByGuild.find(guild.id);
  if (membersIt == _membersByGuild.end())
    return;

  auto mainTankIt = std::find_if(
      membersIt->second.begin(), membersIt->second.end(),
      [](GuildProgressionMember const &member) {
        return member.role == GuildProgressionRole::MainTank;
      });
  if (mainTankIt == membersIt->second.end())
    return;

  Player *mainTank = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, mainTankIt->characterGuidLow));
  if (!mainTank)
    return; // OnMemberLogin re-evaluates and delivers directly when available.

  uint32 noSpaceForCount = 0;
  ItemPosCountVec destination;
  if (mainTank->CanStoreNewItem(NULL_BAG, NULL_SLOT, destination,
                                RAIDERS_THUNDERFURY_ITEM, 1,
                                &noSpaceForCount) != EQUIP_ERR_OK) {
    Tell(owner, "Raider's Thunderfury is earned, but Main Tank " +
                    mainTankIt->name +
                    " needs one free bag slot. The award will retry on login.");
    return;
  }

  if (GrantRewardItem(
          guild.id, mainTankIt->characterGuidLow, RAIDERS_THUNDERFURY_ITEM,
          "raiders-thunderfury", "Cyclops company feat: the stormblade",
          "Five Molten Core clears, one Zul'Gurub clear, and one Blackwing "
          "Lair clear have earned the company's Main Tank Raider's "
          "Thunderfury.")) {
    if (PlayerbotAI *ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank))
      ai->DoSpecificAction("equip upgrade", Event(), true);
    Tell(owner, "Company feat complete: Raider's Thunderfury has been "
                "awarded to Main Tank " +
                    mainTankIt->name + ".");
  }
}

bool GuildProgressionMgr::RecordRaidClear(
    uint32 managedGuildId, uint32 bracket, uint32 mapId, uint32 instanceId,
    uint32 bossEntry, std::string const &raidKey, uint32 raidSessionId) {
  if (GuildHeadquarters::IsCustomRun(managedGuildId))
    return false;

  auto guildIt = _guilds.find(managedGuildId);
  if (guildIt == _guilds.end() || guildIt->second.bracket != bracket)
    return false;

  uint32 lockoutId = instanceId ? instanceId : raidSessionId;
  if (!lockoutId)
    return false;

  std::string instanceKey = raidKey + "#" + std::to_string(lockoutId);
  if (!_raidClearInstancesByGuild[managedGuildId].insert(instanceKey).second)
    return false;

  std::string escapedRaidKey = raidKey;
  CharacterDatabase.EscapeString(escapedRaidKey);
  CharacterDatabase.Execute(
      "INSERT INTO guild_progression_raid_clear "
      "(managedGuildId, bracket, raidKey, mapId, instanceId, bossEntry, "
      "raidSessionId, clearedAt) VALUES ({}, {}, '{}', {}, {}, {}, {}, {})",
      managedGuildId, bracket, escapedRaidKey, mapId, lockoutId, bossEntry,
      raidSessionId, static_cast<uint32>(GameTime::GetGameTime().count()));

  uint32 clearCount = ++_raidClearCountsByGuild[managedGuildId][raidKey];
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] raid-clear-recorded guild={} bracket={} "
           "raid={} instance={} clearCount={}",
           managedGuildId, bracket, raidKey, lockoutId, clearCount);
  Player *owner = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, guildIt->second.ownerGuidLow));
  auto raidIt = std::find_if(
      RAID_COMPLETIONS.begin(), RAID_COMPLETIONS.end(),
      [&raidKey](RaidCompletionCredit const &raid) {
        return raidKey == raid.key;
      });
  std::string raidName =
      raidIt == RAID_COMPLETIONS.end() ? raidKey : raidIt->name;
  Tell(owner, raidName + " full clear credited (total " +
                  std::to_string(clearCount) + ").");
  EvaluateRaidRewards(guildIt->second, raidKey, clearCount);
  AdvanceBracketIfComplete(managedGuildId);
  return true;
}

uint32 GuildProgressionMgr::GetDungeonClearRequirement(uint32 bracket) const {
  for (GuildProgressionMilestone const &milestone : GetMilestones(bracket)) {
    if (milestone.requirementType ==
        GuildProgressionMilestoneRequirementType::DungeonCount)
      return std::max(1u, milestone.requirementCount);
  }
  return 3;
}

bool GuildProgressionMgr::HasDungeonWarmupCredit(uint32 managedGuildId,
                                                 uint32 bracket) const {
  auto it = _dungeonClearCreditsByGuild.find(managedGuildId);
  return it != _dungeonClearCreditsByGuild.end() &&
         it->second.size() >= GetDungeonClearRequirement(bracket);
}

void GuildProgressionMgr::ApplyPreRaidGearStage(uint32 managedGuildId) {
  auto membersIt = _membersByGuild.find(managedGuildId);
  if (membersIt == _membersByGuild.end())
    return;

  uint32 applied = 0;
  for (GuildProgressionMember &member : membersIt->second) {
    if (member.gearStage >= 1 || member.bracket != 60)
      continue;

    Player *bot = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, member.characterGuidLow));
    if (!bot || bot->GetLevel() != 60 || !bot->IsAlive())
      continue;

    // Set the stage first so SyncMemberGear selects its rare-quality path.
    // Offline or not-yet-60 members intentionally remain at stage zero and are
    // caught by OnMemberLogin once they are actually ready to receive items.
    member.gearStage = 1;
    if (!SyncMemberGear(bot)) {
      member.gearStage = 0;
      continue;
    }
    CharacterDatabase.Execute("UPDATE guild_progression_member SET gearStage = "
                              "1 WHERE characterGuid = {} AND gearStage < 1",
                              member.characterGuidLow);
    ++applied;
  }

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] pre-raid-gear guild={} appliedOnline={} "
           "pendingOffline={}",
           managedGuildId, applied,
           static_cast<uint32>(std::count_if(
               membersIt->second.begin(), membersIt->second.end(),
               [](GuildProgressionMember const &member) {
                 return member.bracket == 60 && member.gearStage < 1;
               })));
}

void GuildProgressionMgr::ApplyRaidGearStage(uint32 managedGuildId,
                                             uint32 gearStage,
                                             std::string const &source) {
  auto membersIt = _membersByGuild.find(managedGuildId);
  if (membersIt == _membersByGuild.end())
    return;

  uint32 applied = 0;
  uint32 pending = 0;
  for (GuildProgressionMember &member : membersIt->second) {
    if (member.gearStage >= gearStage || member.bracket != 60)
      continue;

    Player *bot = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, member.characterGuidLow));
    if (!bot || bot->GetLevel() != 60 || !bot->IsAlive()) {
      ++pending;
      continue;
    }

    uint32 oldGearStage = member.gearStage;
    member.gearStage = gearStage;
    // Each PlayerbotFactory pass independently chooses from the bot's own
    // class/spec pool. The roster therefore gets varied suitable equipment,
    // not one copied template duplicated across all forty characters.
    if (!SyncMemberGear(bot)) {
      member.gearStage = oldGearStage;
      ++pending;
      continue;
    }
    CharacterDatabase.Execute(
        "UPDATE guild_progression_member SET gearStage = {} WHERE "
        "characterGuid = {} AND gearStage < {}",
        gearStage, member.characterGuidLow, gearStage);
    ++applied;
  }

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] raid-gear-stage guild={} stage={} source={} "
           "appliedOnline={} pendingOffline={}",
           managedGuildId, gearStage, source, applied, pending);

  if (GuildProgressionGuild const *guild = GetGuildById(managedGuildId)) {
    Player *owner = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, guild->ownerGuidLow));
    Tell(owner, "Raid gearing stage " + std::to_string(gearStage) +
                    " earned from " + source + ". " +
                    std::to_string(applied) +
                    " online roster members were independently refitted; " +
                    std::to_string(pending) +
                    " are offline, dead, or otherwise pending a safe refit.");
  }
}

uint32 GuildProgressionMgr::GetEarnedGearStage(uint32 managedGuildId,
                                               uint32 bracket) const {
  if (bracket != 60)
    return 0;
  if (GetRaidClearCount(managedGuildId, "mc") >= 3)
    return 2;
  return HasDungeonWarmupCredit(managedGuildId, bracket) ? 1 : 0;
}

bool GuildProgressionMgr::ReconcileGuildGear(
    Player *owner, std::string &resultMessage) {
  resultMessage.clear();
  if (!owner) {
    resultMessage = "No player was supplied.";
    return false;
  }

  auto ownerIt = _guildIdByOwner.find(owner->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end()) {
    resultMessage = "No managed progression guild is bound to you.";
    return false;
  }

  auto guildIt = _guilds.find(ownerIt->second);
  auto membersIt = _membersByGuild.find(ownerIt->second);
  if (guildIt == _guilds.end() || membersIt == _membersByGuild.end()) {
    resultMessage = "The managed guild has no roster to reconcile.";
    return false;
  }

  uint32 earnedStage = GetEarnedGearStage(guildIt->second.id,
                                          guildIt->second.bracket);
  uint32 reconciled = 0;
  uint32 alreadyCurrent = 0;
  uint32 pendingOffline = 0;
  uint32 pendingLevel = 0;
  uint32 pendingDead = 0;
  uint32 failed = 0;

  for (GuildProgressionMember &member : membersIt->second) {
    Player *bot = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, member.characterGuidLow));
    if (!bot) {
      ++pendingOffline;
      continue;
    }
    if (!bot->IsAlive()) {
      ++pendingDead;
      continue;
    }
    if (bot->GetLevel() != guildIt->second.bracket) {
      ++pendingLevel;
      continue;
    }

    bool needsRefit = member.gearStage < earnedStage ||
                      HasIncompleteProgressionGear(bot) ||
                      HasOutOfEraProgressionGear(bot, earnedStage);
    if (!needsRefit) {
      ++alreadyCurrent;
      continue;
    }

    uint32 oldGearStage = member.gearStage;
    member.gearStage = std::max(member.gearStage, earnedStage);
    if (!SyncMemberGear(bot)) {
      member.gearStage = oldGearStage;
      ++failed;
      continue;
    }
    if (oldGearStage < earnedStage)
      CharacterDatabase.Execute(
          "UPDATE guild_progression_member SET gearStage = {} WHERE "
          "characterGuid = {} AND gearStage < {}",
          earnedStage, member.characterGuidLow, earnedStage);
    ++reconciled;
  }

  resultMessage = "Gear My Guild reconciled " + std::to_string(reconciled) +
                  " member(s) to earned stage " +
                  std::to_string(earnedStage) + "; " +
                  std::to_string(alreadyCurrent) + " already current, " +
                  std::to_string(pendingOffline) + " pending login, " +
                  std::to_string(pendingDead) + " pending resurrection, " +
                  std::to_string(pendingLevel) + " pending bracket level, " +
                  std::to_string(failed) + " failed validation.";
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] gear-reconcile guild={} stage={} applied={} "
           "current={} offline={} dead={} wrongLevel={} failed={}",
           guildIt->second.id, earnedStage, reconciled, alreadyCurrent,
           pendingOffline, pendingDead, pendingLevel, failed);
  return true;
}

bool GuildProgressionMgr::EnchantPlayerEquipment(
    Player *owner, std::string &resultMessage) {
  resultMessage.clear();
  if (!_config.enable || !_config.guildEnchanter) {
    resultMessage = "The Guild Enchanter service is disabled.";
    return false;
  }
  if (!owner || owner->IsInCombat()) {
    resultMessage = "The Guild Enchanter cannot work while you are in combat.";
    return false;
  }

  auto ownerIt = owner ? _guildIdByOwner.find(owner->GetGUID().GetCounter()) :
                         _guildIdByOwner.end();
  if (ownerIt == _guildIdByOwner.end()) {
    resultMessage = "No managed progression guild is bound to you.";
    return false;
  }

  Player *enchanter = nullptr;
  uint32 bestSkill = 0;
  for (GuildProgressionMember const &member : GetMembers(ownerIt->second)) {
    if (member.rosterState != GuildProgressionRosterState::Active)
      continue;
    Player *candidate = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, member.characterGuidLow));
    if (!candidate || !candidate->IsAlive() || candidate->IsInCombat() ||
        !candidate->HasSkill(SKILL_ENCHANTING))
      continue;
    uint32 skill = candidate->GetSkillValue(SKILL_ENCHANTING);
    if (!enchanter || skill > bestSkill) {
      enchanter = candidate;
      bestSkill = skill;
    }
  }
  if (!enchanter) {
    resultMessage = "No living, out-of-combat Active guild enchanter is online. "
                    "Use Bring Roster Online and try again.";
    return false;
  }

  struct KnownEnchant {
    SpellInfo const *spell = nullptr;
    uint32 enchantId = 0;
  };
  std::vector<KnownEnchant> knownEnchants;
  for (auto const &[spellId, playerSpell] : enchanter->GetSpellMap()) {
    if (!playerSpell || playerSpell->State == PLAYERSPELL_REMOVED ||
        !playerSpell->Active)
      continue;
    SpellInfo const *spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
      continue;

    bool enchantingRecipe = false;
    SkillLineAbilityMapBounds bounds =
        sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
    for (auto itr = bounds.first; itr != bounds.second; ++itr) {
      if (itr->second->SkillLine == SKILL_ENCHANTING) {
        enchantingRecipe = true;
        break;
      }
    }
    if (!enchantingRecipe)
      continue;

    for (uint8 effectIndex = 0; effectIndex < MAX_SPELL_EFFECTS;
         ++effectIndex) {
      if (spellInfo->Effects[effectIndex].Effect != SPELL_EFFECT_ENCHANT_ITEM)
        continue;
      uint32 enchantId = spellInfo->Effects[effectIndex].MiscValue;
      SpellItemEnchantmentEntry const *enchant =
          sSpellItemEnchantmentStore.LookupEntry(enchantId);
      if (!enchantId || !enchant ||
          enchant->slot != PERM_ENCHANTMENT_SLOT)
        continue;
      if (enchant->requiredSkill &&
          (!enchanter->HasSkill(enchant->requiredSkill) ||
           enchanter->GetSkillValue(enchant->requiredSkill) <
               enchant->requiredSkillValue))
        continue;
      knownEnchants.push_back({spellInfo, enchantId});
    }
  }
  if (knownEnchants.empty()) {
    resultMessage = enchanter->GetName() +
                    " is the guild's strongest enchanter but knows no usable "
                    "permanent enchantments yet.";
    return false;
  }

  StatsWeightCalculator calculator(owner);
  calculator.SetItemSetBonus(false);
  uint32 bracket = GetProgressionBracket(owner);
  uint32 enchanted = 0;
  uint32 alreadyBest = 0;
  for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot) {
    Item *item = owner->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (!item || !item->GetTemplate() ||
        item->GetTemplate()->Quality < ITEM_QUALITY_UNCOMMON)
      continue;

    uint32 currentEnchant = item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT);
    float currentScore = currentEnchant ?
        calculator.CalculateEnchant(currentEnchant) : 0.0f;
    uint32 selectedEnchant = currentEnchant;
    float selectedScore = currentScore;
    for (KnownEnchant const &candidate : knownEnchants) {
      if (!item->IsFitToSpellRequirements(candidate.spell) ||
          candidate.spell->BaseLevel > owner->GetLevel())
        continue;
      // Preserve Playerbots' existing expansion boundaries for classic and TBC
      // progression brackets.
      if ((bracket <= 60 && candidate.spell->Id >= 27899) ||
          (bracket <= 70 && candidate.spell->Id >= 44483))
        continue;
      float score = calculator.CalculateEnchant(candidate.enchantId);
      if (score > selectedScore + 0.001f) {
        selectedScore = score;
        selectedEnchant = candidate.enchantId;
      }
    }

    if (!selectedEnchant || selectedEnchant == currentEnchant) {
      if (currentEnchant)
        ++alreadyBest;
      continue;
    }
    owner->ApplyEnchantment(item, PERM_ENCHANTMENT_SLOT, false);
    item->SetEnchantment(PERM_ENCHANTMENT_SLOT, selectedEnchant, 0, 0,
                         enchanter->GetGUID());
    owner->ApplyEnchantment(item, PERM_ENCHANTMENT_SLOT, true);
    ++enchanted;
  }

  resultMessage = enchanter->GetName() + " enchanted " +
                  std::to_string(enchanted) + " equipped item(s); " +
                  std::to_string(alreadyBest) + " were already at the best "
                  "known compatible enchantment.";
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] guild-enchanter owner={} enchanter={} skill={} "
           "known={} applied={} alreadyBest={}",
           owner->GetName(), enchanter->GetName(), bestSkill,
           knownEnchants.size(), enchanted, alreadyBest);
  return true;
}

bool GuildProgressionMgr::SimulateRaidMilestone(
    Player *owner, std::string const &raidKey, uint32 count,
    std::string &resultMessage) {
  resultMessage.clear();
  if (!_config.adminMilestoneSimulation) {
    resultMessage = "Admin milestone simulation is disabled in the module configuration.";
    return false;
  }
  if (!owner) {
    resultMessage = "No player was supplied.";
    return false;
  }

  auto ownerIt = _guildIdByOwner.find(owner->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end()) {
    resultMessage = "No managed progression guild is bound to this character.";
    return false;
  }
  auto guildIt = _guilds.find(ownerIt->second);
  if (guildIt == _guilds.end()) {
    resultMessage = "Managed guild state is unavailable.";
    return false;
  }

  uint32 currentBracket = guildIt->second.bracket;
  auto raidIt = std::find_if(
      RAID_COMPLETIONS.begin(), RAID_COMPLETIONS.end(),
      [&raidKey, currentBracket](RaidCompletionCredit const &raid) {
        return raidKey == raid.key && raid.bracket == currentBracket;
      });
  if (raidIt == RAID_COMPLETIONS.end()) {
    resultMessage = "Unknown raid milestone for the guild's current bracket: " +
                    raidKey;
    return false;
  }

  count = std::clamp(count, 1u, 20u);
  if (raidKey == "naxx40" || raidKey == "sunwell")
    count = 1;

  uint32 credited = 0;
  uint32 bracket = guildIt->second.bracket;
  for (uint32 i = 0; i < count; ++i) {
    uint32 sessionId = _nextRaidSessionId++;
    RecordBossKill(guildIt->second.id, bracket, raidIt->mapId,
                   raidIt->finalBossEntry, raidIt->key, sessionId, true);
    if (RecordRaidClear(guildIt->second.id, bracket, raidIt->mapId, 0,
                        raidIt->finalBossEntry, raidIt->key, sessionId))
      ++credited;
  }

  resultMessage = "Simulated " + std::to_string(credited) + " " +
                  raidIt->name + " clear(s) through the normal credit path.";
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] admin-simulation administrator={} guild={} "
           "raid={} requested={} credited={}",
           owner->GetName(), ownerIt->second, raidKey, count, credited);
  return credited > 0;
}

void GuildProgressionMgr::AdvanceBracketIfComplete(uint32 managedGuildId) {
  if (!_config.bracketLock)
    return;

  auto guildIt = _guilds.find(managedGuildId);
  if (guildIt == _guilds.end())
    return;

  uint32 oldBracket = guildIt->second.bracket;
  uint32 newBracket = NextGuildProgressionBracket(oldBracket);
  char const *finalRaid = FinalRaidForGuildProgressionBracket(oldBracket);
  if (!newBracket || !finalRaid)
    return;

  if (!HasBossKillCredit(managedGuildId, finalRaid))
    return;

  guildIt->second.bracket = newBracket;
  guildIt->second.stage = 0;
  CharacterDatabase.Execute(
      "UPDATE guild_progression_guild SET bracket = {}, stage = 0, "
      "updatedAt = {} WHERE id = {} AND bracket = {}",
      newBracket, static_cast<uint32>(GameTime::GetGameTime().count()),
      managedGuildId, oldBracket);

  auto membersIt = _membersByGuild.find(managedGuildId);
  if (membersIt != _membersByGuild.end()) {
    for (GuildProgressionMember &member : membersIt->second) {
      member.bracket = newBracket;
      member.gearStage = 0;
    }
  }
  CharacterDatabase.Execute(
      "UPDATE guild_progression_member SET bracket = {}, gearStage = 0 "
      "WHERE managedGuildId = {} AND bracket = {}",
      newBracket, managedGuildId, oldBracket);

  Player *owner = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, guildIt->second.ownerGuidLow));
  Tell(owner, "Final bracket raid complete. The Cyclops Eye has unlocked " +
                  std::to_string(newBracket) +
                  "; experience gain and the next raid era are now open.");
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] bracket-unlocked guild={} old={} new={} "
           "finalRaid={}",
           managedGuildId, oldBracket, newBracket, finalRaid);
}

void GuildProgressionMgr::OnPlayerCreatureKill(Player *killer,
                                               Creature *killed) {
  if (!_config.enable || !killer || !killed)
    return;

  auto managedGuildIt = _guildIdByRealGuild.find(killer->GetGuildId());
  if (managedGuildIt == _guildIdByRealGuild.end())
    return;

  auto guildIt = _guilds.find(managedGuildIt->second);
  if (guildIt == _guilds.end())
    return;

  if (GuildHeadquarters::IsCustomRun(guildIt->second.id))
    return;

  uint32 guildBracket = guildIt->second.bracket;
  auto raidIt = std::find_if(
      RAID_COMPLETIONS.begin(), RAID_COMPLETIONS.end(),
      [killed, guildBracket](RaidCompletionCredit const &raid) {
        return raid.bracket == guildBracket &&
               raid.mapId == killed->GetMapId() &&
               raid.finalBossEntry == killed->GetEntry();
      });
  if (raidIt != RAID_COMPLETIONS.end()) {
    RecordBossKill(guildIt->second.id, guildIt->second.bracket, raidIt->mapId,
                   raidIt->finalBossEntry, raidIt->key, 0, true);
    RecordRaidClear(guildIt->second.id, guildIt->second.bracket, raidIt->mapId,
                    killed->GetInstanceId(), raidIt->finalBossEntry,
                    raidIt->key, 0);
    return;
  }

  if (guildIt->second.bracket != 60)
    return;

  auto dungeonIt =
      std::find_if(LEVEL_60_DUNGEONS.begin(), LEVEL_60_DUNGEONS.end(),
                   [killed](Level60DungeonCredit const &dungeon) {
                     return dungeon.mapId == killed->GetMapId() &&
                            dungeon.finalBossEntry == killed->GetEntry();
                   });
  if (dungeonIt == LEVEL_60_DUNGEONS.end())
    return;

  std::set<std::string> &credits =
      _dungeonClearCreditsByGuild[guildIt->second.id];
  if (!credits.insert(dungeonIt->key).second)
    return;

  CharacterDatabase.Execute(
      "INSERT IGNORE INTO guild_progression_dungeon_clear "
      "(managedGuildId, bracket, mapId, bossEntry, dungeonKey, clearedAt) "
      "VALUES ({}, 60, {}, {}, '{}', {})",
      guildIt->second.id, dungeonIt->mapId, dungeonIt->finalBossEntry,
      dungeonIt->key, static_cast<uint32>(GameTime::GetGameTime().count()));

  uint32 required = GetDungeonClearRequirement(60);
  Player *recipient = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, guildIt->second.ownerGuidLow));
  if (!recipient)
    recipient = killer;

  Tell(recipient,
       std::string(dungeonIt->name) + " warm-up clear credited (" +
           std::to_string(std::min<uint32>(credits.size(), required)) + "/" +
           std::to_string(required) +
           " distinct level-60 dungeons). Repeated clears do not add another "
           "milestone credit.");

  if (credits.size() >= required) {
    ApplyPreRaidGearStage(guildIt->second.id);
    if (credits.size() == required) {
      Tell(recipient, "Pre-Raid Muster complete. Every online level-60 roster "
                      "member has been "
                      "refitted with a role-aware rare-quality pre-raid "
                      "loadout; offline members receive theirs on login.");
    }
  }
}

void GuildProgressionMgr::PrintProgressionStatus(Player *player) const {
  if (!player)
    return;
  ChatHandler handler(player->GetSession());

  // Matches PrintStatus's own convention above: resolved by ownership, not by
  // roster membership. A bound roster member checking their own progress reads
  // their guild owner's status via that owner's login instead, same as every
  // other `.guildprog` status command in this module today.
  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild) {
    handler.SendSysMessage("No managed progression guild bound to you. Use "
                           ".guildprog create <bracket>, or speak to a Guild "
                           "Progression Envoy, to found or bind one.");
    return;
  }

  std::vector<GuildProgressionMilestone> const &milestones =
      GetMilestones(guild->bracket);
  if (milestones.empty()) {
    handler.PSendSysMessage(
        "No Progression Spine milestones are loaded for bracket {}.",
        guild->bracket);
    return;
  }

  handler.PSendSysMessage(
      "|cffd4af37[Guild Progression]|r Progression Spine -- {} (bracket {}):",
      guild->name, guild->bracket);

  for (GuildProgressionMilestone const &milestone : milestones) {
    std::string status;
    switch (milestone.requirementType) {
    case GuildProgressionMilestoneRequirementType::Level: {
      uint32 requiredLevel = 0;
      try {
        requiredLevel =
            static_cast<uint32>(std::stoul(milestone.requirementValue));
      } catch (std::exception const &) {
        requiredLevel = 0;
      }
      status = player->GetLevel() >= requiredLevel ? "|cff00ff00cleared|r"
                                                   : "|cffff0000not yet|r";
      break;
    }
    case GuildProgressionMilestoneRequirementType::RaidClear:
      status = HasBossKillCredit(guild->id, milestone.requirementValue)
                   ? "|cff00ff00cleared|r"
                   : "|cffff0000not yet|r";
      break;
    case GuildProgressionMilestoneRequirementType::DungeonCount: {
      if (guild->bracket != 60) {
        status = "|cffffff00not yet tracked|r";
        break;
      }
      auto clearIt = _dungeonClearCreditsByGuild.find(guild->id);
      uint32 cleared = clearIt == _dungeonClearCreditsByGuild.end()
                           ? 0
                           : clearIt->second.size();
      status = cleared >= milestone.requirementCount
                   ? "|cff00ff00cleared|r"
                   : "|cffff0000" + std::to_string(cleared) + "/" +
                         std::to_string(milestone.requirementCount) + "|r";
      break;
    }
    case GuildProgressionMilestoneRequirementType::EliteKillCount:
      // Honest status, not a guess: no completion hook is source-confirmed for
      // these yet (see GuildProgressionMilestoneRequirementType's own comment
      // in GuildProgressionTypes.h). Reporting a false "cleared"/"not yet" here
      // would be worse than saying nothing is tracked.
      status = "|cffffff00not yet tracked|r";
      break;
    case GuildProgressionMilestoneRequirementType::Item:
      status = "|cffffff00not yet tracked|r";
      break;
    }

    handler.PSendSysMessage("  {}{} -- {}", milestone.label,
                            milestone.advisoryOnly ? " (advisory)" : "",
                            status);
  }

  if (guild->bracket == 60) {
    uint32 moltenCore = GetRaidClearCount(guild->id, "mc");
    uint32 zulGurub = GetRaidClearCount(guild->id, "zg");
    uint32 blackwingLair = GetRaidClearCount(guild->id, "bwl");
    handler.PSendSysMessage(
        "  Raid gearing -- Molten Core {}/3 clears (roster epic stage)",
        std::min(moltenCore, 3u));
    handler.PSendSysMessage(
        "  Raider's Thunderfury -- MC {}/5, Zul'Gurub {}/1, BWL {}/1",
        std::min(moltenCore, 5u), std::min(zulGurub, 1u),
        std::min(blackwingLair, 1u));
  }
}

bool GuildProgressionMgr::FormGroupForOwner(Player *player,
                                            std::string &resultMessage) {
  resultMessage.clear();
  if (!player)
    return false;

  // Same ownership-resolution convention as PrintProgressionStatus above --
  // resolved by who OWNS a managed guild, not by roster membership.
  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild) {
    resultMessage = "No managed progression guild bound to you -- nothing to "
                    "draw a group from.";
    return false;
  }

  // Real, verified role lookup (AiFactory::GetPlayerRoles, mod-playerbots) --
  // works identically for a real player character, since it only reads
  // player->getClass() and the live talent-spec tab, nothing bot-specific.
  BotRoles playerRole = AiFactory::GetPlayerRoles(player);

  // Composition rule (PROGRESSIONSPINEDESIGN.md section 0j), matching the
  // user's own two examples exactly: party size 5, the player fills one slot by
  // their own role, the remaining four fill Tank(1)/Healer(1)/Damage(2 or 3)
  // depending which slot the player already covers. An unset/unknown role
  // (BOT_ROLE_NONE) is treated the same as DPS -- the safest default rather
  // than guessing a role that isn't actually set.
  uint32 neededTank = 1, neededHealer = 1, neededDamage = 2;
  if (playerRole & BOT_ROLE_TANK) {
    neededTank = 0;
    neededDamage = 3;
  } else if (playerRole & BOT_ROLE_HEALER) {
    neededHealer = 0;
    neededDamage = 3;
  }

  std::vector<GuildProgressionMember> const &members = GetMembers(guild->id);
  std::set<uint32> used; // characterGuidLow already claimed this call, so one
                         // candidate is never counted toward two role buckets
  std::vector<GuildProgressionMember const *> selected;

  // Tries to fill `needed` slots of `wantRole` from the roster, appending to
  // `filledOut` the ones actually claimed. Returns how many were actually
  // filled (may be less than `needed`).
  auto fillRole = [&](GuildProgressionRole roleA, GuildProgressionRole roleB,
                      uint32 needed) -> uint32 {
    uint32 filled = 0;
    for (GuildProgressionMember const &member : members) {
      if (filled >= needed)
        break;
      if (member.role != roleA && member.role != roleB)
        continue;
      // Only ACTIVE roster members are considered -- bench/veteran are
      // deliberately excluded rather than silently pulled into a group
      // (PROGRESSIONSPINEDESIGN.md section 0j).
      if (member.rosterState != GuildProgressionRosterState::Active)
        continue;
      if (used.count(member.characterGuidLow))
        continue;
      if (!CanQueueRosterMemberForGroup(player, member))
        continue;

      used.insert(member.characterGuidLow);
      selected.push_back(&member);
      ++filled;
    }
    return filled;
  };

  uint32 filledTank = fillRole(GuildProgressionRole::MainTank,
                               GuildProgressionRole::Tank, neededTank);
  uint32 filledHealer = fillRole(GuildProgressionRole::Healer,
                                 GuildProgressionRole::Healer, neededHealer);
  uint32 filledDamage =
      fillRole(GuildProgressionRole::RangedDamage,
               GuildProgressionRole::MeleeDamage, neededDamage);

  // GUILDPROGRESSIONDESIGN.md section 18's own readiness-error style ("Need: X.
  // Eligible: Y.") reused here rather than inventing a new report format --
  // never silently forms an incomplete party.
  bool ok = true;
  if (filledTank < neededTank) {
    resultMessage += "Need: " + std::to_string(neededTank - filledTank) +
                     " more Tank. Eligible now: " + std::to_string(filledTank) +
                     ".\n";
    ok = false;
  }
  if (filledHealer < neededHealer) {
    resultMessage +=
        "Need: " + std::to_string(neededHealer - filledHealer) +
        " more Healer. Eligible now: " + std::to_string(filledHealer) + ".\n";
    ok = false;
  }
  if (filledDamage < neededDamage) {
    resultMessage +=
        "Need: " + std::to_string(neededDamage - filledDamage) +
        " more Damage. Eligible now: " + std::to_string(filledDamage) + ".\n";
    ok = false;
  }
  if (!ok) {
    resultMessage +=
        "Use .guildprog fill to add missing Active roster members and "
        ".guildprog online to bring the roster into the world; members already "
        "controlled "
        "or grouped elsewhere must be released first.";
  }

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] form-group owner={} role={} tank={}/{} "
           "healer={}/{} damage={}/{} ok={}",
           player->GetName(), static_cast<uint32>(playerRole), filledTank,
           neededTank, filledHealer, neededHealer, filledDamage, neededDamage,
           ok ? "yes" : "no");

  if (ok) {
    std::set<uint32> queued;
    std::vector<GuildProgressionMember const *> queuedMembers;
    for (GuildProgressionMember const *member : selected) {
      if (QueueRosterMemberForGroup(player, *member, queued))
        queuedMembers.push_back(member);
    }

    if (queuedMembers.size() != selected.size()) {
      resultMessage =
          "Group availability changed while invitations were queued (" +
          std::to_string(queuedMembers.size()) + "/" +
          std::to_string(selected.size()) +
          "). Let the current invitations settle, then run .guildprog group "
          "again.";
      return false;
    }

    GuildProgressionPreparedGroup preparation;
    preparation.managedGuildId = guild->id;
    preparation.ownerGuidLow = player->GetGUID().GetCounter();
    preparation.contentKey = "party";
    preparation.requiredSize = 5;
    preparation.state = GuildProgressionGroupPreparationState::Queued;
    for (GuildProgressionMember const *member : queuedMembers)
      preparation.selectedMemberGuids.push_back(member->characterGuidLow);
    preparation.detail = "Waiting for selected members to join.";
    _preparedGroupsByOwner[preparation.ownerGuidLow] = std::move(preparation);
  }

  return ok;
}

bool GuildProgressionMgr::CanQueueRosterMemberForGroup(
    Player *player, GuildProgressionMember const &member) const {
  if (!player)
    return false;

  Player *bot = ObjectAccessor::FindConnectedPlayer(
      ObjectGuid(HighGuid::Player, member.characterGuidLow));
  if (!bot)
    return true;
  if (bot->GetGroup() && player->GetGroup() &&
      bot->GetGroup() == player->GetGroup())
    return true;

  PlayerbotAI *botAI = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
  if (!botAI || bot->GetGroup())
    return false;

  Player *currentMaster = botAI->GetMaster();
  return !currentMaster || currentMaster == player ||
         PlayerbotsMgr::instance().GetPlayerbotAI(currentMaster);
}

bool GuildProgressionMgr::QueueRosterMemberForGroup(
    Player *player, GuildProgressionMember const &member,
    std::set<uint32> &used) const {
  if (!player || used.count(member.characterGuidLow))
    return false;

  ObjectGuid memberGuid(HighGuid::Player, member.characterGuidLow);
  Player *bot = ObjectAccessor::FindConnectedPlayer(memberGuid);
  if (!bot) {
    RandomPlayerbotMgr::instance().AddPlayerBot(
        memberGuid, player->GetSession()->GetAccountId());
    used.insert(member.characterGuidLow);
    return true;
  }

  if (bot->GetGroup() && player->GetGroup() &&
      bot->GetGroup() == player->GetGroup()) {
    used.insert(member.characterGuidLow);
    return true;
  }

  PlayerbotAI *botAI = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
  Player *currentMaster = botAI ? botAI->GetMaster() : nullptr;
  bool controlledByOtherPlayer =
      currentMaster && currentMaster != player &&
      !PlayerbotsMgr::instance().GetPlayerbotAI(currentMaster);
  if (!botAI || bot->GetGroup() || controlledByOtherPlayer)
    return false;

  PlayerbotWorldThreadProcessor::instance().QueueOperation(
      std::make_unique<GroupInviteOperation>(player->GetGUID(), memberGuid));
  used.insert(member.characterGuidLow);
  return true;
}

bool GuildProgressionMgr::FormRaidForOwner(
    Player *player, std::string const &requestedContentKey,
    std::string &resultMessage) {
  resultMessage.clear();
  if (!player)
    return false;

  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild) {
    resultMessage = "No managed progression guild bound to you -- nothing to "
                    "draw a raid from.";
    return false;
  }

  Group *existingGroup = player->GetGroup();
  if (existingGroup &&
      (existingGroup->isLFGGroup() || existingGroup->isBGGroup() ||
       existingGroup->isBFGroup())) {
    resultMessage = "Leave the current LFG or battleground group before "
                    "forming a progression raid.";
    return false;
  }

  // Formation is roster work, not content selection. An unassigned preparation binds itself to
  // the first supported raid that Raid Leader actually starts. Explicit keys remain compatible
  // with the legacy command and Ondrik shortcuts.
  std::string contentKey =
      requestedContentKey.empty() ? "unassigned" : requestedContentKey;
  if (!std::all_of(contentKey.begin(), contentKey.end(), [](char character) {
        return std::isalnum(static_cast<unsigned char>(character)) ||
               character == '-' || character == '_';
      })) {
    resultMessage =
        "Content key may contain only letters, numbers, '-' and '_'.";
    return false;
  }

  std::vector<GuildProgressionMember> candidates;
  for (GuildProgressionMember const &member : GetMembers(guild->id))
    if (member.rosterState == GuildProgressionRosterState::Active)
      candidates.push_back(member);

  if (existingGroup) {
    std::set<uint32> activeGuids;
    for (GuildProgressionMember const &candidate : candidates)
      activeGuids.insert(candidate.characterGuidLow);
    for (GroupReference *ref = existingGroup->GetFirstMember(); ref;
         ref = ref->next()) {
      Player *member = ref->GetSource();
      if (member && member != player &&
          !activeGuids.count(member->GetGUID().GetCounter())) {
        resultMessage = "The current group contains a character outside the "
                        "Active progression roster.";
        return false;
      }
    }
  }

  std::stable_sort(candidates.begin(), candidates.end(),
                   [](GuildProgressionMember const &left,
                      GuildProgressionMember const &right) {
                     if (left.role == GuildProgressionRole::MainTank &&
                         right.role != GuildProgressionRole::MainTank)
                       return true;
                     if (right.role == GuildProgressionRole::MainTank &&
                         left.role != GuildProgressionRole::MainTank)
                       return false;
                     return left.characterGuidLow < right.characterGuidLow;
                   });

  std::vector<GuildProgressionMember const *> eligible;
  for (GuildProgressionMember const &candidate : candidates)
    if (CanQueueRosterMemberForGroup(player, candidate))
      eligible.push_back(&candidate);

  constexpr uint32 raidRosterSlots = 39;
  if (eligible.size() < raidRosterSlots) {
    resultMessage =
        "Need: " + std::to_string(raidRosterSlots - eligible.size()) +
        " more available Active roster member(s). Eligible: " +
        std::to_string(eligible.size()) +
        "; Active roster: " + std::to_string(candidates.size()) +
        ". Use .guildprog fill to create missing roster members and .guildprog "
        "online to bring them in.";
    return false;
  }

  if (existingGroup && !existingGroup->isRaidGroup()) {
    PlayerbotWorldThreadProcessor::instance().QueueOperation(
        std::make_unique<GroupConvertToRaidOperation>(player->GetGUID()));
  }

  std::set<uint32> used;
  uint32 queued = 0;
  std::vector<GuildProgressionMember const *> queuedMembers;
  for (GuildProgressionMember const *member : eligible) {
    if (queued >= raidRosterSlots)
      break;
    if (QueueRosterMemberForGroup(player, *member, used)) {
      ++queued;
      queuedMembers.push_back(member);
    }
  }

  if (queued == raidRosterSlots) {
    GuildProgressionPreparedGroup preparation;
    preparation.managedGuildId = guild->id;
    preparation.ownerGuidLow = player->GetGUID().GetCounter();
    preparation.contentKey = contentKey;
    preparation.requiredSize = 40;
    preparation.raid = true;
    preparation.state = GuildProgressionGroupPreparationState::Queued;
    preparation.detail = "Waiting for the 40-player raid to assemble.";
    for (GuildProgressionMember const *member : queuedMembers) {
      preparation.selectedMemberGuids.push_back(member->characterGuidLow);
      if (member->role == GuildProgressionRole::MainTank)
        preparation.mainTankGuidLow = member->characterGuidLow;
    }
    _preparedGroupsByOwner[preparation.ownerGuidLow] = std::move(preparation);
  }

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] form-raid owner={} active={} queued={}/{} ok={}",
           player->GetName(), candidates.size(), queued, raidRosterSlots,
           queued == raidRosterSlots ? "yes" : "no");
  return queued == raidRosterSlots;
}

bool GuildProgressionMgr::DismissGroupForOwner(
    Player *player, std::string &resultMessage)
{
  resultMessage.clear();
  if (!player)
    return false;

  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild)
  {
    resultMessage = "No managed progression guild is bound to you.";
    return false;
  }

  std::set<uint32> rosterGuids;
  for (GuildProgressionMember const &member : GetMembers(guild->id))
    rosterGuids.insert(member.characterGuidLow);

  std::set<uint32> dismissGuids;
  auto preparationIt =
      _preparedGroupsByOwner.find(player->GetGUID().GetCounter());
  if (preparationIt != _preparedGroupsByOwner.end())
  {
    GuildProgressionPreparedGroup &preparation = preparationIt->second;
    for (uint32 guidLow : preparation.selectedMemberGuids)
    {
      Player *selected = ObjectAccessor::FindConnectedPlayer(
          ObjectGuid(HighGuid::Player, guidLow));
      // Offline entries may still be completing the bot login requested by
      // formation. A connected real player is explicitly protected.
      if (!selected || PlayerbotsMgr::instance().GetPlayerbotAI(selected))
        dismissGuids.insert(guidLow);
    }
    if (preparation.raidSessionId)
    {
      CharacterDatabase.Execute(
          "UPDATE guild_progression_raid_session SET state = 4, endedAt = {} "
          "WHERE id = {} AND state <> 3",
          static_cast<uint32>(GameTime::GetGameTime().count()),
          preparation.raidSessionId);
    }
    if (preparation.state == GuildProgressionGroupPreparationState::Complete)
    {
      preparation.detail =
          "Raid completed; managed roster dismissal was queued after looting.";
    }
    else
    {
      preparation.state = GuildProgressionGroupPreparationState::Failed;
      preparation.detail = "Dismissed by the guild owner.";
    }
    preparation.dismissalGraceMs = 30000;
  }

  // Also find managed roster bots that are already in the owner's current
  // group. This keeps dismissal useful after a restart (prepared groups are
  // runtime state) while the PlayerbotAI check protects real guild members.
  if (Group *group = player->GetGroup())
  {
    for (uint32 guidLow : rosterGuids)
    {
      ObjectGuid memberGuid(HighGuid::Player, guidLow);
      if (!group->IsMember(memberGuid))
        continue;
      Player *member = ObjectAccessor::FindConnectedPlayer(memberGuid);
      if (!member || PlayerbotsMgr::instance().GetPlayerbotAI(member))
        dismissGuids.insert(guidLow);
    }
  }

  // Group formation itself is asynchronous. Queue removals through the same
  // ordered Playerbot world-thread processor so an immediate Dismiss click is
  // placed behind any invitations that are still settling.
  for (uint32 guidLow : dismissGuids)
  {
    PlayerbotWorldThreadProcessor::instance().QueueOperation(
        std::make_unique<GuildProgressionGroupRemoveOperation>(
            player->GetGUID(), ObjectGuid(HighGuid::Player, guidLow)));
  }

  if (dismissGuids.empty())
  {
    resultMessage = "No managed guild party or raid is active to dismiss.";
    return false;
  }

  resultMessage = "Dismissal queued for " +
                  std::to_string(dismissGuids.size()) +
                  " managed roster member(s).";
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] dismiss owner={} managedGuildId={} members={}",
           player->GetName(), guild->id, dismissGuids.size());
  return true;
}

GuildProgressionPreparedGroup const *
GuildProgressionMgr::GetPreparedGroup(uint32 ownerGuidLow) const {
  auto it = _preparedGroupsByOwner.find(ownerGuidLow);
  return it == _preparedGroupsByOwner.end() ? nullptr : &it->second;
}

void GuildProgressionMgr::PrintGroupPreparationStatus(Player *player) const {
  if (!player)
    return;

  ChatHandler handler(player->GetSession());
  GuildProgressionPreparedGroup const *preparation =
      GetPreparedGroup(player->GetGUID().GetCounter());
  if (!preparation) {
    handler.SendSysMessage("|cffd4af37[Guild Progression]|r No party or raid "
                           "preparation is active.");
    return;
  }

  char const *state = "queued";
  switch (preparation->state) {
  case GuildProgressionGroupPreparationState::Queued:
    state = "queued";
    break;
  case GuildProgressionGroupPreparationState::Assembling:
    state = "assembling";
    break;
  case GuildProgressionGroupPreparationState::Ready:
    state = "ready";
    break;
  case GuildProgressionGroupPreparationState::Active:
    state = "active";
    break;
  case GuildProgressionGroupPreparationState::Complete:
    state = "complete";
    break;
  case GuildProgressionGroupPreparationState::Failed:
    state = "failed";
    break;
  }

  handler.PSendSysMessage("|cffd4af37[Guild Progression]|r content={} state={} "
                          "members={}/{} mainTank={} {}",
                          preparation->contentKey, state,
                          preparation->observedMembers,
                          preparation->requiredSize,
                          preparation->mainTankGuidLow
                              ? std::to_string(preparation->mainTankGuidLow)
                              : "unassigned",
                          preparation->detail);
}

bool GuildProgressionMgr::StartPreparedRaid(Player *player,
                                            std::string const &contentKey,
                                            uint32 mapId, uint32 instanceId,
                                            uint32 &raidSessionId,
                                            std::string *error) {
  raidSessionId = 0;
  if (!player)
    return false;

  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild)
    return true;

  auto it = _preparedGroupsByOwner.find(player->GetGUID().GetCounter());
  if (it == _preparedGroupsByOwner.end()) {
    if (error)
      *error = "Form this raid through Guild Progression before starting Raid "
               "Leader.";
    return false;
  }

  GuildProgressionPreparedGroup &preparation = it->second;
  if (preparation.raid && preparation.contentKey == "unassigned") {
    preparation.contentKey = contentKey;
    preparation.detail = "Raid destination assigned on entry: " + contentKey + ".";
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] prepared-raid-assigned owner={} content={} map={} instance={}",
             player->GetName(), contentKey, mapId, instanceId);
  }

  if (!preparation.raid || preparation.contentKey != contentKey) {
    if (error)
      *error = "Prepared content does not match this raid (prepared='" +
               preparation.contentKey + "', entered='" + contentKey + "').";
    return false;
  }

  Group *group = player->GetGroup();
  bool exactPreparedRaid = group && group->isRaidGroup() &&
                           group->GetLeaderGUID() == player->GetGUID() &&
                           group->GetMembersCount() == 40;
  if (exactPreparedRaid) {
    for (uint32 memberGuidLow : preparation.selectedMemberGuids) {
      Player *member = ObjectAccessor::FindConnectedPlayer(
          ObjectGuid(HighGuid::Player, memberGuidLow));
      if (!member || member->GetGroup() != group) {
        exactPreparedRaid = false;
        break;
      }
    }
  }
  if (preparation.state == GuildProgressionGroupPreparationState::Active &&
      preparation.raidSessionId && exactPreparedRaid) {
    raidSessionId = preparation.raidSessionId;
    return true;
  }

  if (preparation.state != GuildProgressionGroupPreparationState::Ready) {
    if (error)
      *error =
          "The 40-player raid is not ready yet. Use .guildprog groupstatus.";
    return false;
  }

  if (!exactPreparedRaid) {
    preparation.state = GuildProgressionGroupPreparationState::Assembling;
    preparation.observedMembers = group ? group->GetMembersCount() : 1;
    preparation.detail =
        "The acknowledged raid changed; waiting for exactly 40 members again.";
    if (error)
      *error = preparation.detail;
    return false;
  }

  raidSessionId = _nextRaidSessionId++;
  preparation.raidSessionId = raidSessionId;
  preparation.state = GuildProgressionGroupPreparationState::Active;
  preparation.detail = "Raid Leader accepted the prepared raid.";

  std::string escapedContentKey = contentKey;
  CharacterDatabase.EscapeString(escapedContentKey);
  CharacterDatabase.Execute(
      "INSERT INTO guild_progression_raid_session "
      "(id, managedGuildId, raidKey, mapId, instanceId, bracket, state, "
      "startedAt, endedAt) "
      "VALUES ({}, {}, '{}', {}, {}, {}, 2, {}, NULL)",
      raidSessionId, guild->id, escapedContentKey, mapId, instanceId,
      guild->bracket, static_cast<uint32>(GameTime::GetGameTime().count()));
  return true;
}

void GuildProgressionMgr::CompletePreparedRaid(Player *player,
                                               std::string const &contentKey,
                                               uint32 mapId, uint32 bossEntry,
                                               uint32 raidSessionId) {
  if (!player)
    return;

  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild)
    return;

  if (GuildHeadquarters::IsCustomRun(guild->id))
    return;

  auto it = _preparedGroupsByOwner.find(player->GetGUID().GetCounter());
  if (it != _preparedGroupsByOwner.end() &&
      it->second.contentKey == contentKey) {
    it->second.state = GuildProgressionGroupPreparationState::Complete;
    it->second.detail = "Raid completed and progression credit recorded.";
  }

  if (raidSessionId) {
    CharacterDatabase.Execute(
        "UPDATE guild_progression_raid_session SET state = 3, endedAt = {} "
        "WHERE id = {} AND state <> 3",
        static_cast<uint32>(GameTime::GetGameTime().count()), raidSessionId);
  }
  RecordBossKill(guild->id, guild->bracket, mapId, bossEntry, contentKey,
                 raidSessionId, true);
  RecordRaidClear(guild->id, guild->bracket, mapId, player->GetInstanceId(),
                  bossEntry, contentKey, raidSessionId);
}

// ---------------------------------------------------------------------------
// Phase 2: roster adoption, role assignment, level sync.
// ---------------------------------------------------------------------------

std::vector<GuildProgressionSlotTarget>
GuildProgressionMgr::ResolveTargetComposition(
    GuildProgressionGuild const &guild) const {
  std::vector<GuildProgressionSlotTarget> result;

  std::string escapedProfileKey = guild.profileKey;
  CharacterDatabase.EscapeString(escapedProfileKey);
  QueryResult slotResult = CharacterDatabase.Query(
      "SELECT role, class, count FROM guild_progression_profile_slot WHERE "
      "profileKey = '{}' AND bracket = {}",
      escapedProfileKey, guild.bracket);

  if (slotResult) {
    do {
      Field *fields = slotResult->Fetch();
      std::string roleStr = fields[0].Get<std::string>();

      GuildProgressionSlotTarget slot;
      if (!GuildProgressionRoleFromString(roleStr, slot.role)) {
        LOG_ERROR("module.wowprogression.guildprogression",
                  "[GuildProgression] profile slot profileKey={} bracket={} "
                  "has unrecognized role '{}'; skipped.",
                  guild.profileKey, guild.bracket, roleStr);
        continue;
      }
      slot.playerClass = fields[1].Get<uint8>();
      slot.count = fields[2].Get<uint32>();
      result.push_back(slot);
    } while (slotResult->NextRow());
  }

  // No custom profile on file for this (profileKey, bracket): fall back to
  // the built-in default rather than filling nothing at all.
  if (result.empty())
    result = DefaultComposition();

  // Invariant (design doc section 31): a normal managed guild has exactly one
  // MainTank, no matter what a hand-edited profile_slot table says.
  for (GuildProgressionSlotTarget &slot : result) {
    if (slot.role == GuildProgressionRole::MainTank && slot.count > 1) {
      LOG_ERROR("module.wowprogression.guildprogression",
                "[GuildProgression] profile profileKey={} bracket={} requested "
                "{} MainTanks; clamped to 1.",
                guild.profileKey, guild.bracket, slot.count);
      slot.count = 1;
    }
  }

  return result;
}

void GuildProgressionMgr::SyncBotLevel(Player *bot, uint32 newLevel) const {
  if (!_config.levelSync || !bot || newLevel < 1 || newLevel > 80)
    return;
  if (bot->GetLevel() == newLevel)
    return;

  // incremental=true is the exact non-destructive path RandomPlayerbotMgr's
  // own IncreaseLevel() uses internally (bot->GiveLevel(level) +
  // InitStatsForLevel(true)) -- it does NOT clear skills/spells/quests the
  // way a full (incremental=false) randomize does, so an adopted member's
  // talents/spell/quest progress survive every sync instead of being reset
  // by it.
  PlayerbotFactory factory(bot, newLevel);
  factory.Randomize(true);

  // v0.4.6: unconditionally re-run gear for the new level, every single
  // sync, not just for the narrow race v0.4.3 originally targeted -- see
  // SyncMemberGear's own header comment for why relying on the incremental
  // pass above to get gear right on its own has repeatedly proven
  // unreliable (v0.4.2 level-only fix, v0.4.3 RandomizeFirst race, and a
  // live-test finding 2026-08-31 of a genuinely bare, freshly-adopted
  // character reaching level 60 with no gear at all after this same
  // incremental call, root cause not fully pinned down from source alone).
  // A dedicated, always-run, always-deterministic gear pass removes the
  // guesswork: no matter which path put a mismatch there, this call always
  // leaves the bot correctly geared for bot->GetLevel() when it returns.
  SyncMemberGear(bot);

  // v0.4.7 (2026-08-31, user-reported: "not sure if this a playerbot
  // bug/feature, but it does not show them having any talents applied"). Root
  // cause confirmed from mod-playerbots source (PlayerbotFactory::Randomize,
  // Bot/Factory/PlayerbotFactory.cpp ~line 694): the incremental
  // Randomize(true) call above ONLY (re)initializes talents when `!incremental
  // || !equipAndSpecPersistence || bot->GetLevel() <
  // equipAndSpecPersistenceLevel`. This server's live playerbots.conf has
  // AiPlayerbot.EquipAndSpecPersistence=1 and EquipAndSpecPersistenceLevel=1
  // (both defaults, confirmed from env/dist/etc/modules/ playerbots.conf) -- so
  // `bot->GetLevel() < 1` is never true for a real character, meaning this
  // incremental sync path NEVER touches talents, at any level, by design (the
  // whole point of EquipAndSpecPersistence is to stop a bot's deliberately-set
  // spec from being clobbered on an ordinary level-up sync). That is correct
  // and desired for a bot that already has a real build -- but a genuinely
  // fresh AddClass-pool character that has NEVER had a talent tree touched
  // simply stays at zero spent points forever, since nothing else in this
  // module's sync path ever calls the one function that assigns them.
  // SyncMemberTalents below is the same "dedicated syncer, not another narrow
  // patch" philosophy as SyncMemberGear (v0.4.6): it only ever acts when the
  // bot genuinely has unspent talent points sitting idle, so it can never
  // clobber a real, already-invested build.
  SyncMemberTalents(bot);

  LOG_INFO(
      "module.wowprogression.guildprogression",
      "[GuildProgression] level-sync {} -> level {} (gear + talents re-synced)",
      bot->GetName(), newLevel);
}

bool GuildProgressionMgr::SyncMemberGear(Player *bot) const {
  if (!bot || !bot->IsAlive()) {
    if (bot)
      LOG_INFO("module.wowprogression.guildprogression",
               "[GuildProgression] gear-sync bot={} state=deferred reason=dead equipped={}",
               bot->GetName(), CountProgressionEquipment(bot));
    return false;
  }

  // v0.4.6: "a dedicated item to level syncer" (user-requested 2026-08-31,
  // after gear repeatedly fell out of sync with level across three different
  // scenarios this session -- v0.4.2's level-only correction, v0.4.3's
  // leftover-high-level-gear race, and a fresh level-1-to-60 sync that left
  // every slot empty with no single narrow cause confirmed from source). Rather
  // than keep patching individual races into SyncBotLevel's own incremental
  // Randomize() pass -- whose gear behavior depends on mod-playerbots' own
  // "only upgrade a slot if the new item beats the old by 20%" incremental
  // gate, `oldItem` history the bot happens to be carrying, and a level-search
  // window scoped to the bot's CURRENT level -- this is one small, dedicated,
  // always-correct function: destroy whatever is currently equipped
  // (PlayerbotFactory::DestroyEquippedGear, public/static, the same helper
  // mod-playerbots' own full-Randomize path uses) and do a full non-incremental
  // InitEquipment pass for the bot's CURRENT level. incremental=false is not
  // gated by "never downgrade" or by comparing against whatever happened to
  // already be equipped -- it fills every eligible slot fresh from that level's
  // real item pool every time, so the result never depends on the bot's gear
  // history. Bag contents, skills, spells, quests, talents, pet, and reputation
  // are all untouched -- this only ever replaces what is equipped on the body.
  uint32 itemQuality = 0;
  bool restoreRaidersThunderfury = false;
  auto guildIdIt = _guildIdByMemberGuid.find(bot->GetGUID().GetCounter());
  if (guildIdIt != _guildIdByMemberGuid.end()) {
    auto membersIt = _membersByGuild.find(guildIdIt->second);
    if (membersIt != _membersByGuild.end()) {
      auto memberIt = std::find_if(
          membersIt->second.begin(), membersIt->second.end(),
          [bot](GuildProgressionMember const &member) {
            return member.characterGuidLow == bot->GetGUID().GetCounter();
          });
      if (memberIt != membersIt->second.end() && memberIt->bracket == 60 &&
          memberIt->gearStage >= 1 && bot->GetLevel() == 60) {
        itemQuality = memberIt->gearStage >= 2 ? ITEM_QUALITY_EPIC
                                              : ITEM_QUALITY_RARE;
        restoreRaidersThunderfury =
            memberIt->role == GuildProgressionRole::MainTank &&
            _rewardClaimsByGuild.find(guildIdIt->second) !=
                _rewardClaimsByGuild.end() &&
            _rewardClaimsByGuild.at(guildIdIt->second).count(
                "raiders-thunderfury");
      }
    }
  }

  // Once equipped, the company feat weapon must never enter the destructive
  // generated-gear replacement path at all. The feat is earned after the
  // level-60 gearing stages it supersedes, so preserving this completed Main
  // Tank loadout is safer than destroying and trying to recreate it in a full
  // bag.
  if (restoreRaidersThunderfury &&
      bot->HasItemCount(RAIDERS_THUNDERFURY_ITEM, 1, true))
    return true;

  PlayerbotFactory::DestroyEquippedGear(bot);
  // An unrestricted level-60 epic pool reaches all the way through Naxxramas and can therefore
  // hand Tier 3 to a roster that has only earned the three-clear Molten Core stage. Keep the
  // varied class/spec selection, but cap that stage at the MC/early-classic raid band. Item level
  // Tier 2 begins at item level 76 in the bundled 3.3.5a world data. Stop immediately below it;
  // this retains varied Molten Core-quality epics while excluding the reported Tier 2 awards.
  uint32 gearScoreLimit = itemQuality == ITEM_QUALITY_EPIC
      ? PlayerbotFactory::CalcMixedGearScore(75, ITEM_QUALITY_EPIC)
      : 0;
  PlayerbotFactory gearFactory(bot, bot->GetLevel(), itemQuality, gearScoreLimit);
  gearFactory.InitEquipment(false);

  uint32 equipped = CountProgressionEquipment(bot);
  if (equipped < 14) {
    // A second independent selection pass fills transient gaps without widening the earned era.
    // It is intentionally performed only after validating the first result.
    PlayerbotFactory retryFactory(bot, bot->GetLevel(), itemQuality,
                                  gearScoreLimit);
    retryFactory.InitEquipment(false);
    equipped = CountProgressionEquipment(bot);
  }

  // The normal full refit deliberately destroys equipped gear. A company feat
  // weapon is durable progression, not a disposable generated loadout, so put
  // it back after any later level/gear reassertion and let Playerbots compare
  // it as an upgrade again.
  if (restoreRaidersThunderfury &&
      !bot->HasItemCount(RAIDERS_THUNDERFURY_ITEM, 1, true) &&
      bot->AddItem(RAIDERS_THUNDERFURY_ITEM, 1)) {
    if (PlayerbotAI *ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot))
      ai->DoSpecificAction("equip upgrade", Event(), true);
  }

  equipped = CountProgressionEquipment(bot);
  bool complete = equipped >= 14;
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] gear-sync bot={} state={} stageQuality={} equipped={}",
           bot->GetName(), complete ? "complete" : "incomplete", itemQuality,
           equipped);
  return complete;
}

void GuildProgressionMgr::SyncMemberTalents(Player *bot) const {
  if (!_config.autoSyncTalents || !bot)
    return;

  // v0.4.7: only ever acts when the bot genuinely has unspent talent points
  // sitting idle -- GetFreeTalentPoints() > 0 means either a brand new
  // character that has never had a talent tree touched at all (the reported
  // case) or a bot that leveled past its last spent point without ever
  // revisiting talents. Either way, this is purely additive: PlayerbotFactory::
  // InitTalentsTree(false, true, false) never resets existing talents
  // (reset=false) and InitTalentsByTemplate/InitTalents only ever spend points
  // still sitting in bot->GetFreeTalentPoints(), so a bot that already has a
  // real, deliberately-built spec (free points already at 0) is left completely
  // untouched -- this can never clobber a real, already-invested build.
  // use_template=true matches the exact same "sensible default build for this
  // class" path mod-playerbots' own full Randomize uses, rather than
  // reinventing spec selection here.
  if (bot->GetFreeTalentPoints() == 0)
    return;

  PlayerbotFactory talentFactory(bot, bot->GetLevel());
  talentFactory.InitTalentsTree(false, true, false);
}

bool GuildProgressionMgr::EnsureTankCombatRole(Player *bot) const {
  if (!bot)
    return false;

  PlayerbotAI *ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
  if (!ai)
    return false;

  // Both checks matter. The spec check makes the role durable across
  // ResetStrategies/login; the strategy check is the exact gate
  // PullRequestAction::Execute applies at pull time.
  if (PlayerbotAI::IsTank(bot, true) && PlayerbotAI::IsTank(bot) &&
      EnsureShieldTankLoadout(bot))
    return true;

  int tankSpecNo = -1;
  switch (bot->getClass()) {
  case ::CLASS_WARRIOR:
    tankSpecNo = 2;
    break; // Protection
  case ::CLASS_PALADIN:
    tankSpecNo = 1;
    break; // Protection
  case ::CLASS_DEATH_KNIGHT:
    tankSpecNo = 0;
    break; // Blood
  case ::CLASS_DRUID:
    tankSpecNo = 1;
    break; // Feral; tank gear + bear strategy
  default:
    break;
  }

  if (tankSpecNo < 0)
  {
    LOG_ERROR("module.wowprogression.guildprogression",
              "[GuildProgression] main-tank-role state=rejected bot={} "
              "class={} reason=class-cannot-tank",
              bot->GetName(), bot->getClass());
    return false;
  }

  uint8 oldSpecTab = AiFactory::GetPlayerSpecTab(bot);
  PlayerbotFactory::InitTalentsBySpecNo(bot, tankSpecNo, true);
  SyncMemberGear(bot);
  ai->ResetStrategies(false);

  bool loadoutReady = EnsureShieldTankLoadout(bot);
  bool ready = PlayerbotAI::IsTank(bot, true) && PlayerbotAI::IsTank(bot) &&
               loadoutReady;
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] main-tank-role state={} bot={} class={} "
           "oldSpecTab={} tankSpecTab={} "
           "offhand={} liveTankStrategy={}",
           ready ? "prepared" : "rejected", bot->GetName(), bot->getClass(),
           oldSpecTab, AiFactory::GetPlayerSpecTab(bot),
           bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND)
               ? "equipped"
               : "empty",
           PlayerbotAI::IsTank(bot));
  return ready;
}

bool GuildProgressionMgr::EnsureShieldTankLoadout(Player *bot) const
{
  if (!bot || (bot->getClass() != ::CLASS_WARRIOR &&
               bot->getClass() != ::CLASS_PALADIN))
    return true;

  // The guaranteed pieces below are the level-60 progression loadout. Lower
  // brackets keep Playerbots' own level-appropriate equipment selection.
  if (bot->GetLevel() < 60)
    return true;

  Item *mainHand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,
                                     EQUIPMENT_SLOT_MAINHAND);
  Item *offHand = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,
                                    EQUIPMENT_SLOT_OFFHAND);
  auto isOneHand = [](Item const *item)
  {
    if (!item)
      return false;
    uint32 type = item->GetTemplate()->InventoryType;
    return type == INVTYPE_WEAPON || type == INVTYPE_WEAPONMAINHAND;
  };
  auto isShield = [](Item const *item)
  {
    return item && item->GetTemplate()->InventoryType == INVTYPE_SHIELD;
  };

  bool mainHandReady = isOneHand(mainHand);
  bool offHandReady = isShield(offHand);
  if (mainHandReady && offHandReady)
    return true;

  uint32 gearStage = 0;
  auto guildIdIt = _guildIdByMemberGuid.find(bot->GetGUID().GetCounter());
  if (guildIdIt != _guildIdByMemberGuid.end())
  {
    auto membersIt = _membersByGuild.find(guildIdIt->second);
    if (membersIt != _membersByGuild.end())
    {
      auto memberIt = std::find_if(
          membersIt->second.begin(), membersIt->second.end(),
          [bot](GuildProgressionMember const &member) {
            return member.characterGuidLow == bot->GetGUID().GetCounter();
          });
      if (memberIt != membersIt->second.end())
        gearStage = memberIt->gearStage;
    }
  }

  // Real vanilla level-60 tank pieces from the bundled world data. A valid
  // existing one-hand weapon is retained, including Raider's Thunderfury.
  uint32 weaponEntry = gearStage >= 2 ? 18348 : 15806; // Quel'Serrar / Mirah's Song
  uint32 shieldEntry = gearStage >= 2 ? 17066 : 12602; // Drillborer Disk / Draconian Deflector

  auto storeEquipped = [bot](uint8 slot)
  {
    Item *item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
    if (!item)
      return true;

    WorldPacket packet(CMSG_AUTOSTORE_BAG_ITEM, 3);
    packet << item->GetBagSlot() << item->GetSlot() << uint8(NULL_BAG);
    WorldPackets::Item::AutoStoreBagItem autoStore(std::move(packet));
    autoStore.Read();
    bot->GetSession()->HandleAutoStoreBagItemOpcode(autoStore);
    return bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) == nullptr;
  };
  auto equip = [bot](uint8 slot, uint32 itemEntry)
  {
    uint16 destination = 0;
    if (bot->CanEquipNewItem(slot, destination, itemEntry, false) !=
        EQUIP_ERR_OK)
      return false;
    return bot->EquipNewItem(destination, itemEntry, true) != nullptr;
  };

  if (!mainHandReady && storeEquipped(EQUIPMENT_SLOT_MAINHAND))
    mainHandReady = equip(EQUIPMENT_SLOT_MAINHAND, weaponEntry);
  if (!offHandReady && storeEquipped(EQUIPMENT_SLOT_OFFHAND))
    offHandReady = equip(EQUIPMENT_SLOT_OFFHAND, shieldEntry);
  bot->AutoUnequipOffhandIfNeed();

  // Re-read the physical slots because AutoUnequipOffhandIfNeed is authoritative.
  mainHandReady = isOneHand(bot->GetItemByPos(INVENTORY_SLOT_BAG_0,
                                              EQUIPMENT_SLOT_MAINHAND));
  offHandReady = isShield(bot->GetItemByPos(INVENTORY_SLOT_BAG_0,
                                            EQUIPMENT_SLOT_OFFHAND));
  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] shield-tank-loadout state={} bot={} stage={} "
           "weaponEntry={} shieldEntry={}",
           mainHandReady && offHandReady ? "prepared" : "rejected",
           bot->GetName(), gearStage, weaponEntry, shieldEntry);
  return mainHandReady && offHandReady;
}

void GuildProgressionMgr::GrantAutonomousStrategies(Player *bot) const {
  if (!_config.autoGrantAutonomy || !bot)
    return;

  PlayerbotAI *ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
  if (!ai)
    return;

  // v0.4.7 (2026-08-31, user-requested TOP PRIORITY: "always idle they never
  // play regardless of level"). Root cause confirmed from mod-playerbots source
  // (Bot/Factory/AiFactory.cpp, AiFactory::AddDefaultNonCombatStrategies, lines
  // ~591-631): the strategies that actually drive a bot to wander/grind/quest
  // on its own -- "grind", plus whichever of "new rpg"/ "rpg"/"move random" the
  // server's playerbots.conf prefers -- are ONLY added to a bot's non-combat
  // strategy engine when RandomPlayerbotMgr::IsRandomBot(player) is true at the
  // exact moment ResetStrategies() runs (every login, via
  // PlayerbotMgr::OnBotLoginInternal -> SetMaster + ResetStrategies -- the SAME
  // call path this module's own roster bots go through). IsRandomBot() checks
  // membership in RandomPlayerbotMgr's PRIVATE currentBots set
  // -- and a roster bot logged in through the public AddPlayerBot(guid, 0)
  // entry point (this module's own BringMemberOnline, v0.3.5) is never inserted
  // into it (the same underlying fact v0.3.7 already used to explain why
  // ProcessBot itself had to be called externally). So IsRandomBot() is false
  // for every roster bot for its entire online life, and the WHOLE
  // autonomous-wander strategy block is silently skipped at strategy-BUILD time
  // -- not delayed, not throttled by a cooldown, simply never added in the
  // first place. That is why the report is "always idle regardless of level,"
  // 100% reproducible, not a soak-time artifact: ProcessBot's own
  // Randomize()/RandomTeleportForLevel() (and this module's own v0.3.9
  // force-travel workaround) can reroll a bot's gear or reposition it, but
  // nothing in the bot's OWN strategy engine ever decides to walk anywhere or
  // fight anything unprompted, because the strategy that makes that decision
  // was never added. This matches the live observation exactly: combat/utility
  // strategies (felhunter/self-soulstone/food/buff/etc., added unconditionally
  // to every bot regardless of IsRandomBot -- confirmed from the same source
  // function) DID fire ("made soulstones and healthstones and drank up so it
  // was active"), while wandering/questing never did.
  //
  // Fix, entirely within this module, no mod-playerbots/core changes: grant the
  // SAME strategies an ambient random bot would have gotten, using the same
  // public PlayerbotAI::ChangeStrategy API this project already relies on
  // elsewhere for exactly this kind of on-the-fly strategy toggle (Raid
  // Leader's SetMainTankFollowSuppressed). Engine::addStrategy (which
  // ChangeStrategy's "+name" syntax calls) removes-then-re-adds by name into a
  // std::map keyed on strategy name, so calling this every idle-roster sweep
  // pass on an already-granted bot is a safe, cheap no-op -- required because
  // ResetStrategies() rebuilds a bot's ENTIRE strategy set from scratch on
  // every login/relog, silently wiping anything granted here, the same reason
  // SyncBotLevel/SyncMemberGear are re-asserted every sweep rather than once.
  ai->ChangeStrategy("+grind", BOT_STATE_NON_COMBAT);

  // Mirrors AiFactory::AddDefaultNonCombatStrategies' own branch exactly
  // (enableNewRpgStrategy > autoDoQuests > move-random fallback), so a roster
  // bot's actual wander/quest-pursuit style matches this server's real
  // playerbots.conf tuning instead of guessing one fixed style.
  if (sPlayerbotAIConfig.enableNewRpgStrategy)
    ai->ChangeStrategy("+new rpg", BOT_STATE_NON_COMBAT);
  else if (sPlayerbotAIConfig.autoDoQuests)
    ai->ChangeStrategy("+rpg", BOT_STATE_NON_COMBAT);
  else
    ai->ChangeStrategy("+move random", BOT_STATE_NON_COMBAT);
}

void GuildProgressionMgr::RevokeAutonomousStrategies(Player *bot) const {
  if (!bot)
    return;

  PlayerbotAI *ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
  if (!ai)
    return;

  // v0.4.7: the moment a roster bot is grouped (invited into a raid, picked up
  // by Raid Leader), pull the autonomous-wander strategies
  // GrantAutonomousStrategies added back out -- mirrors how mod-playerbots' own
  // IsRandomBot()-gated split is intended to work (autonomous wander for
  // ungrouped bots, cooperative follow/combat-assist for grouped ones). Without
  // this, a previously-autonomous roster bot invited into a group could keep
  // trying to wander off toward its own grind/rpg target instead of following
  // the group leader or obeying Raid Leader's own movement control -- exactly
  // the kind of "fighting two masters" bug class this project has hit before
  // (v0.4.4/v0.4.7 of Raid Leader, follow-suppression). Idempotent --
  // "-name" on a strategy that isn't present is a harmless no-op
  // (Engine::removeStrategy just returns false if the name isn't in its map).
  ai->ChangeStrategy("-grind", BOT_STATE_NON_COMBAT);
  ai->ChangeStrategy("-new rpg", BOT_STATE_NON_COMBAT);
  ai->ChangeStrategy("-rpg", BOT_STATE_NON_COMBAT);
  ai->ChangeStrategy("-move random", BOT_STATE_NON_COMBAT);
}

bool GuildProgressionMgr::BringMemberOnline(Player *owner,
                                            uint32 characterGuidLow,
                                            std::string const &name) const {
  if (characterGuidLow == 0)
    return false;

  ObjectGuid guid(HighGuid::Player, characterGuidLow);
  if (ObjectAccessor::FindConnectedPlayer(guid))
    return false; // already online -- nothing to do

  // v0.3.5: RandomPlayerbotMgr::AddPlayerBot(guid, 0) -- the real, public login
  // entry point ".playerbot add" itself calls internally
  // (PlayerbotHolder::AddPlayerBot), with masterAccountId=0. That's the
  // documented "isRndbot" path: the character logs in as an ordinary autonomous
  // world character, never registered to any master's PlayerbotMgr, never
  // grouped, never moved, and (confirmed from
  // RandomPlayerbotMgr::OnBotLoginInternal) with no gear/level side effects.
  // See the header comment above for why this replaced routing through the real
  // ".playerbot add <name>" chat command -- that path made every adopted member
  // into the owner's personal controlled companion, which is not what a
  // persistent guild roster needs.
  RandomPlayerbotMgr::instance().AddPlayerBot(guid, 0);

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] bring-online owner={} bot={} guid={} "
           "(autonomous login, unmastered)",
           owner ? owner->GetName() : "?", name, characterGuidLow);

  return true;
}

bool GuildProgressionMgr::LoginOfflineRoster(Player *owner,
                                             uint32 requestedCount,
                                             std::string *resultMessage,
                                             uint32 *outLoggedIn) {
  if (outLoggedIn)
    *outLoggedIn = 0;

  if (!_config.enable) {
    if (resultMessage)
      *resultMessage = "GuildProgression.Enable is disabled in config.";
    return false;
  }
  if (!owner || !owner->GetSession()) {
    if (resultMessage)
      *resultMessage = "No valid player.";
    return false;
  }

  auto ownerIt = _guildIdByOwner.find(owner->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end()) {
    if (resultMessage)
      *resultMessage = "You don't own a managed progression guild yet. Use "
                       ".guildprog create first.";
    return false;
  }

  uint32 loggedIn = 0;
  uint32 alreadyOnline = 0;
  for (GuildProgressionMember const &member : GetMembers(ownerIt->second)) {
    if (requestedCount && loggedIn >= requestedCount)
      break;

    ObjectGuid guid(HighGuid::Player, member.characterGuidLow);
    if (ObjectAccessor::FindConnectedPlayer(guid)) {
      ++alreadyOnline;
      continue;
    }

    if (BringMemberOnline(owner, member.characterGuidLow, member.name))
      ++loggedIn;
  }

  if (outLoggedIn)
    *outLoggedIn = loggedIn;

  if (resultMessage)
    *resultMessage = "Logged in " + std::to_string(loggedIn) +
                     " roster member(s) (" + std::to_string(alreadyOnline) +
                     " were already online). Leveling/gear sync applies as "
                     "each one finishes logging in.";
  return true;
}

bool GuildProgressionMgr::AdoptMember(GuildProgressionGuild &guild,
                                      uint32 characterGuidLow,
                                      std::string const &name, uint8 race,
                                      uint8 playerClass,
                                      GuildProgressionRole role) {
  Guild *realGuild = sGuildMgr->GetGuildById(guild.realGuildId);
  if (!realGuild) {
    LOG_ERROR("module.wowprogression.guildprogression",
              "[GuildProgression] adopt-failed managedGuildId={} "
              "characterGuid={}: real guild {} not found.",
              guild.id, characterGuidLow, guild.realGuildId);
    return false;
  }

  ObjectGuid guid(HighGuid::Player, characterGuidLow);
  if (!realGuild->AddMember(guid)) {
    // AddMember itself refuses a character that's already guilded (or
    // already signed another petition) -- exactly the "never steal a
    // character out from under something else" behavior this module wants,
    // for free, from a real, already-proven AzerothCore code path.
    LOG_ERROR("module.wowprogression.guildprogression",
              "[GuildProgression] adopt-failed managedGuildId={} "
              "characterGuid={} name={}: real-guild AddMember rejected.",
              guild.id, characterGuidLow, name);
    return false;
  }

  GuildProgressionMember member;
  member.managedGuildId = guild.id;
  member.characterGuidLow = characterGuidLow;
  member.name = name;
  member.race = race;
  member.playerClass = playerClass;
  member.role = role;
  member.rosterState = GuildProgressionRosterState::Active;
  member.bracket = guild.bracket;
  member.gearStage = 0;
  member.joinedAt = static_cast<uint32>(GameTime::GetGameTime().count());

  std::string escapedName = member.name;
  CharacterDatabase.EscapeString(escapedName);
  CharacterDatabase.Execute(
      "INSERT INTO guild_progression_member "
      "(managedGuildId, characterGuid, name, race, class, role, rosterState, "
      "bracket, gearStage, joinedAt, notes) "
      "VALUES ({}, {}, '{}', {}, {}, '{}', {}, {}, {}, {}, '')",
      member.managedGuildId, member.characterGuidLow, escapedName, member.race,
      member.playerClass, GuildProgressionRoleToString(member.role),
      static_cast<uint8>(member.rosterState), member.bracket, member.gearStage,
      member.joinedAt);

  _guildIdByMemberGuid[member.characterGuidLow] = guild.id;
  _membersByGuild[guild.id].push_back(member);

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] roster-member-bound managedGuildId={} "
           "characterGuid={} name={} class={} role={}",
           guild.id, characterGuidLow, name, playerClass,
           GuildProgressionRoleToString(role));

  // v0.3.2: adoption alone never puts a character into the world --
  // AddClass-pool accounts are deliberately exempt from RandomPlayerbotMgr's
  // own automatic login/churn cycle (see the account query in FillRoster
  // above), which is exactly what makes their identity stable, but it also
  // means nothing else will ever log them in. Bring the newly adopted bot
  // online now (v0.3.5: BringMemberOnline no longer needs a live owner session
  // -- it logs the bot in as an unmastered autonomous character, not the
  // owner's controlled companion
  // -- `owner` here is only used for the log line and may be null). This login
  // is async, so it will not usually be reflected by the FindConnectedPlayer()
  // check in the level-sync block right below -- OnMemberLogin (PlayerScript
  // hook) is what actually applies the sync once the login completes a moment
  // later.
  if (_config.autoLoginOnAdopt && !ObjectAccessor::FindConnectedPlayer(guid)) {
    ObjectGuid ownerGuid(HighGuid::Player, guild.ownerGuidLow);
    Player *owner = ObjectAccessor::FindConnectedPlayer(ownerGuid);
    BringMemberOnline(owner, characterGuidLow, name);
  }

  // Bind-time level sync: if this bot happens to already be online (e.g.
  // still active in ordinary Playerbots life when adopted), snap it to the
  // owner's current level right away rather than leaving it stale until the
  // owner's next level-up fires OnOwnerLevelChanged.
  if (_config.levelSync) {
    if (Player *bot = ObjectAccessor::FindConnectedPlayer(guid)) {
      ObjectGuid ownerGuid(HighGuid::Player, guild.ownerGuidLow);
      Player *owner = ObjectAccessor::FindConnectedPlayer(ownerGuid);
      uint32 targetLevel =
          owner ? owner->GetLevel() : NominalBracketLevel(guild.bracket);
      SyncBotLevel(bot, targetLevel);
    }
  }

  return true;
}

bool GuildProgressionMgr::FillRoster(Player *owner, uint32 requestedCount,
                                     std::string *resultMessage) {
  if (!_config.enable) {
    if (resultMessage)
      *resultMessage = "GuildProgression.Enable is disabled in config.";
    return false;
  }
  if (!owner) {
    if (resultMessage)
      *resultMessage = "No valid player.";
    return false;
  }

  auto ownerIt = _guildIdByOwner.find(owner->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end()) {
    if (resultMessage)
      *resultMessage = "You don't own a managed progression guild yet. Use "
                       ".guildprog create first.";
    return false;
  }

  auto guildIt = _guilds.find(ownerIt->second);
  if (guildIt == _guilds.end()) {
    if (resultMessage)
      *resultMessage = "Internal error: managed guild record missing.";
    return false;
  }
  GuildProgressionGuild &guild = guildIt->second;
  if (guild.state != GuildProgressionGuildState::Active) {
    if (resultMessage)
      *resultMessage = "This managed guild is disbanded.";
    return false;
  }

  std::vector<GuildProgressionSlotTarget> target =
      ResolveTargetComposition(guild);
  uint32 targetRosterSize = 0;
  for (GuildProgressionSlotTarget const &slot : target)
    targetRosterSize += slot.count;
  uint32 existingRosterSize = static_cast<uint32>(GetMembers(guild.id).size());
  uint32 maximumAdoptions = existingRosterSize < targetRosterSize
                                ? targetRosterSize - existingRosterSize
                                : 0;
  if (requestedCount)
    maximumAdoptions = std::min(maximumAdoptions, requestedCount);

  // How many of each (role, class) this guild already has bound.
  std::map<std::pair<GuildProgressionRole, uint8>, uint32> haveCounts;
  for (GuildProgressionMember const &member : GetMembers(guild.id))
    ++haveCounts[{member.role, member.playerClass}];

  // Every character GUID already bound to ANY managed roster, anywhere --
  // never adopt one twice, and never steal another guild's member out from
  // under it even though AddMember would independently refuse that too.
  std::set<uint32> boundGuids;
  for (auto const &kv : _guildIdByMemberGuid)
    boundGuids.insert(kv.first);

  // Eligible source accounts: the AddClass pool (playerbots_account_type
  // account_type=2, see RandomPlayerbotMgr::AssignAccountTypes). Unlike the
  // ordinary random-bot pool, AddClass accounts are NOT subject to
  // RandomPlayerbotMgr's periodic online/offline churn or random re-leveling
  // -- exactly the stability Phase 2 needs. A roster member's identity and
  // level must only ever change because THIS module changed it, never
  // because the ambient random-bot system did.
  std::vector<uint32> eligibleAccountIds;
  QueryResult accResult =
      LoginDatabase.Query("SELECT id FROM account WHERE username LIKE '{}%%'",
                          sPlayerbotAIConfig.randomBotAccountPrefix.c_str());
  if (accResult) {
    do {
      uint32 accountId = accResult->Fetch()[0].Get<uint32>();
      if (sRandomPlayerbotMgr.IsAccountType(accountId, 2))
        eligibleAccountIds.push_back(accountId);
    } while (accResult->NextRow());
  }

  if (eligibleAccountIds.empty()) {
    if (resultMessage)
      *resultMessage =
          "No AddClass-pool bot accounts are available to adopt from. Raise "
          "AiPlayerbot.AddClassAccountPoolSize in mod_playerbots.conf and "
          "restart the worldserver, then try again.";
    return false;
  }

  std::string accountList;
  for (size_t i = 0; i < eligibleAccountIds.size(); ++i) {
    if (i)
      accountList += ",";
    accountList += std::to_string(eligibleAccountIds[i]);
  }

  bool isAllianceGuild = guild.faction == 0; // TEAM_ALLIANCE == 0
  uint32 adopted = 0;
  std::vector<std::string> shortfalls;

  for (GuildProgressionSlotTarget const &slot : target) {
    if (adopted >= maximumAdoptions)
      break;

    uint32 have = haveCounts[{slot.role, slot.playerClass}];
    if (have >= slot.count)
      continue;
    uint32 needed = slot.count - have;
    needed = std::min(needed, maximumAdoptions - adopted);

    // No race filter in SQL -- IsAllianceRace() below is the single source
    // of truth for the Alliance/Horde race split, reused from
    // RandomPlayerbotMgr rather than a second hard-coded copy in a query
    // string. Offline candidates only: an online bot mid-autonomous-activity
    // is not force-adopted out from under itself (see the "Guild Ready"
    // recall-layer note captured in the design doc for the future fix).
    //
    // v0.4.4: ORDER BY level ASC, was DESC. Live-test finding 2026-08-31: a
    // brand new character founding their first guild at level 1 got adopted
    // members that were level 1 in body (SyncBotLevel/the v0.4.3 gear fix both
    // correctly took hold) but still had a fully-learned spellbook, a Felhunter
    // pet (a level-30+ warlock ability), and earned achievements from a PRIOR
    // life as a highly-leveled AddClass-pool bot -- the exact same "incremental
    // Randomize never downgrades" pattern v0.4.3 fixed for gear, but showing up
    // in InitClassSpells/InitPet/character_achievement instead, none of which
    // this module can safely strip back down (spells/pet have no public
    // "unlearn" API used anywhere else in this codebase, and achievements are a
    // permanent Blizzard-side record with no supported revoke path -- forcibly
    // deleting `character_achievement` rows would be data-layer surgery well
    // outside this module's scope). The old `ORDER BY level DESC` was itself
    // the root cause: with the AddClass pool shared and reused across every
    // guild this server has ever created (this session alone has made ~12 test
    // guilds), it deliberately picked the MOST-leveled available characters
    // first, which is exactly backwards for a fresh low-level guild --
    // SyncBotLevel can then only ever be asked to sync DOWNWARD, the one
    // direction mod-playerbots' own incremental Randomize does not fully
    // support. Syncing UPWARD (a low-level pool character being raised to match
    // a higher-level owner) is the well-tested, already-confirmed-working
    // direction ("level sync works tho, im 60 they are 60"). Ordering by level
    // ASCENDING instead means adoption always prefers the LEAST-developed
    // available candidate, so the sync this module performs afterward is
    // structurally biased toward "up" rather than "down" for every future
    // guild, not just this one. This does NOT retroactively clean up an
    // already-adopted over-leveled member on an existing test guild -- there is
    // still no disband/reclaim command (tracked as a known gap in
    // project-status.md); the fix only changes which characters get chosen on
    // the NEXT
    // `.guildprog fill`.
    QueryResult candResult =
        CharacterDatabase.Query("SELECT guid, name, race FROM characters WHERE "
                                "account IN ({}) AND class = {} AND online = 0 "
                                "ORDER BY level ASC",
                                accountList, slot.playerClass);

    uint32 filledThisSlot = 0;
    if (candResult) {
      do {
        if (filledThisSlot >= needed)
          break;

        Field *fields = candResult->Fetch();
        uint32 guidLow = fields[0].Get<uint32>();
        std::string name = fields[1].Get<std::string>();
        uint8 race = fields[2].Get<uint8>();

        if (boundGuids.count(guidLow))
          continue;
        if (IsAllianceRace(race) != isAllianceGuild)
          continue;

        if (AdoptMember(guild, guidLow, name, race, slot.playerClass,
                        slot.role)) {
          boundGuids.insert(guidLow);
          ++haveCounts[{slot.role, slot.playerClass}];
          ++adopted;
          ++filledThisSlot;
        }
      } while (candResult->NextRow());
    }

    if (filledThisSlot < needed) {
      shortfalls.push_back(
          std::string(GuildProgressionRoleToString(slot.role)) + " class " +
          std::to_string(slot.playerClass) + " (" +
          std::to_string(needed - filledThisSlot) + " short)");
    }
  }

  // A shared AddClass pool can exhaust one exact class/faction combination after several test
  // guilds even while plenty of same-faction characters capable of the requested job remain. A
  // second pass fills those holes by role compatibility; it never crosses faction, steals a bound
  // character, introduces Death Knights early, or changes the configured roster size.
  std::vector<uint32> remaining(target.size(), 0);
  for (size_t index = 0; index < target.size(); ++index) {
    GuildProgressionSlotTarget const &slot = target[index];
    uint32 have = haveCounts[{slot.role, slot.playerClass}];
    remaining[index] = have < slot.count ? slot.count - have : 0;
  }
  auto canFillRole = [](uint8 playerClass, GuildProgressionRole role) {
    switch (role) {
    case GuildProgressionRole::MainTank:
    case GuildProgressionRole::Tank:
      return playerClass == ::CLASS_WARRIOR || playerClass == ::CLASS_PALADIN ||
             playerClass == ::CLASS_DRUID;
    case GuildProgressionRole::Healer:
      return playerClass == ::CLASS_PRIEST || playerClass == ::CLASS_PALADIN ||
             playerClass == ::CLASS_DRUID || playerClass == ::CLASS_SHAMAN;
    case GuildProgressionRole::RangedDamage:
      return playerClass == ::CLASS_MAGE || playerClass == ::CLASS_WARLOCK ||
             playerClass == ::CLASS_HUNTER || playerClass == ::CLASS_DRUID ||
             playerClass == ::CLASS_SHAMAN || playerClass == ::CLASS_PRIEST;
    case GuildProgressionRole::MeleeDamage:
      return playerClass == ::CLASS_WARRIOR || playerClass == ::CLASS_ROGUE ||
             playerClass == ::CLASS_PALADIN || playerClass == ::CLASS_SHAMAN ||
             playerClass == ::CLASS_DRUID;
    }
    return false;
  };

  bool needsCompatibilityFill =
      std::any_of(remaining.begin(), remaining.end(), [](uint32 count) { return count > 0; });
  if (needsCompatibilityFill && adopted < maximumAdoptions) {
    QueryResult fallbackResult = CharacterDatabase.Query(
        "SELECT guid, name, race, class FROM characters WHERE account IN ({}) "
        "AND online = 0 ORDER BY level ASC, guid ASC", accountList);
    if (fallbackResult) {
      do {
        if (adopted >= maximumAdoptions)
          break;
        Field *fields = fallbackResult->Fetch();
        uint32 guidLow = fields[0].Get<uint32>();
        std::string name = fields[1].Get<std::string>();
        uint8 race = fields[2].Get<uint8>();
        uint8 playerClass = fields[3].Get<uint8>();
        if (playerClass == ::CLASS_DEATH_KNIGHT || boundGuids.count(guidLow) ||
            IsAllianceRace(race) != isAllianceGuild)
          continue;

        for (size_t index = 0; index < target.size(); ++index) {
          if (!remaining[index] || !canFillRole(playerClass, target[index].role))
            continue;
          if (AdoptMember(guild, guidLow, name, race, playerClass, target[index].role)) {
            boundGuids.insert(guidLow);
            ++haveCounts[{target[index].role, playerClass}];
            --remaining[index];
            ++adopted;
            LOG_INFO("module.wowprogression.guildprogression",
                     "[GuildProgression] compatibility-fill guild={} name={} class={} "
                     "replacedClass={} role={}",
                     guild.id, name, playerClass, target[index].playerClass,
                     GuildProgressionRoleToString(target[index].role));
          }
          break;
        }
      } while (fallbackResult->NextRow());
    }
  }

  shortfalls.clear();
  if (existingRosterSize + adopted < targetRosterSize)
    for (size_t index = 0; index < target.size(); ++index)
      if (remaining[index])
        shortfalls.push_back(
            std::string(GuildProgressionRoleToString(target[index].role)) +
            " class " + std::to_string(target[index].playerClass) + " (" +
            std::to_string(remaining[index]) + " short)");

  if (resultMessage) {
    *resultMessage =
        "Adopted " + std::to_string(adopted) + " member(s). Roster now has " +
        std::to_string(GetMembers(guild.id).size()) + " member(s).";
    if (!shortfalls.empty()) {
      *resultMessage += " Still short -- ";
      for (size_t i = 0; i < shortfalls.size(); ++i) {
        if (i)
          *resultMessage += ", ";
        *resultMessage += shortfalls[i];
      }
      *resultMessage += ". No eligible AddClass-pool character of that "
                        "class/faction was available; "
                        "raise AiPlayerbot.AddClassAccountPoolSize or create "
                        "more characters on those accounts, then run "
                        ".guildprog fill again to top up.";
    }
  }

  guild.updatedAt = static_cast<uint32>(GameTime::GetGameTime().count());
  return true;
}

bool GuildProgressionMgr::SetMemberRole(Player *owner,
                                        std::string const &memberName,
                                        GuildProgressionRole role,
                                        std::string *error) {
  if (!owner) {
    if (error)
      *error = "No valid player.";
    return false;
  }

  auto ownerIt = _guildIdByOwner.find(owner->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end()) {
    if (error)
      *error = "You don't own a managed progression guild.";
    return false;
  }
  uint32 guildId = ownerIt->second;

  auto membersIt = _membersByGuild.find(guildId);
  if (membersIt == _membersByGuild.end() || membersIt->second.empty()) {
    if (error)
      *error =
          "This guild has no roster members yet. Use .guildprog fill first.";
    return false;
  }

  GuildProgressionMember *target = nullptr;
  GuildProgressionMember *previousMainTank = nullptr;
  for (GuildProgressionMember &member : membersIt->second) {
    if (member.name == memberName)
      target = &member;
    if (role == GuildProgressionRole::MainTank &&
        member.role == GuildProgressionRole::MainTank)
      previousMainTank = &member;
  }

  if (!target) {
    if (error)
      *error = "No roster member named '" + memberName + "' in your guild.";
    return false;
  }

  if (role == GuildProgressionRole::MainTank && previousMainTank &&
      previousMainTank != target) {
    // Invariant (design doc section 31): exactly one MainTank. Reassigning
    // it demotes the previous one to Tank instead of creating a second.
    previousMainTank->role = GuildProgressionRole::Tank;
    CharacterDatabase.Execute(
        "UPDATE guild_progression_member SET role = '{}' WHERE characterGuid = "
        "{}",
        GuildProgressionRoleToString(previousMainTank->role),
        previousMainTank->characterGuidLow);
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] main-tank-demoted managedGuildId={} name={} "
             "-> Tank (replaced by {})",
             guildId, previousMainTank->name, memberName);
  }

  target->role = role;
  CharacterDatabase.Execute("UPDATE guild_progression_member SET role = '{}' "
                            "WHERE characterGuid = {}",
                            GuildProgressionRoleToString(role),
                            target->characterGuidLow);

  LOG_INFO("module.wowprogression.guildprogression",
           "[GuildProgression] role-set managedGuildId={} name={} role={}",
           guildId, memberName, GuildProgressionRoleToString(role));

  if (error)
    error->clear();
  return true;
}

void GuildProgressionMgr::PrintRoster(Player *player) const {
  if (!player)
    return;
  ChatHandler handler(player->GetSession());

  GuildProgressionGuild const *guild =
      GetGuildByOwner(player->GetGUID().GetCounter());
  if (!guild) {
    handler.SendSysMessage("No managed progression guild bound to you.");
    return;
  }

  std::vector<GuildProgressionMember> const &members = GetMembers(guild->id);
  if (members.empty()) {
    handler.SendSysMessage(
        "Roster is empty. Use .guildprog fill to adopt eligible bots.");
    return;
  }

  handler.PSendSysMessage("Roster for {} ({} member(s)):", guild->name,
                          members.size());
  for (GuildProgressionMember const &member : members) {
    handler.PSendSysMessage(
        "  {} - class {} - {} - {}", member.name, member.playerClass,
        GuildProgressionRoleToString(member.role),
        member.rosterState == GuildProgressionRosterState::Active  ? "active"
        : member.rosterState == GuildProgressionRosterState::Bench ? "bench"
                                                                   : "veteran");
  }
}

void GuildProgressionMgr::OnOwnerLevelChanged(Player *player,
                                              uint8 /*oldLevel*/) {
  if (!_config.enable || !_config.levelSync || !player)
    return;

  auto ownerIt = _guildIdByOwner.find(player->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end())
    return; // this player doesn't own a managed guild; nothing to sync

  uint32 newLevel = player->GetLevel();
  for (GuildProgressionMember const &member : GetMembers(ownerIt->second)) {
    ObjectGuid guid(HighGuid::Player, member.characterGuidLow);
    if (Player *bot = ObjectAccessor::FindConnectedPlayer(guid))
      SyncBotLevel(bot, newLevel);
    // Offline members are caught up by OnMemberLogin when they next log in --
    // never lost, never silently skipped, just deferred.
  }
}

void GuildProgressionMgr::OnMemberLogin(Player *bot) {
  if (!_config.enable || !bot)
    return;

  auto memberGuildIt = _guildIdByMemberGuid.find(bot->GetGUID().GetCounter());
  if (memberGuildIt == _guildIdByMemberGuid.end())
    return; // not a bound roster member

  auto guildIt = _guilds.find(memberGuildIt->second);
  if (guildIt == _guilds.end())
    return;
  GuildProgressionGuild const &guild = guildIt->second;

  ObjectGuid ownerGuid(HighGuid::Player, guild.ownerGuidLow);
  Player *owner = ObjectAccessor::FindConnectedPlayer(ownerGuid);
  uint32 targetLevel =
      owner ? owner->GetLevel() : NominalBracketLevel(guild.bracket);
  if (_config.levelSync)
    SyncBotLevel(bot, targetLevel);

  if (bot->GetLevel() == guild.bracket) {
    uint32 earnedGearStage = GetEarnedGearStage(guild.id, guild.bracket);
    auto membersIt = _membersByGuild.find(guild.id);
    if (membersIt != _membersByGuild.end()) {
      auto memberIt = std::find_if(
          membersIt->second.begin(), membersIt->second.end(),
          [bot](GuildProgressionMember const &member) {
            return member.characterGuidLow == bot->GetGUID().GetCounter();
          });
      if (memberIt != membersIt->second.end() &&
          (memberIt->gearStage < earnedGearStage ||
           HasIncompleteProgressionGear(bot) ||
           HasOutOfEraProgressionGear(bot, earnedGearStage))) {
        uint32 oldGearStage = memberIt->gearStage;
        memberIt->gearStage = std::max(memberIt->gearStage, earnedGearStage);
        if (SyncMemberGear(bot) && oldGearStage < earnedGearStage) {
          CharacterDatabase.Execute(
              "UPDATE guild_progression_member SET gearStage = {} WHERE "
              "characterGuid = {} AND gearStage < {}",
              earnedGearStage, memberIt->characterGuidLow, earnedGearStage);
        } else if (CountProgressionEquipment(bot) < 14) {
          memberIt->gearStage = oldGearStage;
        }
      }
    }
  }

  // A feat weapon is intentionally delivered only while the persistent Main
  // Tank is online, so Playerbots can equip it immediately instead of leaving
  // a legendary attachment dormant in an unattended bot mailbox.
  EvaluateRaidRewards(guild, "mc", GetRaidClearCount(guild.id, "mc"));
}

void GuildProgressionMgr::OnPlayerFirstLogin(Player *player) const {
  if (!_config.enable || !_config.allProfessionsOnFirstLogin || !player)
    return;

  // All primary professions plus the three secondary professions available in
  // Wrath 3.3.5a. Directly learning the first rank is supported by Player::
  // learnSpell even after the normal two-profession counter reaches zero; the
  // spell's own skill-step effect creates the corresponding skill line.
  constexpr std::array<uint32, 14> professionStarterSpells = {{
      2259,
      2018,
      2550,
      7411,
      4036,
      3273,
      7620,
      2366,
      45357,
      25229,
      2108,
      2575,
      8613,
      3908,
  }};
  for (uint32 spellId : professionStarterSpells)
    player->learnSpell(spellId);

  Tell(player, "Every profession is now unlocked. Resources stack to 100; "
               "your Cyclops Tool replaces carried profession tools, and "
               "nearby crafting stations are not required.");
}

void GuildProgressionMgr::RecordAccountProfession(
    Player *player, uint32 skillId, uint32 value, uint32 maxValue,
    uint32 step) {
  if (!_config.enable || !_config.accountBoundProfessionLevels || !player ||
      !player->GetSession() || !IsGuildProgressionProfessionSkill(skillId))
    return;

  uint32 accountId = player->GetSession()->GetAccountId();
  if (_professionSyncAccounts.count(accountId))
    return;

  value = std::max<uint32>(value, player->GetPureSkillValue(skillId));
  maxValue = std::max<uint32>(maxValue, player->GetPureMaxSkillValue(skillId));
  step = std::max<uint32>(step, player->GetSkillStep(skillId));
  if (!value || !maxValue)
    return;

  CharacterDatabase.Execute(
      "INSERT INTO guild_progression_account_profession "
      "(`accountId`, `skillId`, `value`, `maxValue`, `skillStep`) VALUES ({}, {}, {}, {}, {}) "
      "ON DUPLICATE KEY UPDATE `value`=GREATEST(`value`, VALUES(`value`)), "
      "`maxValue`=GREATEST(`maxValue`, VALUES(`maxValue`)), "
      "`skillStep`=GREATEST(`skillStep`, VALUES(`skillStep`))",
      accountId, skillId, value, maxValue, step);
}

void GuildProgressionMgr::ReconcileAccountProfessions(Player *player) {
  if (!_config.enable || !_config.accountBoundProfessionLevels || !player ||
      !player->GetSession())
    return;

  uint32 accountId = player->GetSession()->GetAccountId();
  if (_professionSyncAccounts.count(accountId))
    return;

  _professionSyncAccounts.insert(accountId);
  for (uint32 skillId : GUILD_PROGRESSION_PROFESSION_SKILLS) {
    uint32 value = player->GetPureSkillValue(skillId);
    uint32 maxValue = player->GetPureMaxSkillValue(skillId);
    uint32 step = player->GetSkillStep(skillId);
    if (!value || !maxValue)
      continue;
    CharacterDatabase.Execute(
        "INSERT INTO guild_progression_account_profession "
        "(`accountId`, `skillId`, `value`, `maxValue`, `skillStep`) VALUES ({}, {}, {}, {}, {}) "
        "ON DUPLICATE KEY UPDATE `value`=GREATEST(`value`, VALUES(`value`)), "
        "`maxValue`=GREATEST(`maxValue`, VALUES(`maxValue`)), "
        "`skillStep`=GREATEST(`skillStep`, VALUES(`skillStep`))",
        accountId, skillId, value, maxValue, step);
  }

  uint32 raised = 0;
  QueryResult result = CharacterDatabase.Query(
      "SELECT `skillId`, `value`, `maxValue`, `skillStep` FROM "
      "guild_progression_account_profession WHERE `accountId` = {}",
      accountId);
  if (result) {
    do {
      Field *fields = result->Fetch();
      uint16 skillId = fields[0].Get<uint16>();
      uint16 value = fields[1].Get<uint16>();
      uint16 maxValue = fields[2].Get<uint16>();
      uint16 step = fields[3].Get<uint16>();
      if (!IsGuildProgressionProfessionSkill(skillId))
        continue;

      uint16 currentValue = player->GetPureSkillValue(skillId);
      uint16 currentMax = player->GetPureMaxSkillValue(skillId);
      if (currentValue >= value && currentMax >= maxValue)
        continue;

      player->SetSkill(skillId, std::max<uint16>(step, player->GetSkillStep(skillId)),
                       std::max<uint16>(currentValue, value),
                       std::max<uint16>(currentMax, maxValue));
      ++raised;
    } while (result->NextRow());
  }
  _professionSyncAccounts.erase(accountId);

  if (raised) {
    Tell(player, "The Cyclops Eye reconciled " + std::to_string(raised) +
                     " profession level(s) from your account.");
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] account-professions account={} player={} raised={}",
             accountId, player->GetName(), raised);
  }
}

void GuildProgressionMgr::OnOwnerLogin(Player *player) {
  if (!_config.enable || !_config.autoLoginWithOwner || !player)
    return;

  auto ownerIt = _guildIdByOwner.find(player->GetGUID().GetCounter());
  if (ownerIt == _guildIdByOwner.end())
    return; // this player doesn't own a managed guild; nothing to bring online

  // requestedCount=0 means "no cap" (see LoginOfflineRoster) -- an owner
  // logging in wants their whole bound roster caught up, not a partial batch.
  std::string resultMessage;
  uint32 loggedIn = 0;
  if (!LoginOfflineRoster(player, 0, &resultMessage, &loggedIn))
    return; // enable/config/ownership already checked above; this only fails on
            // session edge cases

  if (loggedIn > 0) {
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] auto-login-with-owner: {} brought {} roster "
             "member(s) online",
             player->GetName(), loggedIn);
    Tell(player, "Welcome back -- brought " + std::to_string(loggedIn) +
                     " roster member(s) online with you.");
  }
  // loggedIn == 0 (everyone already online, or nothing bound yet): stay silent,
  // this fires on every single login and should never spam an already-fine
  // roster.
}

void GuildProgressionMgr::OnWorldUpdate(uint32 diff) {
  if (!_config.enable)
    return;

  UpdateGroupPreparations(diff);

  _autoLoginSweepAccumMs += diff;
  if (_autoLoginSweepAccumMs < _config.autoLoginSweepIntervalMs)
    return;
  _autoLoginSweepAccumMs = 0;

  // v0.3.7: same sweep tick as the login catch-up below drives the idle-roster
  // activation nudge too -- both are "periodically make sure the roster is in
  // the state it should be" work, no reason to run two separate timers.
  // Independently gated by its own config flag.
  if (_config.autoActivateIdleRoster)
    ActivateIdleRosterBots();

  if (!_config.autoLoginPeriodicSweep || !_config.autoLoginWithOwner)
    return;

  // Walk every guild we manage rather than every connected session -- we
  // already have the owner list in _guildIdByOwner, and most managed guilds'
  // owners won't be online at any given sweep, so this is far cheaper than
  // iterating all sessions and filtering. ObjectAccessor::FindConnectedPlayer
  // is the same online-check used everywhere else in this file (see
  // LoginOfflineRoster, OnMemberLogin, etc.).
  uint32 ownersSwept = 0;
  uint32 ownersBroughtRosterOnline = 0;
  uint32 totalLoggedIn = 0;
  for (auto const &[ownerGuidLow, managedGuildId] : _guildIdByOwner) {
    (void)managedGuildId;
    ObjectGuid ownerGuid(HighGuid::Player, ownerGuidLow);
    Player *owner = ObjectAccessor::FindConnectedPlayer(ownerGuid);
    if (!owner)
      continue; // owner offline -- OnOwnerLogin will catch their roster
                // whenever they do log in

    ++ownersSwept;

    // requestedCount=0 means "no cap" (see LoginOfflineRoster) -- same as
    // OnOwnerLogin, a sweep should catch an owner's whole bound roster, not a
    // partial batch.
    std::string resultMessage;
    uint32 loggedIn = 0;
    if (!LoginOfflineRoster(owner, 0, &resultMessage, &loggedIn))
      continue; // enable/ownership already guaranteed by _guildIdByOwner
                // membership; only session edge cases fail here

    if (loggedIn > 0) {
      ++ownersBroughtRosterOnline;
      totalLoggedIn += loggedIn;
      Tell(owner, "Guild progression sweep brought " +
                      std::to_string(loggedIn) + " roster member(s) online.");
    }
  }

  if (ownersBroughtRosterOnline > 0) {
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] periodic auto-login sweep: {} owner(s) "
             "online, {} owner(s) had "
             "offline roster members, {} member(s) brought online total",
             ownersSwept, ownersBroughtRosterOnline, totalLoggedIn);
  }
  // ownersBroughtRosterOnline == 0: everything already online (the common case
  // once OnOwnerLogin has done its job) -- stay silent, this runs every
  // autoLoginSweepIntervalMs on a live server and should never spam the log
  // when there's nothing to report.
}

void GuildProgressionMgr::UpdateGroupPreparations(uint32 diff) {
  _groupPreparationAccumMs += diff;
  if (_groupPreparationAccumMs < 1000)
    return;
  _groupPreparationAccumMs = 0;

  for (auto &[ownerGuidLow, preparation] : _preparedGroupsByOwner) {
    if (preparation.state == GuildProgressionGroupPreparationState::Failed &&
        preparation.dismissalGraceMs > 0) {
      Player *owner = ObjectAccessor::FindConnectedPlayer(
          ObjectGuid(HighGuid::Player, ownerGuidLow));
      Group *group = owner ? owner->GetGroup() : nullptr;
      if (group) {
        for (uint32 memberGuidLow : preparation.selectedMemberGuids) {
          Player *member = ObjectAccessor::FindConnectedPlayer(
              ObjectGuid(HighGuid::Player, memberGuidLow));
          if (member && member->GetGroup() == group &&
              PlayerbotsMgr::instance().GetPlayerbotAI(member)) {
            PlayerbotWorldThreadProcessor::instance().QueueOperation(
                std::make_unique<GuildProgressionGroupRemoveOperation>(
                    owner->GetGUID(), member->GetGUID()));
          }
        }
      }
      preparation.dismissalGraceMs =
          preparation.dismissalGraceMs > 1000
              ? preparation.dismissalGraceMs - 1000
              : 0;
      continue;
    }
    if (preparation.state == GuildProgressionGroupPreparationState::Active ||
        preparation.state == GuildProgressionGroupPreparationState::Complete ||
        preparation.state == GuildProgressionGroupPreparationState::Failed)
      continue;

    Player *owner = ObjectAccessor::FindConnectedPlayer(
        ObjectGuid(HighGuid::Player, ownerGuidLow));
    Group *group = owner ? owner->GetGroup() : nullptr;
    if (!owner || !group || group->GetLeaderGUID() != owner->GetGUID()) {
      preparation.state = GuildProgressionGroupPreparationState::Assembling;
      preparation.observedMembers = owner ? 1 : 0;
      preparation.detail =
          owner ? "Waiting for the selected members to create the group."
                : "Owner is offline; preparation will resume on login.";
      continue;
    }

    preparation.observedMembers = group->GetMembersCount();
    bool allSelectedJoined = true;
    for (uint32 memberGuidLow : preparation.selectedMemberGuids) {
      Player *member = ObjectAccessor::FindConnectedPlayer(
          ObjectGuid(HighGuid::Player, memberGuidLow));
      if (!member || member->GetGroup() != group) {
        allSelectedJoined = false;
        break;
      }
    }

    bool correctKind =
        preparation.raid ? group->isRaidGroup() : !group->isRaidGroup();
    bool ready = correctKind && allSelectedJoined &&
                 preparation.observedMembers == preparation.requiredSize;
    if (!ready) {
      preparation.state = GuildProgressionGroupPreparationState::Assembling;
      preparation.detail =
          "Waiting for selected members to join and acknowledge the group.";
      continue;
    }

    // Prepare every selected tank, not only the first owner. Raid Leader's
    // immediate replacement election relies on the backup Tank members being
    // genuine live tanks too.
    bool tankRolesReady = true;
    auto rosterIt = _membersByGuild.find(preparation.managedGuildId);
    if (preparation.raid && rosterIt != _membersByGuild.end()) {
      std::set<uint32> selected(preparation.selectedMemberGuids.begin(),
                                preparation.selectedMemberGuids.end());
      for (GuildProgressionMember const &rosterMember : rosterIt->second) {
        if (!selected.count(rosterMember.characterGuidLow) ||
            (rosterMember.role != GuildProgressionRole::MainTank &&
             rosterMember.role != GuildProgressionRole::Tank))
          continue;

        Player *tank = ObjectAccessor::FindConnectedPlayer(
            ObjectGuid(HighGuid::Player, rosterMember.characterGuidLow));
        if (!tank || tank->GetGroup() != group || !EnsureTankCombatRole(tank)) {
          tankRolesReady = false;
          preparation.detail =
              "A selected MainTank/Tank could not be prepared as a live tank.";
          break;
        }
      }
    }
    if (!tankRolesReady) {
      preparation.state = GuildProgressionGroupPreparationState::Assembling;
      continue;
    }

    if (preparation.raid && preparation.mainTankGuidLow) {
      ObjectGuid mainTankGuid(HighGuid::Player, preparation.mainTankGuidLow);
      Player *mainTank = ObjectAccessor::FindConnectedPlayer(mainTankGuid);
      if (!mainTank || mainTank->GetGroup() != group) {
        preparation.state = GuildProgressionGroupPreparationState::Assembling;
        preparation.detail = "Waiting for the assigned Main Tank to join.";
        continue;
      }
      group->SetGroupMemberFlag(mainTankGuid, true, MEMBER_FLAG_MAINTANK);
    }

    bool becameReady =
        preparation.state != GuildProgressionGroupPreparationState::Ready;
    preparation.state = GuildProgressionGroupPreparationState::Ready;
    GuildHeadquarters::CanonicalReady(preparation.managedGuildId);
    preparation.detail =
        preparation.raid
            ? "40-player raid acknowledged and ready for Raid Leader."
            : "Five-player party acknowledged and ready.";
    if (becameReady)
      Tell(owner, preparation.detail);
  }
}

void GuildProgressionMgr::ActivateIdleRosterBots() {
  // v0.3.7: live-test finding 2026-08-30 -- "bots seem to sit idle... if our
  // guild bots dont play, they will never gear." Confirmed from mod-playerbots
  // source: a bot logged in through RandomPlayerbotMgr::AddPlayerBot(guid, 0)
  // (our BringMemberOnline, v0.3.5) is never inserted into RandomPlayerbotMgr's
  // private currentBots set, so it's structurally invisible to the internal
  // tick that drives every random bot's autonomous grind/quest/gear loop. The
  // public RandomPlayerbotMgr::ProcessBot(Player*) overload runs that exact
  // same idle-detection/ Randomize/RandomTeleportForLevel logic with no
  // currentBots dependency at all, so we call it ourselves for every online
  // roster bot -- except one currently grouped with a real player, since a bot
  // mid-raid (or freshly invited) should keep doing what the human wants it
  // doing, not get teleported off to grind by this nudge. ProcessBot
  // self-throttles per bot via mod-playerbots' own event-timer system, so
  // calling it every sweep is cheap and not spammy. v0.3.8 (2026-08-30, same
  // session): the sweep itself has now been confirmed live and running
  // correctly ([GuildProgression] idle-roster activation sweep lines are
  // printing every pass) -- but the user's "bots still idle... confirmed by
  // same one in graveyard" report keeps recurring even so, and the aggregate
  // checked/nudged counters alone can't say WHY a given pass nudges almost
  // nobody. ProcessBot returning false covers two very different situations we
  // couldn't previously tell apart: a bot that's dead and simply waiting out
  // mod-playerbots' own MinRandomBotReviveTime/MaxRandomBotReviveTime countdown
  // (self-heals on its own within a few minutes, not a bug -- confirmed from
  // source: RandomPlayerbotMgr::ProcessBot's death branch sets a "revive" event
  // valid for that random window and only calls Revive() once it expires),
  // versus a bot that's alive but stuck non-idle (its TravelTarget never
  // reaches TravelState::TRAVEL_STATE_IDLE again, so ProcessBot's own
  // randomize/teleport branch never re-fires for it -- this WOULD be a real,
  // unresolved bug, just one this module has no visibility into, since
  // Travel/TravelTarget internals aren't public API surface this module reads
  // elsewhere). Splitting the count by bot->isDead() immediately after the
  // ProcessBot call (which only stays true if that exact call did NOT just
  // revive them) tells the two apart without touching anything beyond the same
  // public Player/PlayerbotAI surface already used throughout this file.
  // Sampling a few "alive but not nudged" names (capped, not the whole roster)
  // gives a concrete bot to check in-game against the next report, rather than
  // guessing which one matches "confirmed by same one in graveyard." v0.3.9
  // (2026-08-30, live-test finding -- a specific roster bot confirmed stuck at
  // a graveyard for over a minute, "made soulstones and healthstones and drank
  // up so it was active" but never actually moved; a follow-up level-1 test
  // showed the SAME no-movement symptom even for a freshly-leveled roster,
  // ruling out the level-cap theory): confirmed from mod-playerbots source that
  // ProcessBot's own idle-detection is gated behind TWO of its own internal
  // event timers, not one. The first idle pass for a bot only calls Randomize()
  // -- gear/consumable prep, exactly the soulstone/healthstone/drink activity
  // observed -- and arms a re-randomize cooldown of
  // AiPlayerbot.MinRandomBotRandomizeTime..MaxRandomBotRandomizeTime
  // (7200-1209600s on this server's live playerbots.conf -- 2 HOURS to 2 WEEKS)
  // before ProcessBot will even look at the teleport sub-branch again for that
  // bot. Right pace for mod-playerbots' own ambient random-bot world
  // population; far too slow for an actively leveling/gearing guild roster.
  // When autoForceRosterTravel is true, we drive actual travel independently:
  // RandomTeleportForLevel is a public API with no cooldown of its own (only
  // ProcessBot's caller-side logic gates it), so calling it here -- paced by
  // our own rosterTravelIntervalMs-backed event key, namespaced so it never
  // collides with mod-playerbots' own "randomize"/"teleport" bookkeeping --
  // bypasses the multi-hour/week gate cleanly without touching any private
  // state. Only applies to alive, out-of-combat, ungrouped roster bots that
  // ProcessBot itself found non-idle this sweep; a dead bot keeps using
  // ProcessBot's own revive path, and a bot mid-fight is left alone.
  uint32 rosterSize = 0;
  uint32 activated = 0;
  uint32 groupedSkipped = 0;
  uint32 deadGroupedHeld = 0;
  uint32 deadPending = 0;
  uint32 aliveNotIdle = 0;
  uint32 forcedTravel = 0;
  uint32 levelReasserted = 0;
  uint32 gearReasserted = 0;
  uint32 autonomyGranted = 0;
  uint32 talentsSynced = 0;
  std::vector<std::string> aliveNotIdleSample;
  for (auto const &[managedGuildId, members] : _membersByGuild) {
    // v0.4.x: resolved once per guild (not per member) so the level-reassert
    // fix below doesn't repeat a map lookup + FindConnectedPlayer call per
    // roster bot.
    Player *owner = nullptr;
    if (_config.levelSync) {
      auto guildIt = _guilds.find(managedGuildId);
      if (guildIt != _guilds.end()) {
        ObjectGuid ownerGuid(HighGuid::Player, guildIt->second.ownerGuidLow);
        owner = ObjectAccessor::FindConnectedPlayer(ownerGuid);
      }
    }

    for (GuildProgressionMember const &member : members) {
      ObjectGuid guid(HighGuid::Player, member.characterGuidLow);
      Player *bot = ObjectAccessor::FindConnectedPlayer(guid);
      if (!bot)
        continue; // offline -- the login sweep above (or OnOwnerLogin) handles
                  // bringing it online

      ++rosterSize;

      if (bot->GetGroup()) {
        // Group membership is authoritative during prepared content. In
        // particular, never feed a dead raid member into
        // RandomPlayerbotMgr::ProcessBot: its timed Revive() calls
        // Refresh()+RandomTeleportGrindForLevel(), the ambient-world lifecycle
        // that live testing showed eventually removing Brysass from the raid
        // and teleporting him to Eastern Plaguelands. Raid Leader promotes a
        // living replacement immediately; the casualty remains a corpse in its
        // original group slot until player/raid-owned resurrection or post-run
        // cleanup.
        if (bot->IsAlive()) {
          // v0.4.7: pull any previously-granted autonomous-wander strategies
          // back out every pass a bot is found alive and grouped -- see
          // RevokeAutonomousStrategies. Cheap/idempotent, run unconditionally
          // so this self-corrects within one sweep interval regardless of how
          // the bot came to be grouped.
          RevokeAutonomousStrategies(bot);
        } else
          ++deadGroupedHeld;
        ++groupedSkipped;
        continue;
      }

      bool wasProcessed = RandomPlayerbotMgr::instance().ProcessBot(bot);

      // v0.4.x live-test finding (2026-08-31): "new character > form guild >
      // fill guild > all guildies become level 60." Confirmed from
      // mod-playerbots source: RandomPlayerbotMgr::ProcessBot(), called above
      // for the idle-activation reasons documented in the block comment above
      // rosterSize, can itself internally call Randomize() -> RandomizeFirst()
      // for any bot under level 3 (RandomPlayerbotMgr.cpp Randomize():
      // "GetLevel() < 3" always routes to RandomizeFirst rather than the
      // same-level Randomize path) -- and RandomizeFirst(), under this server's
      // own live AiPlayerbot.DisableRandomLevels=1 /
      // AiPlayerbot.RandombotStartingLevel=60 tuning (set for the separate
      // ambient/optimal-bot-raid population, confirmed via
      // env/dist/etc/modules/playerbots.conf), unconditionally forces the bot
      // to level 60 regardless of anything this module has synced. A
      // freshly-adopted member of a brand-new LOW-level guild is exactly a
      // level-under-3 bot right after AdoptMember/ OnMemberLogin correctly
      // synced it down -- so the very next idle-activation sweep silently
      // undoes that sync back to level 60, on every guild this module manages,
      // system-wide, because ProcessBot is the SAME shared entry point ambient
      // random bots use. This is not a bug in the ambient system or in
      // playerbots.conf -- it is a real conflict between two independent
      // level-authority sources sharing one public function, and this module
      // owns the fix: unconditionally re-assert this module's own sync
      // immediately after every ProcessBot() call, every sweep, so an owner's
      // actual level always wins over whatever the ambient system just did,
      // however playerbots.conf happens to be tuned. No effect when levelSync
      // is off, when no guild owner is currently online (nothing to sync
      // toward), or when the bot's level already matches (SyncBotLevel no-ops
      // on an exact match).
      if (owner) {
        uint32 beforeLevel = bot->GetLevel();
        SyncBotLevel(bot, owner->GetLevel());
        if (bot->GetLevel() != beforeLevel) {
          ++levelReasserted;

          // v0.4.6: SyncBotLevel now ALWAYS forces a real gear pass for the
          // corrected level itself (via the new dedicated SyncMemberGear, see
          // GuildProgressionMgr.h)
          // -- this counter simply mirrors that every level correction this
          // sweep makes came with a matching gear correction, not just the
          // narrow RandomizeFirst race v0.4.3 originally scoped this to. See
          // CHANGELOG.md v0.4.6 for why the narrower conditional version
          // (preProcessLevel < 3 only) proved insufficient: a live test found a
          // bare, freshly-adopted level-1 character reaching level 60 with no
          // gear at all through the SAME incremental path this correction used
          // to rely on alone, with no single narrow cause confirmed from
          // source.
          ++gearReasserted;
        }
      }

      // v0.4.7: standalone catch-up, independent of whether a level correction
      // happened this pass (or whether an owner is even online) -- covers an
      // ALREADY-synced roster bot sitting at the correct level with zero
      // talents spent, from before this fix existed, not just a future
      // level-up. SyncMemberTalents itself no-ops instantly (single
      // GetFreeTalentPoints() check) once a bot has any real build, so this is
      // cheap to call unconditionally every sweep pass.
      uint32 freeTalentsBefore = bot->GetFreeTalentPoints();
      if (freeTalentsBefore > 0) {
        SyncMemberTalents(bot);
        if (bot->GetFreeTalentPoints() < freeTalentsBefore)
          ++talentsSynced;
      }

      // v0.4.7: re-grant the autonomous-wander strategies every sweep pass for
      // every currently-ungrouped roster bot (dead or alive -- harmless while
      // dead, and covers a bot the instant it revives) -- see
      // GrantAutonomousStrategies for the full root-cause trail on "always
      // idle, never play." A grouped casualty deliberately never reaches this
      // branch: its group slot remains authoritative until raid-owned cleanup,
      // consistent with
      // RevokeAutonomousStrategies keeping every ALIVE grouped bot's autonomy
      // stripped.
      if (!bot->GetGroup()) {
        GrantAutonomousStrategies(bot);
        ++autonomyGranted;
      }

      if (wasProcessed) {
        ++activated;
        continue;
      }

      if (bot->isDead()) {
        ++deadPending; // still dead after this call -- waiting out
                       // mod-playerbots' own revive timer
      } else {
        ++aliveNotIdle; // alive, but ProcessBot found it non-idle -- presumably
                        // still busy with whatever it was last assigned; a name
                        // that shows up here across multiple sweeps in a row
                        // without ever nudging again is the real signal to
                        // chase, not this count alone
        if (_config.debug && aliveNotIdleSample.size() < 5)
          aliveNotIdleSample.push_back(bot->GetName());

        // v0.3.9: independent force-travel, see the block comment above
        // rosterSize. NOTE: RandomPlayerbotMgr::SetValue's 4th parameter is a
        // std::string (an optional label), NOT a numeric expiry -- that
        // validIn-seconds semantic belongs to the separate (private,
        // inaccessible from here) SetEventValue. So instead of relying on
        // mod-playerbots to expire this flag for us, we store our own expiry
        // timestamp (epoch seconds) in the "value" slot and compare it against
        // the current game time.
        if (_config.autoForceRosterTravel && !bot->IsInCombat()) {
          uint32 botId = bot->GetGUID().GetCounter();
          uint32 now = static_cast<uint32>(GameTime::GetGameTime().count());
          uint32 nextAllowedTravel =
              RandomPlayerbotMgr::instance().GetValue(botId, "guildprogTravel");
          if (nextAllowedTravel == 0 || now >= nextAllowedTravel) {
            RandomPlayerbotMgr::instance().RandomTeleportForLevel(bot);
            RandomPlayerbotMgr::instance().SetValue(
                botId, "guildprogTravel",
                now + (_config.rosterTravelIntervalMs / 1000));
            ++forcedTravel;
          }
        }
      }
    }
  }

  // Logged unconditionally (not gated on _config.debug like the summary line
  // below) -- this means the ambient random-bot system just overrode a roster
  // bot's level and this module corrected it back, which is worth seeing in a
  // normal log even without debug on, the same way the periodic login sweep's
  // "brought N roster member(s) online" line is.
  if (levelReasserted > 0) {
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] idle-roster sweep: re-asserted level sync on "
             "{} roster bot(s) after "
             "RandomPlayerbotMgr::ProcessBot() (likely RandomizeFirst on an "
             "under-level-3 bot vs. "
             "this server's own "
             "AiPlayerbot.DisableRandomLevels/RandombotStartingLevel tuning); "
             "{} of those also needed a forced gear re-init (incremental "
             "level-sync never downgrades "
             "an already-equipped item, so RandomizeFirst's erroneous "
             "high-level gear would otherwise "
             "survive the level correction indefinitely)",
             levelReasserted, gearReasserted);
  }

  if (deadGroupedHeld > 0) {
    LOG_INFO(
        "module.wowprogression.guildprogression",
        "[GuildProgression] idle-roster sweep: holding {} dead, grouped roster "
        "bot(s) in their "
        "existing group slot; ambient revive/teleport processing is suppressed",
        deadGroupedHeld);
  }

  // v0.4.7: logged unconditionally the FIRST time this fires per server run
  // (debug or not) -- this is the actual fix for "always idle, never play
  // regardless of level," so it's worth confirming out of the box that it's
  // actually running, the same way level/gear reassertion and grouped-casualty
  // holds are surfaced without needing GuildProgression.Debug on.
  static bool loggedAutonomyGrantOnce = false;
  if (autonomyGranted > 0 && !loggedAutonomyGrantOnce) {
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] idle-roster sweep: granted autonomous wander "
             "strategies (grind + "
             "new rpg/rpg/move random per this server's playerbots.conf "
             "tuning) to {} ungrouped "
             "roster bot(s) this pass -- fix for 'always idle, never play' "
             "(mod-playerbots only adds "
             "those strategies for RandomPlayerbotMgr::IsRandomBot() bots by "
             "default, which roster "
             "bots never are). Re-asserted every sweep pass from here on; this "
             "line only prints once "
             "per server run to avoid spam -- see GuildProgression.Debug for "
             "per-pass detail.",
             autonomyGranted);
    loggedAutonomyGrantOnce = true;
  }

  // v0.4.7: logged unconditionally whenever it actually spends points on
  // someone -- same "worth seeing without needing Debug on" reasoning as the
  // level/gear reassertion lines.
  if (talentsSynced > 0) {
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] idle-roster sweep: assigned a talent build to "
             "{} roster bot(s) that "
             "had unspent talent points sitting idle -- fix for 'does not show "
             "them having any "
             "talents applied' (an incremental level-sync never assigns "
             "talents while this server's "
             "AiPlayerbot.EquipAndSpecPersistence is on, by mod-playerbots' "
             "own design)",
             talentsSynced);
  }

  if (_config.debug && rosterSize > 0) {
    std::string sample;
    for (size_t i = 0; i < aliveNotIdleSample.size(); ++i) {
      if (i)
        sample += ",";
      sample += aliveNotIdleSample[i];
    }
    LOG_INFO("module.wowprogression.guildprogression",
             "[GuildProgression] idle-roster activation sweep: {} online "
             "roster bot(s) checked, {} nudged, "
             "{} grouped-skipped, {} dead-grouped-held, {} "
             "dead-pending-revive, {} alive-not-idle, "
             "{} forced-travel, {} level-reasserted, {} gear-reasserted, {} "
             "autonomy-granted, "
             "{} talents-synced{}{}",
             rosterSize, activated, groupedSkipped, deadGroupedHeld,
             deadPending, aliveNotIdle, forcedTravel, levelReasserted,
             gearReasserted, autonomyGranted, talentsSynced,
             sample.empty() ? "" : " sample=", sample);
  }
}

void GuildProgressionMgr::RefreshIdentityNames()
{
    for (auto& [id, managed] : _guilds)
        if (Guild* guild = sGuildMgr->GetGuildById(managed.realGuildId))
            managed.name = guild->GetName();
    for (auto& [id, members] : _membersByGuild)
        for (auto& member : members)
        {
            std::string name;
            if (sCharacterCache->GetCharacterNameByGuid(ObjectGuid(HighGuid::Player, member.characterGuidLow), name))
                member.name = name;
        }
}

void GuildProgressionMgr::SyncCustomRosterBot(Player* owner, Player* bot)
{
    if (owner && bot)
        if (auto const* guild = GetGuildByOwner(owner->GetGUID().GetCounter()))
            SyncBotLevel(bot, std::min<uint32>(owner->GetLevel(), guild->bracket));
}

void GuildProgressionMgr::ClearPreparedGroupForCustom(uint32 ownerGuidLow)
{
    _preparedGroupsByOwner.erase(ownerGuidLow);
}
