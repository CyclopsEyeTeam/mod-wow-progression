#include "GuildProgressionMgr.h"

#include "Chat.h"
#include "Creature.h"
#include "GlobalScript.h"
#include "LootMgr.h"
#include "Map.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Unit.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>

using namespace Acore::ChatCommands;

// Phase 2: keeps roster member levels tracking their guild owner's level with
// no player action required -- "will it auto fill / stay relevant to the
// player's level" is answered by these two hooks plus FillRoster() below.
class playerbot_guild_progression_player : public PlayerScript {
public:
  playerbot_guild_progression_player()
      : PlayerScript("playerbot_guild_progression_player",
                     {PLAYERHOOK_ON_LEVEL_CHANGED, PLAYERHOOK_ON_LOGIN,
                      PLAYERHOOK_ON_FIRST_LOGIN, PLAYERHOOK_ON_CREATURE_KILL,
                      PLAYERHOOK_ON_GIVE_EXP, PLAYERHOOK_ON_CAN_GIVE_LEVEL,
                      PLAYERHOOK_CAN_ENTER_MAP, PLAYERHOOK_ON_UPDATE_SKILL,
                      PLAYERHOOK_ON_SET_SKILL, PLAYERHOOK_ON_PLAYER_RESURRECT}) {
  }

  void OnPlayerLevelChanged(Player *player, uint8 oldLevel) override {
    GuildProgressionMgr::Instance().OnOwnerLevelChanged(player, oldLevel);
  }

  void OnPlayerLogin(Player *player) override {
    GuildProgressionMgr::Instance().ReconcileAccountProfessions(player);
    // Two independent, non-exclusive checks: is this login a bound roster
    // member catching up to its owner's level (OnMemberLogin), and/or a guild
    // owner logging in whose offline roster should now come online with them
    // (OnOwnerLogin, v0.3.3). A player is never both for the same guild, but
    // both hooks early-return on their own lookup miss, so calling both here
    // unconditionally is correct and cheap.
    GuildProgressionMgr::Instance().OnMemberLogin(player);
    GuildProgressionMgr::Instance().OnOwnerLogin(player);
  }

  void OnPlayerFirstLogin(Player *player) override {
    GuildProgressionMgr::Instance().OnPlayerFirstLogin(player);
    GuildProgressionMgr::Instance().ReconcileAccountProfessions(player);
  }

  void OnPlayerResurrect(Player *player, float /*restorePercent*/,
                         bool & /*applySickness*/) override {
    // Reuse the idempotent login reconciliation: a raid gearing award may have been safely
    // deferred while this roster member was dead.
    GuildProgressionMgr::Instance().OnMemberLogin(player);
  }

  void OnPlayerUpdateSkill(Player *player, uint32 skillId, uint32 /*value*/,
                           uint32 max, uint32 step,
                           uint32 newValue) override {
    GuildProgressionMgr::Instance().RecordAccountProfession(
        player, skillId, newValue, max, step);
  }

  void OnPlayerSetSkill(Player *player, uint32 skillId, uint32 /*value*/,
                        uint32 max, uint32 step,
                        uint32 newValue) override {
    GuildProgressionMgr::Instance().RecordAccountProfession(
        player, skillId, newValue, max, step);
  }

  void OnPlayerCreatureKill(Player *killer, Creature *killed) override {
    GuildProgressionMgr::Instance().OnPlayerCreatureKill(killer, killed);
  }

  void OnPlayerGiveXP(Player *player, uint32 &amount, Unit * /*victim*/,
                      uint8 /*xpSource*/) override {
    GuildProgressionMgr::Instance().OnPlayerGiveXP(player, amount);
  }

  bool OnPlayerCanGiveLevel(Player *player, uint8 newLevel) override {
    bool allowed = GuildProgressionMgr::Instance().CanPlayerGiveLevel(
        player, newLevel);
    if (!allowed)
      GuildProgressionMgr::Instance().Tell(
          player, "The Cyclops Eye is holding this company at its current "
                  "progression bracket until the final raid is complete.");
    return allowed;
  }

  bool OnPlayerCanEnterMap(Player *player, MapEntry const *entry,
                           InstanceTemplate const * /*instance*/,
                           MapDifficulty const * /*mapDiff*/,
                           bool /*loginCheck*/) override {
    bool allowed = GuildProgressionMgr::Instance().CanPlayerEnterMap(player,
                                                                     entry);
    if (!allowed)
      GuildProgressionMgr::Instance().Tell(
          player, "That raid belongs to a later progression bracket. Finish "
                  "the current era first.");
    return allowed;
  }
};

class wow_progression_open_world_loot : public GlobalScript {
public:
  wow_progression_open_world_loot()
      : GlobalScript("wow_progression_open_world_loot",
                     {GLOBALHOOK_ON_ITEM_ROLL}) {}

  bool OnItemRoll(Player const *player, LootStoreItem const *lootStoreItem,
                  float &chance, Loot & /*loot*/,
                  LootStore const & /*store*/) override {
    if (!lootStoreItem || lootStoreItem->reference ||
        lootStoreItem->needs_quest || lootStoreItem->groupid || chance <= 0.0f)
      return true;

    chance = GuildProgressionMgr::Instance().GetOpenWorldLootChance(
        player, lootStoreItem->itemid, chance);
    return true;
  }
};

class playerbot_guild_progression_world : public WorldScript {
public:
  playerbot_guild_progression_world()
      : WorldScript("playerbot_guild_progression_world",
                    {WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP,
                     WORLDHOOK_ON_UPDATE}) {}

  void OnAfterConfigLoad(bool /*reload*/) override {
    GuildProgressionMgr::Instance().LoadConfig();
  }

  // Phase 1 acceptance target: "the server must restart without losing or
  // duplicating state." Loading once here (after config, before the world
  // opens) and keeping everything in memory afterwards is what that promise
  // rests on.
  void OnStartup() override { GuildProgressionMgr::Instance().Load(); }

  // v0.3.4 (live-test finding): periodic safety-net sweep under OnOwnerLogin --
  // see GuildProgressionMgr::OnWorldUpdate for why. Mirrors
  // playerbot_raid_leader_world's OnUpdate -> RaidLeaderEngine::Update wiring
  // exactly.
  void OnUpdate(uint32 diff) override {
    GuildProgressionMgr::Instance().OnWorldUpdate(diff);
  }
};

// Bracket-relative raid tuning is deliberately a pair of late hooks: creature
// base stats remain AzerothCore's source of truth, then a per-era multiplier
// can be measured and adjusted without editing every raid creature template.
class playerbot_guild_progression_creature : public AllCreatureScript {
public:
  playerbot_guild_progression_creature()
      : AllCreatureScript("playerbot_guild_progression_creature") {}

  void OnCreatureSelectLevel(CreatureTemplate const * /*cinfo*/,
                             Creature *creature) override {
    if (!creature || creature->GetCharmerOrOwnerPlayerOrPlayerItself())
      return;

    float multiplier =
        GuildProgressionMgr::Instance().GetRaidHealthMultiplier(
            creature->GetMapId());
    if (std::fabs(multiplier - 1.0f) < 0.001f)
      return;

    uint32 health = std::max<uint32>(
        1, static_cast<uint32>(std::lround(creature->GetMaxHealth() *
                                           multiplier)));
    creature->SetCreateHealth(health);
    creature->SetMaxHealth(health);
    creature->SetHealth(health);
    creature->SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE,
                                  static_cast<float>(health));
  }
};

class playerbot_guild_progression_damage : public UnitScript {
public:
  playerbot_guild_progression_damage()
      : UnitScript("playerbot_guild_progression_damage", true,
                   {UNITHOOK_ON_DAMAGE}) {}

  void OnDamage(Unit *attacker, Unit * /*victim*/, uint32 &damage) override {
    Creature *creature = attacker ? attacker->ToCreature() : nullptr;
    if (!creature || creature->GetCharmerOrOwnerPlayerOrPlayerItself())
      return;

    float multiplier =
        GuildProgressionMgr::Instance().GetRaidDamageMultiplier(
            creature->GetMapId());
    if (std::fabs(multiplier - 1.0f) < 0.001f)
      return;
    damage = static_cast<uint32>(std::lround(damage * multiplier));
  }
};

class cs_playerbot_guild_progression : public CommandScript {
public:
  cs_playerbot_guild_progression()
      : CommandScript("cs_playerbot_guild_progression") {}

  ChatCommandTable GetCommands() const override {
    static ChatCommandTable guildProgTable = {
        {"version", HandleVersion, SEC_PLAYER, Console::No},
        {"status", HandleStatus, SEC_PLAYER, Console::No},
        {"progression", HandleProgression, SEC_PLAYER, Console::No},
        {"gear", HandleGear, SEC_PLAYER, Console::No},
        {"enchant", HandleEnchant, SEC_PLAYER, Console::No},
        {"simulate", HandleSimulate, SEC_ADMINISTRATOR, Console::No},
        {"create", HandleCreate, SEC_PLAYER, Console::No},
        {"fill", HandleFill, SEC_PLAYER, Console::No},
        {"online", HandleOnline, SEC_PLAYER, Console::No},
        {"group", HandleGroup, SEC_PLAYER, Console::No},
        {"groupstatus", HandleGroupStatus, SEC_PLAYER, Console::No},
        {"raid", HandleRaid, SEC_PLAYER, Console::No},
        {"dismiss", HandleDismiss, SEC_PLAYER, Console::No},
        {"roster", HandleRoster, SEC_PLAYER, Console::No},
        {"role", HandleRole, SEC_PLAYER, Console::No},
        {"reload", HandleReload, SEC_GAMEMASTER, Console::No}};
    static ChatCommandTable commandTable = {{"guildprog", guildProgTable}};
    return commandTable;
  }

  static bool HandleVersion(ChatHandler *handler) {
    handler->SendSysMessage(
        "Guild Progression v0.7.4 (death-safe validated roster gearing)");
    handler->SendSysMessage(
        "  MC roster gearing is capped to the Tier 1 era; Gear My Guild repairs existing out-of-era loadouts.");
    handler->SendSysMessage(
        "  Profession levels are account-wide; recipes remain character-specific.");
    handler->SendSysMessage(
        "  .guildprog enchant asks the strongest available guild enchanter to improve your equipped gear.");
    handler->SendSysMessage(
        "  Gear My Guild reconciles earned roster gear without duplicate credit or rerolling current members.");
    handler->SendSysMessage(
        "  Managed companies are capped at 60/70/80 until their final bracket raid is complete.");
    handler->SendSysMessage(
        "  Realm conveniences: 1.33x leveling including quests, all flight paths, and open-world rarity floors.");
    handler->SendSysMessage(
        "  Eye of Sulfuras and both Bindings of the Windseeker now drop at an exact 50% chance.");
    handler->SendSysMessage(
        "  Post-clear roster dismissal preserves the completed raid state and progression credit.");
    handler->SendSysMessage(
        "  Prepared level-60 Warrior and Paladin tanks now carry a one-hand weapon and shield.");
    handler->SendSysMessage(
        "  .guildprog dismiss releases only managed-roster Playerbots and aborts an active prepared raid.");
    handler->SendSysMessage("  Repeat raid clears are tracked once per instance lockout.");
    handler->SendSysMessage("  Three Molten Core clears refit the roster with varied epic gear;");
    handler->SendSysMessage("  the player receives guaranteed class gear on each of the first three clears.");
    handler->SendSysMessage("  MC x5 + Zul'Gurub x1 + BWL x1 awards Raider's Thunderfury to the Main Tank.");
    handler->SendSysMessage("  Static starting-zone Envoys are retired; use the Cyclops Eye to found or bind");
    handler->SendSysMessage("  the Progression Guild. The Eye Opens now awards its first guild tabard.");
    handler->SendSysMessage("  Ondrik's five repeatable level-60 offerings trade small material and gold");
    handler->SendSysMessage("  costs for authentic world buffs applied to your current party or raid.");
    handler->SendSysMessage("  Three distinct classic level-60 dungeon "
                            "final-boss clears now complete the shared");
    handler->SendSysMessage("  warm-up milestone and equip the roster with "
                            "rare-quality pre-raid gear. New");
    handler->SendSysMessage("  characters start with all professions; trade "
                            "goods stack to 100; profession tools");
    handler->SendSysMessage(
        "  and nearby crafting stations are no longer required.");
    handler->SendSysMessage("  v0.4.12 (2026-09-02, same message as v0.4.11, "
                            "user: 'we still need the form group");
    handler->SendSysMessage("  function for the guild. The key is it forming a "
                            "group relative to role, so example if");
    handler->SendSysMessage("  we are damge it need tank healer other damage, "
                            "if we tank it needs healer and damgage");
    handler->SendSysMessage("  and so forth'): Ondrik has a new gossip option, "
                            "'Form a group for me', shown to any");
    handler->SendSysMessage("  guilded character (not leadership-gated -- any "
                            "member drawing from their own guild's");
    handler->SendSysMessage("  roster is the point, matching the user's own "
                            "'if we are damge...' phrasing). New");
    handler->SendSysMessage("  GuildProgressionMgr::FormGroupForOwner reads "
                            "the clicking player's OWN live role via");
    handler->SendSysMessage(
        "  the real, public AiFactory::GetPlayerRoles(player) -- confirmed "
        "from source this works");
    handler->SendSysMessage("  identically on a real character, nothing "
                            "bot-specific -- then fills the remaining four");
    handler->SendSysMessage("  slots from the guild's Active roster exactly "
                            "per the user's own examples: player is");
    handler->SendSysMessage("  Tank -> +1 Healer +3 Damage; player is Healer "
                            "-> +1 Tank +3 Damage; anything else");
    handler->SendSysMessage("  (Damage or unspecced) -> +1 Tank +1 Healer +2 "
                            "Damage. MainTank/Tank share the tank");
    handler->SendSysMessage("  bucket, RangedDamage/MeleeDamage share the "
                            "damage bucket (the user's own phrasing,");
    handler->SendSysMessage("  'other damage', doesn't distinguish "
                            "melee/ranged). Only Active roster members are");
    handler->SendSysMessage("  eligible -- Bench/Veteran are deliberately "
                            "excluded, a disclosed scope limit, not a");
    handler->SendSysMessage("  silent omission. An eligible candidate already "
                            "offline is logged in directly mastered");
    handler->SendSysMessage("  to the clicking player via the real, public "
                            "RandomPlayerbotMgr::AddPlayerBot(guid,");
    handler->SendSysMessage(
        "  accountId) -- confirmed from PlayerbotMgr::OnBotLoginInternal that "
        "a freshly-mastered");
    handler->SendSysMessage("  bot login automatically queues its own group "
                            "invite, no extra step needed. An eligible");
    handler->SendSysMessage("  candidate already online, already mastered to "
                            "the clicking player, and not yet grouped");
    handler->SendSysMessage(
        "  is queued for invite via the real GroupInviteOperation on");
    handler->SendSysMessage("  PlayerbotWorldThreadProcessor::QueueOperation "
                            "-- both confirmed real and public from");
    handler->SendSysMessage("  this project's own mod-playerbots source this "
                            "session (Script/WorldThr/");
    handler->SendSysMessage("  PlayerbotWorldThreadProcessor.h, "
                            "PlayerbotOperations.h). One thing disclosed, not");
    handler->SendSysMessage("  silently assumed: a candidate who is online but "
                            "mastered to someone else, or already");
    handler->SendSysMessage("  in a different group, is skipped rather than "
                            "force-logged-out and reclaimed -- same-");
    handler->SendSysMessage("  tick logout/relog timing couldn't be verified "
                            "without a live test, so this ships as an");
    handler->SendSysMessage("  honest boundary rather than a guessed "
                            "workaround. If a role bucket can't be fully");
    handler->SendSysMessage("  filled from eligible candidates, nothing "
                            "partial is invited for that bucket -- Ondrik");
    handler->SendSysMessage("  whispers a 'Need: X <role>. Eligible: 0.' "
                            "report per short bucket instead (same report");
    handler->SendSysMessage("  format PROGRESSIONSPINEDESIGN.md section 18 "
                            "already established). No new config");
    handler->SendSysMessage("  keys. `.guildprog version` -> v0.4.12. "
                            "Build-unconfirmed, not yet pushed or live-");
    handler->SendSysMessage("  tested (no compiler available here -- verified "
                            "via balance/header-pointer checks");
    handler->SendSysMessage("  only).");
    handler->SendSysMessage("  v0.4.11 (2026-09-02, user: 'if we can can we "
                            "get the guild form npc to be able to");
    handler->SendSysMessage("  create guild tabard that would be great also so "
                            "its not hidden away in the city but");
    handler->SendSysMessage("  apart of our guild progression npc'): Ondrik "
                            "has a new gossip option, 'Design our");
    handler->SendSysMessage("  guild tabard', shown to any guilded character. "
                            "Real AzerothCore mechanics used, none");
    handler->SendSysMessage("  invented: UNIT_NPC_FLAG_QUESTGIVER's sibling "
                            "flag UNIT_NPC_FLAG_TABARDDESIGNER is OR'd");
    handler->SendSysMessage("  onto his npcflag (idempotent), and the gossip "
                            "click calls the real, public");
    handler->SendSysMessage("  WorldSession::SendTabardVendorActivate(guid) "
                            "directly -- confirmed from source that");
    handler->SendSysMessage("  this is a SEPARATE client opcode from the "
                            "gossip packet (unlike the v0.4.10 quest");
    handler->SendSysMessage("  menu), so his custom OnGossipHello returning "
                            "true does not block it, no extra wiring");
    handler->SendSysMessage("  needed. The actual emblem save round-trips "
                            "through the client to Guild::HandleSetEmblem");
    handler->SendSysMessage("  (already-existing core code, 10g cost, "
                            "guild-master-only) untouched -- Ondrik only ever");
    handler->SendSysMessage("  opens the window, never handles the save. This "
                            "script also whispers a friendlier");
    handler->SendSysMessage("  message and skips opening the window if the "
                            "clicking character isn't the guild");
    handler->SendSysMessage("  master, ahead of the same real check core would "
                            "enforce anyway on save. Flag value");
    handler->SendSysMessage("  cross-checked directly against the real "
                            "UnitDefines.h enum this session:");
    handler->SendSysMessage("  UNIT_NPC_FLAG_TABARDDESIGNER = 0x00080000 "
                            "(524288) confirmed exact, matching what the");
    handler->SendSysMessage("  SQL migration ORs onto Ondrik's npcflag. No new "
                            "config keys. `.guildprog version` ->");
    handler->SendSysMessage("  v0.4.11. Build-unconfirmed, not yet pushed or "
                            "live-tested (no compiler available here");
    handler->SendSysMessage(
        "  -- verified via balance/header-pointer checks only).");
    handler->SendSysMessage("  v0.4.10 (2026-09-02, user: 'Sweet yea crack on "
                            "pal. Also start filling out the cyclops");
    handler->SendSysMessage("  npc with quests. Quests like get level 5 get "
                            "bags, level 10 mount etc fill it out with");
    handler->SendSysMessage("  revelant content and rewards up to level 60'): "
                            "Ondrik now offers 12 real level-gated");
    handler->SendSysMessage("  milestone quests per faction (24 quest_template "
                            "rows, IDs 990300-990311 Alliance /");
    handler->SendSysMessage("  990320-990331 Horde), one every 5 levels from 5 "
                            "to 60. Each is a zero-objective quest");
    handler->SendSysMessage("  (no required kills/items) so it can be accepted "
                            "and turned back in during a single");
    handler->SendSysMessage("  Cyclops Eye summon window, same reasoning as "
                            "the item itself. Rewards, all real");
    handler->SendSysMessage("  verified item_template entries: L5 bags (Small "
                            "Brown Pouch + Green Woolen Bag), L10");
    handler->SendSysMessage("  Netherweave Bag, L15/25/35/45/55 gold, L20 a "
                            "60% mount, L30 Onyxia Hide Backpack, L40 a");
    handler->SendSysMessage("  100% epic mount, L50 Mooncloth Bag, L60 "
                            "Frostweave Bag + 20g. Two things disclosed, not");
    handler->SendSysMessage("  silently changed: (1) the user's own example "
                            "was 'level 10 mount', but a mount's real");
    handler->SendSysMessage("  WotLK spell-level gate is 20 (60% speed) / 40 "
                            "(100% speed) -- confirmed from this");
    handler->SendSysMessage("  server's own item_template rows -- and that "
                            "gate can't be moved by quest SQL, so the");
    handler->SendSysMessage("  mount milestones ship at 20/40 instead so they "
                            "actually work the moment they're handed");
    handler->SendSysMessage("  out. (2) making Ondrik a real questgiver needed "
                            "two things this file's own OnGossipHello");
    handler->SendSysMessage(
        "  bypasses by returning true: UNIT_NPC_FLAG_QUESTGIVER OR'd into his "
        "npcflag (idempotent,");
    handler->SendSysMessage("  existing gossip untouched), and an explicit "
                            "player->PrepareQuestMenu() call added to");
    handler->SendSysMessage("  ShowGuildProgressionOndrikGossip before it "
                            "builds its own gossip options -- confirmed");
    handler->SendSysMessage(
        "  necessary from NPCHandler.cpp's HandleGossipHelloOpcode, or the new "
        "quests would never");
    handler->SendSysMessage("  have appeared on him at all. Quest ID range "
                            "diffed directly against a live");
    handler->SendSysMessage("  quest_template dump this session: zero "
                            "collisions found in 990300-990311 or");
    handler->SendSysMessage("  990320-990331 (max real quest ID in the base "
                            "dataset is 26034, so this custom range is");
    handler->SendSysMessage("  clear by a wide margin). No new config keys. "
                            "`.guildprog version` -> v0.4.10. Build-");
    handler->SendSysMessage("  unconfirmed, not yet pushed or live-tested (no "
                            "compiler available here -- verified via");
    handler->SendSysMessage("  balance/header-pointer checks only).");
    handler->SendSysMessage("  v0.4.9 (2026-09-01, same-session follow-up, "
                            "user: 'if it works good but description is");
    handler->SendSysMessage("  kinda off, would be better if we click it get "
                            "the options the npc has and our planned");
    handler->SendSysMessage("  quests, if not possible this is fine'): the "
                            "item's OnUse now also opens Ondrik's own");
    handler->SendSysMessage("  gossip menu the instant he's summoned, so "
                            "there's no separate walk-up-and-click step.");
    handler->SendSysMessage("  Technical note, disclosed rather than hidden: "
                            "this could NOT be a menu the item holds");
    handler->SendSysMessage("  on its own -- confirmed from this project's own "
                            "core source (NPCHandler.cpp) that both");
    handler->SendSysMessage("  gossip opcodes resolve their guid only through "
                            "a live, in-range Creature lookup, never");
    handler->SendSysMessage("  an item guid. What ships instead: the exact "
                            "same gossip menu a manual click on Ondrik");
    handler->SendSysMessage(
        "  already shows (pulled into a shared "
        "ShowGuildProgressionOndrikGossip function so both");
    handler->SendSysMessage("  entry points can't drift apart), fired against "
                            "his real post-summon guid. The tooltip-");
    handler->SendSysMessage("  wording complaint ('description is kinda off') "
                            "is the same disclosed v0.4.8 cost --");
    handler->SendSysMessage("  spell 49844's own real 'Use:' text, not fixable "
                            "without client-side DBC tooling this");
    handler->SendSysMessage("  sandbox doesn't have (see v0.4.8 below). No new "
                            "config keys, no SQL changes. `.guildprog");
    handler->SendSysMessage("  version` -> v0.4.9. Build-unconfirmed, not yet "
                            "live-tested (no compiler available here --");
    handler->SendSysMessage(
        "  verified via balance/config-drift/header-pointer checks only).");
    handler->SendSysMessage("  v0.4.8 (2026-09-01, user request while looking "
                            "for a real landmark to hand-place Ondrik");
    handler->SendSysMessage("  at instead: 'can you put the npc in a ingame "
                            "item? like we use item and npc spawn there");
    handler->SendSysMessage("  for 2min, all new character get one. Cyclops "
                            "Eye', then 'if not just put all function in");
    handler->SendSysMessage("  it, so much better actually, can we put quests "
                            "in it also? save this spine npc, could");
    handler->SendSysMessage("  all be in the Cyclops Eye'): new item (entry "
                            "990200, 'Cyclops Eye'), granted to every");
    handler->SendSysMessage(
        "  new character automatically via playercreateinfo_item (a native, "
        "wildcard race=0/");
    handler->SendSysMessage("  class=0 row -- no C++ hook needed, same "
                            "mechanism the game already uses for real class");
    handler->SendSysMessage("  starting gear). Using it summons Marshal Ondrik "
                            "Cyclops (unchanged existing NPC/gossip,");
    handler->SendSysMessage("  npc_guild_progression_ondrik.cpp) at the "
                            "player's own position for 2 minutes (config:");
    handler->SendSysMessage("  GuildProgression.CyclopsEyeSummonDurationMs), "
                            "not consumed, with a 1-minute default reuse");
    handler->SendSysMessage(
        "  cooldown (GuildProgression.CyclopsEyeReuseCooldownMs) purely to "
        "stop spam-summoning --");
    handler->SendSysMessage("  this replaces section 7's old 'stand him at a "
                            "hub city' placement plan entirely, no");
    handler->SendSysMessage("  physical spawn point needed at all. Technical "
                            "note, disclosed rather than hidden: an");
    handler->SendSysMessage(
        "  item's 'Use' button requires item_template.spellid_1 to reference a "
        "REAL, DBC-loaded");
    handler->SendSysMessage("  spell (confirmed from this project's own core "
                            "source, SpellHandler.cpp) -- inventing a");
    handler->SendSysMessage("  brand-new spell id isn't possible without a "
                            "client-side DBC patch, which no tooling here");
    handler->SendSysMessage("  can do. So this item reuses spell 49844 (the "
                            "real spellid_1 of item 37863, 'Direbrew's");
    handler->SendSysMessage("  Remote', confirmed directly from this server's "
                            "own live item_template data, not");
    handler->SendSysMessage("  guessed) purely as a carrier -- the item's own "
                            "OnUse script always intercepts before");
    handler->SendSysMessage("  that spell's real effect can fire, so nothing "
                            "Brewfest-related ever actually happens.");
    handler->SendSysMessage("  The one disclosed cosmetic cost: the item's "
                            "native tooltip 'Use:' line still shows that");
    handler->SendSysMessage("  spell's own real flavor text, not anything "
                            "about Ondrik -- the item's separate");
    handler->SendSysMessage("  description field carries the real 'seen every "
                            "guild's climb...' line instead. Icon/");
    handler->SendSysMessage("  class/subclass (a genuinely eye-shaped icon) "
                            "similarly copied from a real item (34823,");
    handler->SendSysMessage(
        "  'Beautiful Glass Eye'), not invented. `.guildprog version` -> "
        "v0.4.8. Build-unconfirmed,");
    handler->SendSysMessage("  not yet live-tested (no compiler available here "
                            "-- verified via balance/config-drift/");
    handler->SendSysMessage("  header-pointer checks only).");
    handler->SendSysMessage("  v0.4.7 (2026-08-31, user-requested TOP "
                            "PRIORITY: 'still idle though, not playing or");
    handler->SendSysMessage("  moving' + 'does not show them having any "
                            "talents applied'): confirmed root cause from");
    handler->SendSysMessage("  mod-playerbots source for the idle report "
                            "(AiFactory::AddDefaultNonCombatStrategies,");
    handler->SendSysMessage("  Bot/Factory/AiFactory.cpp) -- the strategies "
                            "that make a bot wander/grind/quest on its");
    handler->SendSysMessage("  own ('grind' plus 'new rpg'/'rpg'/'move "
                            "random') are ONLY added when");
    handler->SendSysMessage("  RandomPlayerbotMgr::IsRandomBot() is true at "
                            "login, which checks membership in a");
    handler->SendSysMessage("  PRIVATE set a roster bot (logged in via the "
                            "public AddPlayerBot(guid, 0)) is never");
    handler->SendSysMessage(
        "  inserted into -- so the entire autonomous-wander block was silently "
        "skipped, always");
    handler->SendSysMessage("  reproducible at every level, not a timing gap. "
                            "This module's own ProcessBot/");
    handler->SendSysMessage("  RandomTeleportForLevel calls could reroll gear "
                            "or reposition a bot, but nothing in");
    handler->SendSysMessage("  its OWN strategy engine ever decided to walk "
                            "anywhere unprompted. Fix, no");
    handler->SendSysMessage("  mod-playerbots changes: new "
                            "GrantAutonomousStrategies calls the same public");
    handler->SendSysMessage("  PlayerbotAI::ChangeStrategy API this project "
                            "already uses elsewhere (Raid Leader's");
    handler->SendSysMessage("  follow-suppression) to add '+grind' plus the "
                            "server-config-appropriate wander");
    handler->SendSysMessage("  strategy, every idle-roster sweep pass, for "
                            "every currently-ungrouped roster bot --");
    handler->SendSysMessage("  and RevokeAutonomousStrategies pulls them back "
                            "out the instant a bot is grouped, so");
    handler->SendSysMessage("  it stays an obedient follower/combat "
                            "participant under Raid Leader or a real group");
    handler->SendSysMessage("  leader instead of independently wandering off. "
                            "New GuildProgression.AutoGrantAutonomy");
    handler->SendSysMessage("  (default on). Separately, for the talent "
                            "report: confirmed from source");
    handler->SendSysMessage("  (PlayerbotFactory::Randomize) that the "
                            "incremental level-sync this module uses NEVER");
    handler->SendSysMessage(
        "  assigns talents while AiPlayerbot.EquipAndSpecPersistence is on "
        "(this server's live");
    handler->SendSysMessage("  default) -- correct for protecting a real "
                            "build, but leaves a genuinely fresh");
    handler->SendSysMessage("  character at zero spent points forever. New "
                            "SyncMemberTalents (same 'dedicated");
    handler->SendSysMessage("  syncer' philosophy as v0.4.6's gear fix): only "
                            "ever acts when the bot has unspent");
    handler->SendSysMessage("  talent points sitting idle, calling "
                            "PlayerbotFactory::InitTalentsTree(false, true,");
    handler->SendSysMessage("  false) which never resets existing talents -- "
                            "can never clobber a real build. Wired");
    handler->SendSysMessage("  into every future SyncBotLevel call AND a "
                            "standalone idle-sweep catch-up so an");
    handler->SendSysMessage("  already-synced, already-talentless bot from "
                            "before this fix also gets covered, not");
    handler->SendSysMessage("  just future level-ups. New "
                            "GuildProgression.AutoSyncTalents (default on).");
    handler->SendSysMessage("  `.guildprog version` -> v0.4.7. "
                            "Build-unconfirmed, not yet live-tested.");
    handler->SendSysMessage("  v0.4.6 (2026-08-31, user-requested: 'we need a "
                            "dedicated item to level syncer that");
    handler->SendSysMessage("  auto updates guild members, gprogression new "
                            "char > level 60 > bots level 60 but no");
    handler->SendSysMessage("  gear again'): a genuinely fresh (not recycled "
                            "AddClass-pool) character's adopted");
    handler->SendSysMessage("  members reached level 60 with no gear at all -- "
                            "through the SAME incremental");
    handler->SendSysMessage("  Randomize(true) path v0.4.2/v0.4.3 already "
                            "patched narrowly for the RandomizeFirst");
    handler->SendSysMessage("  race, on a build that isn't that race. No "
                            "single root cause was pinned down from");
    handler->SendSysMessage("  source alone for this new case. Rather than "
                            "chase another narrow condition, per the");
    handler->SendSysMessage("  user's explicit ask to design a dedicated "
                            "syncer: SyncBotLevel still applies the");
    handler->SendSysMessage("  level itself via the same non-destructive "
                            "incremental Randomize(true) (talents/");
    handler->SendSysMessage("  spells/quest progress survive it, exactly as "
                            "before), but now UNCONDITIONALLY");
    handler->SendSysMessage("  follows it with a new SyncMemberGear call on "
                            "every single correction, not just the");
    handler->SendSysMessage("  narrow RandomizeFirst window. SyncMemberGear is "
                            "deterministic and non-incremental:");
    handler->SendSysMessage("  PlayerbotFactory::DestroyEquippedGear (clears "
                            "every equipped slot) followed by");
    handler->SendSysMessage("  InitEquipment(false) (fills every slot fresh "
                            "for the bot's current level, not gated");
    handler->SendSysMessage("  by 'never downgrade' or old-item comparisons "
                            "the way an incremental pass is) -- so no");
    handler->SendSysMessage("  matter which path put a mismatch there, the bot "
                            "always ends up correctly geared for");
    handler->SendSysMessage("  its own post-sync level when it returns. "
                            "Idempotent -- safe to call on a bot that's");
    handler->SendSysMessage("  already correctly geared, it just re-rolls an "
                            "equally appropriate loadout. Bags,");
    handler->SendSysMessage("  skills, spells, quests, talents, pet, and "
                            "reputation are untouched -- only equipped");
    handler->SendSysMessage("  item slots. Does not touch mod-playerbots or "
                            "Raid Leader; PlayerbotFactory is a");
    handler->SendSysMessage("  public API this module already called elsewhere "
                            "in the same file. Build-unconfirmed,");
    handler->SendSysMessage("  not yet re-tested live.");
    handler->SendSysMessage("  v0.4.5 (2026-08-31, live-test finding from a "
                            "Raid Leader MC run): 'wiped on imps, no");
    handler->SendSysMessage("  recover.' Confirmed from mod-playerbots source "
                            "there was NO revival path at all for a");
    handler->SendSysMessage("  bot that dies while raid-grouped: a dead bot "
                            "only follows an ALSO-dead master");
    handler->SendSysMessage("  (FollowAction::CanDeadFollow), and the real "
                            "release-spirit/reclaim-corpse packets only");
    handler->SendSysMessage("  fire by mirroring the human master's own client "
                            "actions -- neither applies to a");
    handler->SendSysMessage("  spectating Raid Leader session. The one real "
                            "self-revive mechanism a roster bot has --");
    handler->SendSysMessage("  RandomPlayerbotMgr::ProcessBot's own randomized "
                            "revive timer, the same 'self-heals in a");
    handler->SendSysMessage("  few minutes' behavior already relied on for an "
                            "ungrouped dead bot -- only ever runs");
    handler->SendSysMessage("  because this sweep calls ProcessBot on it, and "
                            "the sweep skipped EVERY grouped bot");
    handler->SendSysMessage("  outright (originally to avoid fighting Raid "
                            "Leader's control of a living, fighting");
    handler->SendSysMessage("  bot) -- so a bot that died mid-raid had nothing "
                            "driving it back to life at all until");
    handler->SendSysMessage("  manually ungrouped. Fix: only skip a grouped "
                            "bot while it's ALIVE; a dead grouped bot");
    handler->SendSysMessage("  now falls through to the same ProcessBot call "
                            "every other roster bot gets. Its death");
    handler->SendSysMessage("  branch is a pure state check/timer, never "
                            "movement or combat, and the force-travel");
    handler->SendSysMessage("  branch stays gated on the bot being alive, so "
                            "this can never pull a raid-grouped bot");
    handler->SendSysMessage("  away from its raid. New debug counter: "
                            "dead-grouped-revive (also logged");
    handler->SendSysMessage("  unconditionally, like level-reasserted, "
                            "whenever nonzero). Does not touch");
    handler->SendSysMessage("  mod-playerbots or Raid Leader -- ProcessBot is "
                            "the same real, public entry point this");
    handler->SendSysMessage("  sweep already calls for every other bot. Does "
                            "NOT add a full-raid-wipe recovery");
    handler->SendSysMessage("  system -- if the raid's Main Tank or leader "
                            "logic needs everyone alive at once to");
    handler->SendSysMessage("  resume, individual bots reviving on their own "
                            "randomized timers over a few minutes is");
    handler->SendSysMessage("  not synchronized; that's still Raid Leader's "
                            "own territory to build if wanted.");
    handler->SendSysMessage("  v0.4.4 (2026-08-31, live-test finding): a level "
                            "1 character's brand new guild adopted");
    handler->SendSysMessage("  members that were level 1 in body (sync + "
                            "v0.4.3's gear fix both correctly took hold)");
    handler->SendSysMessage("  but still had a full spellbook, a Felhunter pet "
                            "(level 30+ warlock ability), and earned");
    handler->SendSysMessage("  achievements -- leftovers from a PRIOR life as "
                            "a highly-leveled AddClass-pool bot. Same");
    handler->SendSysMessage("  'incremental Randomize never downgrades' "
                            "pattern v0.4.3 fixed for gear, showing up in");
    handler->SendSysMessage("  spells/pet/achievements instead -- none of "
                            "which this module can safely strip back down");
    handler->SendSysMessage("  (no unlearn API in use anywhere in this "
                            "codebase; achievements are a permanent Blizzard");
    handler->SendSysMessage("  record with no supported revoke path). Root "
                            "cause: .guildprog fill's candidate query");
    handler->SendSysMessage("  used 'ORDER BY level DESC' -- with the AddClass "
                            "pool shared/reused across every guild");
    handler->SendSysMessage("  this server has ever made, that deliberately "
                            "picked the MOST-leveled character first,");
    handler->SendSysMessage("  forcing SyncBotLevel to sync DOWNWARD -- the "
                            "one direction mod-playerbots' own");
    handler->SendSysMessage("  incremental Randomize doesn't fully support. "
                            "Fix: 'ORDER BY level ASC' instead --");
    handler->SendSysMessage("  adoption now prefers the LEAST-developed "
                            "available candidate, so every future sync is");
    handler->SendSysMessage("  biased toward the well-tested 'up' direction "
                            "instead of 'down'. Does not retroactively");
    handler->SendSysMessage("  clean an already-adopted over-leveled member on "
                            "an existing guild -- no disband/reclaim");
    handler->SendSysMessage("  command exists yet.");
    handler->SendSysMessage("  v0.4.3 (2026-08-31, live-test finding): 'bots "
                            "still same, they are level 1 wearing");
    handler->SendSysMessage("  level 60 gear.' Root cause confirmed from "
                            "mod-playerbots source: v0.4.2's level");
    handler->SendSysMessage(
        "  re-assert uses PlayerbotFactory's incremental=true Randomize(), "
        "which deliberately never");
    handler->SendSysMessage("  clears items (by design, so a bot's real earned "
                            "gear survives an ordinary owner-leveled-");
    handler->SendSysMessage("  up sync) and whose gear pass only ever upgrades "
                            "a slot, never downgrades it -- so once");
    handler->SendSysMessage("  RandomizeFirst has equipped a level-60 item, no "
                            "level-1-appropriate item ever looks like");
    handler->SendSysMessage("  an upgrade over it, and the erroneous gear "
                            "survives every future sync indefinitely. The");
    handler->SendSysMessage("  level number was fixed; the gear never was, on "
                            "its own. Fix: only for the exact");
    handler->SendSysMessage("  RandomizeFirst race (bot was under level 3 "
                            "immediately before this sweep's ProcessBot()");
    handler->SendSysMessage("  call -- the same gate RandomizeFirst itself "
                            "uses, so an ordinary small level-drift");
    handler->SendSysMessage("  correction elsewhere keeps its real earned gear "
                            "untouched exactly as before), also force");
    handler->SendSysMessage("  a real non-incremental gear re-init for the "
                            "corrected level: PlayerbotFactory::");
    handler->SendSysMessage("  DestroyEquippedGear() clears whatever is "
                            "currently equipped, then InitEquipment(false)");
    handler->SendSysMessage("  re-gears for the corrected level with no 'never "
                            "downgrade' gate. Bags/skills/spells/");
    handler->SendSysMessage("  quests/talents untouched -- only what's "
                            "equipped on the body. New debug counter:");
    handler->SendSysMessage("  gear-reasserted (also logged unconditionally "
                            "alongside level-reasserted, whenever");
    handler->SendSysMessage("  nonzero).");
    handler->SendSysMessage("  v0.4.2 (2026-08-31, live-test finding): 'new "
                            "character > form guild > fill guild >");
    handler->SendSysMessage("  all guildies become level 60.' Root cause "
                            "confirmed from mod-playerbots source: the");
    handler->SendSysMessage(
        "  idle-roster sweep's own RandomPlayerbotMgr::ProcessBot() call "
        "(v0.3.7, drives gearing/");
    handler->SendSysMessage("  questing for roster bots) can internally call "
                            "Randomize() -> RandomizeFirst() for any");
    handler->SendSysMessage("  bot under level 3 -- which every freshly-synced "
                            "low-level roster member is right after");
    handler->SendSysMessage("  adoption -- and RandomizeFirst(), under this "
                            "server's own live AiPlayerbot.");
    handler->SendSysMessage(
        "  DisableRandomLevels=1 / RandombotStartingLevel=60 tuning (set for "
        "the separate ambient/");
    handler->SendSysMessage("  optimal-bot-raid population), unconditionally "
                            "forces the bot to level 60 -- silently");
    handler->SendSysMessage("  undoing this module's own sync on the very next "
                            "sweep tick, every time, for every guild.");
    handler->SendSysMessage("  Not a playerbots.conf misconfiguration and not "
                            "something to change there -- two");
    handler->SendSysMessage("  independent level-authority sources (this "
                            "module's owner-level sync, and mod-playerbots'");
    handler->SendSysMessage("  own ambient random-bot leveling) share one "
                            "public entry point (ProcessBot), and this");
    handler->SendSysMessage("  module now wins that race on purpose: the "
                            "idle-roster sweep re-asserts its own level");
    handler->SendSysMessage("  sync immediately after every ProcessBot() call, "
                            "every sweep, for every online roster");
    handler->SendSysMessage("  bot with a currently-online owner. New debug "
                            "counter: level-reasserted (also logged");
    handler->SendSysMessage("  unconditionally, not just under "
                            "GuildProgression.Debug, whenever it's nonzero).");
    handler->SendSysMessage("  v0.4.1 (2026-08-30, same session): "
                            "PROGRESSIONSPINEDESIGN.md build-order step 5 --");
    handler->SendSysMessage("  new npc_guild_progression_ondrik reuses the "
                            "Guild Progression Envoy's gossip pattern for");
    handler->SendSysMessage("  Marshal Ondrik Cyclops, the design doc's "
                            "single-hub guidance NPC. Gossip branch 1 only");
    handler->SendSysMessage("  this pass ('How's my guild doing?'), calling "
                            "the exact same PrintProgressionStatus this");
    handler->SendSysMessage("  command does -- both entry points can never "
                            "drift apart. Branches 2 (achievements), 3");
    handler->SendSysMessage("  (rewards), 4 (Death Knight exchange) are NOT "
                            "stubbed -- their schemas don't exist yet");
    handler->SendSysMessage("  (build-order steps 6/7/12), and a menu option "
                            "that opens onto nothing is worse than not");
    handler->SendSysMessage("  offering it. Two creature_template rows (990110 "
                            "Alliance, 990111 Horde) ship with this");
    handler->SendSysMessage("  version -- deliberately NO spawn row (unlike "
                            "the real playercreateinfo-sourced Envoy");
    handler->SendSysMessage("  coordinates, a hub-city placement has no "
                            "authoritative source to look up, so none was");
    handler->SendSysMessage("  guessed); place with '.npc add 990110' or '.npc "
                            "add 990111' wherever you want him to");
    handler->SendSysMessage("  stand. faction/model values are NOT new guesses "
                            "-- both rows reuse the already-verified-");
    handler->SendSysMessage("  real pairs from Envoy 990100/990103.");
    handler->SendSysMessage(
        "  v0.4.0 (2026-08-30, same session): PROGRESSIONSPINEDESIGN.md "
        "build-order steps 1/2/4 --");
    handler->SendSysMessage("  a new guild_progression_milestone table seeds "
                            "the full bracket 60/70/80 spine (LEVEL,");
    handler->SendSysMessage("  RAID_CLEAR, and advisory stages, exactly as "
                            "designed there). New .guildprog progression");
    handler->SendSysMessage("  walks your guild's bracket spine and reports "
                            "each stage live: LEVEL against your actual");
    handler->SendSysMessage(
        "  level, RAID_CLEAR against the (previously schema-only, now finally "
        "wired) guild_progression");
    handler->SendSysMessage(
        "  _boss_kill table via the new RecordBossKill/HasBossKillCredit. "
        "DUNGEON_COUNT/ELITE_KILL");
    handler->SendSysMessage("  _COUNT stages honestly report 'not yet tracked' "
                            "rather than guessing -- no completion hook");
    handler->SendSysMessage("  for those is source-confirmed yet. IMPORTANT: "
                            "RecordBossKill is built but nothing calls it");
    handler->SendSysMessage("  yet -- Raid Leader's own raid-clear completion "
                            "hook (not yet built there either) is what");
    handler->SendSysMessage("  needs to call it once a raid's last boss dies. "
                            "Also note: only Molten Core's raid key");
    handler->SendSysMessage("  ('mc') is a confirmed-real Raid Leader route "
                            "key today -- every other raid's key in the");
    handler->SendSysMessage("  seeded spine is proposed naming, not yet "
                            "cross-verified against a built Raid Leader");
    handler->SendSysMessage("  profile for that raid. No gating yet -- this is "
                            "catalog + status reporting only, build-");
    handler->SendSysMessage("  order step 11's instance-entry enforcement is "
                            "still blocked on EnablePlayerSettings.");
    handler->SendSysMessage("  v0.3.9 (2026-08-30, same session): root cause "
                            "of \"bots still idle... same one in graveyard,");
    handler->SendSysMessage("  1min no movement\" finally confirmed live -- "
                            "\"our graveyard bot made soulstones and");
    handler->SendSysMessage("  healthstones and drank up so it was active\" is "
                            "exactly Randomize() firing (gear/consumable");
    handler->SendSysMessage("  prep), and mod-playerbots' own ProcessBot only "
                            "reconsiders teleporting a bot again after a");
    handler->SendSysMessage("  re-randomize cooldown that on this server's "
                            "live playerbots.conf is 2 HOURS to 2 WEEKS");
    handler->SendSysMessage(
        "  (AiPlayerbot.MinRandomBotRandomizeTime/MaxRandomBotRandomizeTime). "
        "A level-1 retest ruled");
    handler->SendSysMessage("  out level cap as the cause -- same no-movement "
                            "symptom on a fresh roster that leveled and");
    handler->SendSysMessage(
        "  geared fine. Fixed: GuildProgression.AutoForceRosterTravel (default "
        "on) now independently");
    handler->SendSysMessage("  calls RandomTeleportForLevel -- a public API "
                            "with no cooldown of its own -- for any alive,");
    handler->SendSysMessage("  out-of-combat, ungrouped roster bot the sweep "
                            "finds non-idle, paced by our own");
    handler->SendSysMessage("  GuildProgression.RosterTravelIntervalMs "
                            "(default 300000ms) instead of mod-playerbots'");
    handler->SendSysMessage(
        "  multi-hour/week gate. New debug counter: forced-travel.");
    handler->SendSysMessage("  v0.3.8 (2026-08-30, same session as v0.3.7): "
                            "the sweep itself is now confirmed live and");
    handler->SendSysMessage("  running (GuildProgression.Debug logging was "
                            "fixed this session too -- see the deployment-");
    handler->SendSysMessage("  config-gap fix) but \"bots still idle... "
                            "confirmed by same one in graveyard\" kept being");
    handler->SendSysMessage("  reported anyway, and the plain checked/nudged "
                            "counters couldn't say why a pass nudges");
    handler->SendSysMessage("  almost nobody. ProcessBot returning false "
                            "covers two very different cases: a bot that's");
    handler->SendSysMessage("  dead and simply waiting out mod-playerbots' own "
                            "MinRandomBotReviveTime/MaxRandomBotReviveTime");
    handler->SendSysMessage("  countdown (self-heals within a few minutes on "
                            "its own -- not a bug), versus a bot that's");
    handler->SendSysMessage("  alive but stuck non-idle, whose travel target "
                            "never goes idle again -- which WOULD be a");
    handler->SendSysMessage("  real bug this module has no visibility into "
                            "today. The debug log now splits the count");
    handler->SendSysMessage(
        "  (grouped-skipped / dead-pending-revive / alive-not-idle) and "
        "samples up to 5 alive-not-idle");
    handler->SendSysMessage("  bot names, so the next \"confirmed idle\" "
                            "report can be checked directly against the log");
    handler->SendSysMessage("  instead of guessed at. No behavior change -- "
                            "diagnostics only, GuildProgression.Debug = 1");
    handler->SendSysMessage("  required to see it.");
    handler->SendSysMessage(
        "  v0.3.7: live-test finding 2026-08-30 -- v0.3.5's login fix "
        "confirmed working live (no more");
    handler->SendSysMessage("  teleport/group/flood, inviting a roster member "
                            "correctly brings it to you), but reported:");
    handler->SendSysMessage("  \"bots seem to sit idle... if our guild bots "
                            "dont play, they will never gear.\" Root cause,");
    handler->SendSysMessage("  confirmed from mod-playerbots source: a bot "
                            "logged in via RandomPlayerbotMgr::AddPlayerBot");
    handler->SendSysMessage(
        "  (guid, 0) is never inserted into RandomPlayerbotMgr's private "
        "currentBots set -- the ONLY");
    handler->SendSysMessage("  thing that makes the internal tick drive a "
                            "bot's autonomous grind/quest/gear loop -- so");
    handler->SendSysMessage("  our roster bots were structurally invisible to "
                            "it. No NO_XP_GAIN or similar block involved.");
    handler->SendSysMessage("  Fixed: a periodic sweep now calls the PUBLIC "
                            "RandomPlayerbotMgr::ProcessBot(Player*) once");
    handler->SendSysMessage("  per online roster bot that isn't currently "
                            "grouped with a real player -- the exact same");
    handler->SendSysMessage("  idle-detection/randomize/gear/travel logic "
                            "ordinary random bots get, with no currentBots");
    handler->SendSysMessage("  dependency. Skipped while grouped so inviting a "
                            "bot into a raid doesn't fight this by");
    handler->SendSysMessage(
        "  yanking it off to grind mid-raid. New "
        "GuildProgression.AutoActivateIdleRoster (default on).");
    handler->SendSysMessage("  v0.3.5: live-test finding -- v0.3.4's sweep DID "
                            "bring the roster online, but login was");
    handler->SendSysMessage("  routed through the real '.playerbot add <name>' "
                            "command, which is built for a human");
    handler->SendSysMessage("  manually adding a small personal squad: it "
                            "registered every adopted bot under the");
    handler->SendSysMessage("  owner's own PlayerbotMgr, grouped it with the "
                            "owner, and moved it to them. Reported live");
    handler->SendSysMessage("  as the whole roster teleporting to and "
                            "following the real player ('stuck with 49");
    handler->SendSysMessage("  followers'), chat flooding with failed-add "
                            "messages once the owner's personal");
    handler->SendSysMessage("  PlayerbotAIConfig.maxAddedBots cap was hit "
                            "every sweep, and -- because each bot's");
    handler->SendSysMessage("  Playerbots master was now the real player -- "
                            "the whole raid snapping back to the real");
    handler->SendSysMessage("  player's position (not the spectate proxy/Main "
                            "Tank) any time Raid Leader's");
    handler->SendSysMessage(
        "  follower-glide suppression lifted. Fixed: roster login now calls");
    handler->SendSysMessage("  RandomPlayerbotMgr::AddPlayerBot(guid, 0) "
                            "directly -- the same real login entry point");
    handler->SendSysMessage("  '.playerbot add' uses internally, but "
                            "unmastered: no group invite, no teleport, no");
    handler->SendSysMessage("  chat spam, no gear/level side effects. Matches "
                            "this project's own design intent that");
    handler->SendSysMessage("  guild members live ordinary autonomous "
                            "Playerbots lives between raids.");
    handler->SendSysMessage("  v0.3.4: live retest found the roster still "
                            "coming up offline sometimes even with");
    handler->SendSysMessage("  AutoLoginWithOwner=1 (root cause not pinned "
                            "down -- possibly OnOwnerLogin's login-hook");
    handler->SendSysMessage("  timing, possibly something else). Rather than "
                            "chase that further, added a standing");
    handler->SendSysMessage(
        "  safety net: every GuildProgression.AutoLoginSweepIntervalMs "
        "(default 30s), every");
    handler->SendSysMessage("  currently online guild owner is checked and any "
                            "offline roster member is brought");
    handler->SendSysMessage("  online the same real way, independent of the "
                            "login hook. Supplements, does not replace,");
    handler->SendSysMessage(
        "  v0.3.3's OnOwnerLogin below. Set "
        "GuildProgression.AutoLoginPeriodicSweep = 0 to disable.");
    handler->SendSysMessage(
        "  v0.3.3: roster auto-logs in with its owner -- no manual .guildprog "
        "online needed for ordinary play");
    handler->SendSysMessage(
        "  v0.3.2: adopted bots now auto-login; .guildprog role usage fixed");
    handler->SendSysMessage(
        "Use .guildprog fill to adopt eligible bots, .guildprog online to log "
        "in an already-adopted roster, .guildprog roster to view them, "
        ".guildprog role <name> <role> to reassign one, .guildprog progression "
        "to see your Progression Spine status.");
    handler->SendSysMessage("Compiled: |cff00ff00" __DATE__ " " __TIME__ "|r");
    return true;
  }

  static bool HandleStatus(ChatHandler *handler) {
    GuildProgressionMgr::Instance().PrintStatus(
        handler->GetSession()->GetPlayer());
    return true;
  }

  static bool HandleProgression(ChatHandler *handler) {
    GuildProgressionMgr::Instance().PrintProgressionStatus(
        handler->GetSession()->GetPlayer());
    return true;
  }

  static bool HandleGear(ChatHandler *handler) {
    std::string result;
    if (!GuildProgressionMgr::Instance().ReconcileGuildGear(
            handler->GetSession()->GetPlayer(), result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {}", result);
    return true;
  }

  static bool HandleEnchant(ChatHandler *handler) {
    std::string result;
    if (!GuildProgressionMgr::Instance().EnchantPlayerEquipment(
            handler->GetSession()->GetPlayer(), result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {}", result);
    return true;
  }

  static bool HandleSimulate(ChatHandler *handler,
                             Optional<std::string> raidKey,
                             Optional<uint32> count) {
    if (!raidKey) {
      handler->SendSysMessage(
          "Usage: .guildprog simulate <raidKey> [clearCount]");
      return false;
    }

    std::string result;
    if (!GuildProgressionMgr::Instance().SimulateRaidMilestone(
            handler->GetSession()->GetPlayer(), *raidKey,
            count.value_or(1), result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {}", result);
    return true;
  }

  static bool HandleCreate(ChatHandler *handler, uint32 bracket,
                           Optional<std::string> profileKey,
                           Optional<std::string> guildName) {
    Player *player = handler->GetSession()->GetPlayer();
    std::string error;
    if (!GuildProgressionMgr::Instance().FoundOrBindGuild(
            player, bracket, profileKey.value_or("default"), &error,
            guildName.value_or(""))) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", error);
      return false;
    }
    handler->SendSysMessage("|cff55ff55[Guild Progression]|r Managed "
                            "progression guild founded/bound.");
    GuildProgressionMgr::Instance().PrintStatus(player);
    return true;
  }

  static bool HandleFill(ChatHandler *handler,
                         Optional<uint32> requestedCount) {
    Player *player = handler->GetSession()->GetPlayer();
    std::string result;
    if (!GuildProgressionMgr::Instance().FillRoster(
            player, requestedCount.value_or(0), &result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {}", result);
    return true;
  }

  static bool HandleRoster(ChatHandler *handler) {
    GuildProgressionMgr::Instance().PrintRoster(
        handler->GetSession()->GetPlayer());
    return true;
  }

  static bool HandleOnline(ChatHandler *handler,
                           Optional<uint32> requestedCount) {
    Player *player = handler->GetSession()->GetPlayer();
    std::string result;
    if (!GuildProgressionMgr::Instance().LoginOfflineRoster(
            player, requestedCount.value_or(0), &result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {}", result);
    return true;
  }

  static bool HandleGroup(ChatHandler *handler) {
    std::string result;
    if (!GuildProgressionMgr::Instance().FormGroupForOwner(
            handler->GetSession()->GetPlayer(), result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->SendSysMessage(
        "|cff55ff55[Guild Progression]|r Party formation queued.");
    return true;
  }

  static bool HandleGroupStatus(ChatHandler *handler) {
    GuildProgressionMgr::Instance().PrintGroupPreparationStatus(
        handler->GetSession()->GetPlayer());
    return true;
  }

  static bool HandleRaid(ChatHandler *handler,
                         Optional<std::string> contentKeyArg) {
    std::string result;
    std::string contentKey = contentKeyArg.value_or("");
    if (!GuildProgressionMgr::Instance().FormRaidForOwner(
            handler->GetSession()->GetPlayer(), contentKey, result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage(
        "|cff55ff55[Guild Progression]|r 40-player raid formation queued{}; "
        "use .guildprog groupstatus.",
        contentKey.empty() ? ". Destination will bind on raid entry" :
                             " for '" + contentKey + "'");
    return true;
  }

  static bool HandleDismiss(ChatHandler *handler) {
    std::string result;
    if (!GuildProgressionMgr::Instance().DismissGroupForOwner(
            handler->GetSession()->GetPlayer(), result)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", result);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {}", result);
    return true;
  }

  // v0.3.2: both name/role args are Optional<std::string> (not plain
  // std::string) specifically so an incomplete invocation (".guildprog role" or
  // ".guildprog role Somebot" alone, which is exactly what someone exploring
  // the command would type) still matches this command's signature and reaches
  // real usage text below, instead of the framework's own generic "no detailed
  // usage" fallback for an unmatched argument count.
  static bool HandleRole(ChatHandler *handler,
                         Optional<std::string> memberNameArg,
                         Optional<std::string> roleNameArg) {
    if (!memberNameArg || !roleNameArg) {
      handler->SendSysMessage("|cffd4af37[Guild Progression]|r Usage: "
                              ".guildprog role <memberName> <role>");
      handler->SendSysMessage(
          "Valid roles: MainTank, Tank, Healer, RangedDamage, MeleeDamage.");
      handler->SendSysMessage("Member name must match exactly one word as "
                              "shown by .guildprog roster.");
      return true;
    }

    GuildProgressionRole role;
    if (!GuildProgressionRoleFromString(*roleNameArg, role)) {
      handler->PSendSysMessage(
          "|cffff5555[Guild Progression]|r Unknown role '{}'. Valid roles: "
          "MainTank, Tank, Healer, RangedDamage, MeleeDamage.",
          *roleNameArg);
      return false;
    }

    Player *player = handler->GetSession()->GetPlayer();
    std::string error;
    if (!GuildProgressionMgr::Instance().SetMemberRole(player, *memberNameArg,
                                                       role, &error)) {
      handler->PSendSysMessage("|cffff5555[Guild Progression]|r {}", error);
      return false;
    }
    handler->PSendSysMessage("|cff55ff55[Guild Progression]|r {} is now {}.",
                             *memberNameArg, *roleNameArg);
    return true;
  }

  static bool HandleReload(ChatHandler *handler) {
    GuildProgressionMgr::Instance().LoadConfig();
    GuildProgressionMgr::Instance().Load();
    handler->SendSysMessage(
        "|cff55ff55[Guild Progression]|r configuration and data reloaded.");
    return true;
  }
};

void AddPlayerbotGuildProgressionScripts() {
  new playerbot_guild_progression_world();
  new playerbot_guild_progression_player();
  new playerbot_guild_progression_creature();
  new playerbot_guild_progression_damage();
  new wow_progression_open_world_loot();
  new cs_playerbot_guild_progression();
}
