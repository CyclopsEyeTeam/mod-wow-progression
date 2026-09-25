#pragma once

#include "GuildProgressionTypes.h"

#include <map>
#include <set>
#include <string>
#include <vector>

class Player;
class Creature;
struct MapEntry;

struct GuildProgressionStatusSnapshot {
  uint32 managedGuildId = 0;
  uint32 ownerGuidLow = 0;
  uint32 realGuildId = 0;
  std::string guildName;
  uint32 bracket = 60;
  std::string plannedRaidKey;
  std::string plannedRaidName;
  uint32 clearCount = 0;
  uint32 requiredClears = 0;
  std::string nextObjective;
  std::string nextUnlock;
  uint32 guildGearStage = 0;
  std::string guildGearTier;
  uint32 rosterTotal = 0;
  uint32 rosterActive = 0;
  uint32 rosterBench = 0;
  uint32 rosterVeteran = 0;
  uint32 rosterOnline = 0;
  uint32 rosterAlive = 0;
  uint32 rosterGrouped = 0;
};

// One target slot in a resolved roster composition: "this many of this class in
// this role." Pure data, used only inside GuildProgressionMgr's adoption logic.
struct GuildProgressionSlotTarget {
  GuildProgressionRole role;
  uint8 playerClass;
  uint32 count;
};

struct GuildProgressionConfig {
  bool enable = true;
  bool debug = false;
  uint32 defaultBracket = 60;

  // Phase 2: when true, every bound-and-online roster member is snapped to the
  // guild owner's current level (PlayerbotFactory + GiveLevel, non-destructive
  // — gear/talents/progress are preserved) the moment the owner levels up, and
  // once at adoption time for members who are online right then. Matches the
  // user's "Direct sync" choice over a config-driven cap or a manual command.
  bool levelSync = true;

  // v0.3.2: adoption alone never puts a character into the world --
  // AddClass-pool accounts are deliberately exempt from RandomPlayerbotMgr's
  // own automatic login/churn cycle (that's what keeps their identity stable),
  // so nothing else ever logs them in. When true, FillRoster/AdoptMember brings
  // a freshly adopted bot online immediately (if its guild owner is in the
  // world), through the same real ".playerbot add <name>" command path. See
  // also .guildprog online, which catches up members adopted before this
  // existed.
  bool autoLoginOnAdopt = true;

  // v0.3.3: `.guildprog online` (v0.3.2) proved the login mechanism works but
  // still required the player to remember to run it -- reported live: roster
  // members stayed offline across ordinary play sessions unless manually caught
  // up. When true, every time a guild owner logs in, any of their bound roster
  // members who are not already online are brought online the same real way
  // (see BringMemberOnline/LoginOfflineRoster). This is the actual "if the
  // player is on, the guild should be on" behavior; autoLoginOnAdopt above only
  // covers the moment of adoption itself.
  bool autoLoginWithOwner = true;

  // v0.3.4 (live-test finding, 2026-08-30): reported live that OnOwnerLogin's
  // roster still came up offline across a login the user expected it to catch
  // -- whether that was PLAYERHOOK_ON_LOGIN not firing before the roster/member
  // maps were ready, some other one-shot timing gap, or simply a login this
  // build predates, is not pinned down yet, and probably isn't worth chasing
  // further -- a login is a single instant to catch, while a periodic sweep
  // only has to succeed once per interval. When true (and autoLoginWithOwner is
  // also true), a periodic world-tick sweep (see
  // GuildProgressionMgr::OnWorldUpdate) independently checks every currently
  // online guild owner and brings their offline roster members online the same
  // real way -- a standing safety net under the login hook, not a replacement
  // for it: the login hook still fires immediately on login, this just also
  // catches whatever it misses, on the next sweep at most
  // autoLoginSweepIntervalMs later.
  bool autoLoginPeriodicSweep = true;

  // How often the periodic sweep above runs, in milliseconds. Kept well above
  // the coordinator-tick cadence this project otherwise favors
  // (RaidLeader.UpdateIntervalMs = 500) on purpose -- this walks every online
  // player and does real character-login work per owner found, not cheap
  // per-tick bookkeeping, so it default to a much slower cadence.
  uint32 autoLoginSweepIntervalMs = 30000;

  // v0.3.7: closes the gap live-tested 2026-08-30 -- "bots seem to sit idle...
  // the problem is gearing really, if our guild bots dont play, they will never
  // gear." Root cause (confirmed from mod-playerbots source): a bot logged in
  // via RandomPlayerbotMgr::AddPlayerBot(guid, 0) (see BringMemberOnline below)
  // is NOT inserted into RandomPlayerbotMgr's private currentBots set -- that
  // set is only populated by its own AddRandomBots()/GetBots() paths -- so our
  // guild bots are structurally invisible to the tick that drives every random
  // bot's autonomous grind/quest/gear loop (ProcessBot(uint32), private, gated
  // on currentBots membership via IsRandomBot()). They log in successfully
  // (v0.3.5 fixed that) but then just... stand there. No NO_XP_GAIN or similar
  // flag is involved -- confirmed from source, not a mechanical leveling block,
  // just nothing ever nudging them.
  //
  // Fix: RandomPlayerbotMgr::ProcessBot(Player*) (note: the PUBLIC
  // Player*-overload, not the private uint32-overload the internal tick uses)
  // is the exact same idle-detection/ Randomize/RandomTeleportForLevel logic,
  // and it takes no currentBots dependency at all -- it's a legitimate public
  // entry point. When true, the periodic sweep (same OnWorldUpdate cadence as
  // the login sweep above) calls it once per online guild roster bot that is
  // NOT currently grouped with a real player -- deliberately skipped while
  // grouped, so inviting a bot into a raid (which already works today per
  // live-test) doesn't fight this nudge by randomly teleporting/re-gearing
  // someone the human is actively using mid-raid. ProcessBot itself
  // self-throttles per bot via mod-playerbots' own event-timer system
  // (randomize/teleport cooldowns), so calling it on every sweep is safe and
  // cheap, not spammy.
  bool autoActivateIdleRoster = true;

  // v0.3.9 (2026-08-30, live-test finding -- a specific roster bot confirmed
  // stuck at a graveyard for over a minute, "made soulstones and healthstones
  // and drank up so it was active" but never actually moved): confirmed from
  // mod-playerbots source that autoActivateIdleRoster's own ProcessBot call is
  // gated behind TWO of mod-playerbots' own internal event timers, not just
  // one. The FIRST idle detection for a bot only calls Randomize() --
  // gear/consumable prep, which is exactly the soulstone/healthstone/drink
  // activity observed -- and arms a re-randomize cooldown of
  // AiPlayerbot.MinRandomBotRandomizeTime..MaxRandomBotRandomizeTime
  // (7200-1209600s on this server's live playerbots.conf -- 2 HOURS to 2 WEEKS)
  // before ProcessBot will even look at the teleport sub-branch again for that
  // bot. That's the right pace for mod-playerbots' own ambient random-bot world
  // population, but far too slow for an actively leveling/gearing guild roster.
  // When true, a SECOND, independent mechanism drives actual travel directly --
  // RandomTeleportForLevel is a public API with no cooldown check of its own
  // (only ProcessBot's caller-side logic gates it), so calling it here, paced
  // by our own rosterTravelIntervalMs-backed event key (namespaced so it never
  // collides with or fights mod-playerbots' own "randomize"/"teleport"
  // bookkeeping), bypasses the multi-hour/week gate cleanly without touching
  // any private state. Only applies to alive, out-of-combat, ungrouped online
  // roster bots -- dead bots keep using ProcessBot's own revive path (Refresh,
  // which includes a Resurrect and full HP/mana restore, is not something to
  // duplicate here), and a bot mid-fight is left alone rather than yanked away
  // from combat.
  bool autoForceRosterTravel = true;

  // Minimum real time between two forced RandomTeleportForLevel calls for the
  // SAME bot. Much shorter than mod-playerbots' own multi-hour/week
  // randomize-gated teleport cadence by design -- this is the actual "how often
  // does an idle roster bot relocate to keep leveling/questing" dial for this
  // module specifically. Only checked while autoForceRosterTravel = 1.
  uint32 rosterTravelIntervalMs = 300000;

  // v0.4.7 (2026-08-31, user-requested top priority: "always idle they never
  // play regardless of level"). Root cause confirmed from mod-playerbots source
  // (AiFactory:: AddDefaultNonCombatStrategies): the strategies that actually
  // drive a bot to wander/grind/ quest on its own ("grind", plus whichever of
  // "new rpg"/"rpg"/"move random" the server prefers) are only ever added to a
  // bot's strategy engine when RandomPlayerbotMgr:: IsRandomBot() is true at
  // ResetStrategies() time -- and IsRandomBot() checks membership in
  // RandomPlayerbotMgr's PRIVATE currentBots set, which a roster bot logged in
  // via the public AddPlayerBot(guid, 0) entry point (this module's own
  // BringMemberOnline) is never inserted into. So the entire autonomous-wander
  // strategy set is silently never added, for the whole time a roster bot is
  // online -- not a cooldown or a timing gap, autoForceRosterTravel/ ProcessBot
  // above can reposition or reroll a bot but nothing in its own strategy engine
  // ever decides to walk anywhere or fight anything unprompted. When true,
  // GrantAutonomousStrategies (see GuildProgressionMgr.cpp) is called every
  // idle-roster sweep pass for every online, currently-ungrouped roster bot,
  // using the same public PlayerbotAI::ChangeStrategy API this project already
  // relies on elsewhere (Raid Leader's follow-suppression) to add "+grind" and
  // the server-config-appropriate wander strategy directly -- idempotent, safe
  // to call every pass. The moment a roster bot is invited into a real group,
  // the same strategies are explicitly revoked (RevokeAutonomousStrategies) so
  // it goes back to being an obedient follower/combat participant instead of
  // fighting the group leader's (or Raid Leader's) control -- mirroring how
  // mod-playerbots' own IsRandomBot()-gated split is intended to work
  // (autonomous wander for ungrouped bots, cooperative follow for grouped
  // ones). Set to 0 to leave roster bots exactly as before this version (idle
  // unless manually directed).
  bool autoGrantAutonomy = true;

  // v0.4.7: gates SyncMemberTalents (see GuildProgressionMgr.cpp for the full
  // mod-playerbots source trail on why an incremental level-sync never assigns
  // talents on this server's live config). Set to 0 to leave talent assignment
  // entirely to mod-playerbots' own ordinary paths (i.e. back to the pre-v0.4.7
  // gap for a roster bot that never gets a full Randomize).
  bool autoSyncTalents = true;

  // v0.5.2: quality-of-life rules for the deliberately broad, self-sufficient
  // progression roster. New characters learn every primary and secondary
  // profession on first login; profession spells use one Cyclops Tool instead
  // of profession-specific carried tools and no longer require a nearby
  // workstation. Recipe, skill-rank, and reagent requirements are untouched.
  bool allProfessionsOnFirstLogin = true;
  bool portableProfessions = true;
  bool accountBoundProfessionLevels = true;
  bool guildEnchanter = true;

  // Server-wide progression conveniences owned by WoW Progression. The XP
  // value multiplies the ordinary core rates, including quest XP. The loot
  // floors apply only to ordinary ungrouped item rolls in the open world;
  // dungeon and raid loot tables are never altered by that hook.
  float levelingMultiplier = 1.33f;
  bool allFlightPaths = true;
  bool openWorldLootFloors = true;
  float openWorldUncommonChance = 15.0f;
  float openWorldRareChance = 10.0f;
  float openWorldEpicChance = 6.5f;

  // Managed guild owners and roster members stop gaining levels at their
  // current 60/70/80 bracket. The next bracket is inherited automatically
  // once its final required raid milestone is credited.
  bool bracketLock = true;

  // Development-only mutation surface. The command remains administrator-
  // only even when this is enabled.
  bool adminMilestoneSimulation = false;

  // Endgame content remains relative to its own 60/70/80 era instead of one
  // global multiplier flattening every raid. Defaults preserve stock values;
  // the separate bracket dials are the safe foundation for the requested
  // measured difficulty/retuning pass.
  bool bracketRelativeDifficulty = true;
  float bracket60HealthMultiplier = 1.0f;
  float bracket60DamageMultiplier = 1.0f;
  float bracket70HealthMultiplier = 1.0f;
  float bracket70DamageMultiplier = 1.0f;
  float bracket80HealthMultiplier = 1.0f;
  float bracket80DamageMultiplier = 1.0f;

  // v0.4.8 (2026-09-01, PROGRESSIONSPINEDESIGN.md section 0g -- user request:
  // "can you put the npc in a ingame item? like we use item and npc spawn there
  // for 2min, all new character get one. Cyclops Eye"). How long Marshal Ondrik
  // Cyclops sticks around after a Cyclops Eye use, in milliseconds -- matches
  // the user's own "2min" spec as the default. See
  // item_guild_progression_cyclops_eye.cpp.
  uint32 cyclopsEyeSummonDurationMs = 120000;

  // v0.4.8: item-level reuse cooldown for the Cyclops Eye, in milliseconds --
  // purely an anti-spam gate (section 0g: "a short reuse cooldown ... not a
  // balance concern"), applied by hand via
  // Player::AddSpellCooldown/HasSpellItemCooldown since the item's OnUse skips
  // the normal spell-cast cooldown path entirely (see
  // item_guild_progression_cyclops_eye.cpp for why).
  uint32 cyclopsEyeReuseCooldownMs = 60000;
};

// Phase 1 foundation manager (GUILDPROGRESSIONPRIORITY.md Phase 1): owns the
// persistent objects, loads them once at server startup, and keeps them in
// memory so every other query is instant. Nothing here drives raid pulls,
// drafts raids, or touches Playerbot characters yet — that is Phase 2+ (see
// TODO.md). This phase only has to prove one thing per the priority doc: "The
// server must restart without losing or duplicating state."
class GuildProgressionMgr {
public:
  static GuildProgressionMgr &Instance();

  void ClearPreparedGroupForCustom(uint32 ownerGuidLow);
  void RefreshIdentityNames();
  void SyncCustomRosterBot(Player* owner, Player* bot);
  void LoadConfig();
  GuildProgressionConfig const &GetConfig() const { return _config; }
  uint32 GetRaidBracketForMap(uint32 mapId) const;
  float GetRaidHealthMultiplier(uint32 mapId) const;
  float GetRaidDamageMultiplier(uint32 mapId) const;
  float GetOpenWorldLootChance(Player const *player, uint32 itemEntry,
                               float originalChance) const;

  // Loads every managed guild and roster member from the database into memory.
  // Called once from OnStartup(), after the character DB pool is open.
  void Load();

  // Founds or binds a managed progression guild for `owner`:
  //  - if `owner` already leads a real in-game guild, that guild is bound as-is
  //    (same behavior as Phase 1's original bind-only design);
  //  - if `owner` has no real guild at all, one is created in code via the
  //  exact
  //    Guild::Create()+GuildMgr::AddGuild() sequence mod-playerbots itself uses
  //    to found bot guilds (see PlayerbotGuildMgr::CreateGuild), so a brand-new
  //    player doesn't have to leave, buy a charter, and come back. This is what
  //    both the
  //    `.guildprog create` command and the npc_guild_progression_founder NPC
  //    call.
  // A player who already leads a real guild is never silently renamed/replaced.
  //
  // customName: optional player-chosen name for a guild being FOUNDED (ignored
  // on the bind branch -- an existing real guild keeps its own name, this call
  // never renames it). Empty (the default) auto-generates "<PlayerName>'s
  // Guild" as before. A non-empty name that's already taken by another guild,
  // or rejected by the server's own name rules, fails with a clear error rather
  // than silently falling back to auto-naming -- the player asked for that
  // name, so silently giving them a different one would be a worse surprise
  // than just telling them to pick another.
  bool FoundOrBindGuild(Player *owner, uint32 bracket,
                        std::string const &profileKey, std::string *error,
                        std::string const &customName = "");

  GuildProgressionGuild const *GetGuildByOwner(uint32 ownerGuidLow) const;
  GuildProgressionGuild const *GetGuildById(uint32 guildId) const;
  std::vector<GuildProgressionMember> const &
  GetMembers(uint32 managedGuildId) const;

  // ------------------------------------------------------------------
  // Phase 2 (GUILDPROGRESSIONPRIORITY.md): roster adoption, role
  // assignment, and level sync. See GuildProgressionMgr.cpp for the
  // full adoption-source and eligibility rules.
  // ------------------------------------------------------------------

  // Adopts up to `requestedCount` eligible Playerbot characters into `owner`'s
  // managed guild's real roster, filling the target composition (the guild's
  // profileKey/bracket rows in guild_progression_profile_slot if any exist,
  // otherwise a built-in default composition) one still-short slot at a time.
  // requestedCount==0 means "fill everything the composition still needs."
  // Never touches a character already bound to any managed roster (this guild's
  // or another's), never invents a second MainTank, and never partially commits
  // a member (each adoption's guild-join + roster row happen together or not at
  // all). Returns true and a human-readable summary in *resultMessage even on a
  // partial fill (e.g. the eligible bot pool ran dry) -- that is not a failure,
  // it is real, actionable status per the design doc's "no silent shortfalls"
  // rule.
  bool FillRoster(Player *owner, uint32 requestedCount,
                  std::string *resultMessage);

  // v0.3.2: brings up to `requestedCount` (0 = all) of `owner`'s already-bound
  // roster members online who are not currently online, through the same real
  // login path AdoptMember now uses automatically for newly adopted members.
  // Exists specifically to catch up a roster that was adopted before
  // GuildProgression.AutoLoginOnAdopt existed (or while it was off) -- adoption
  // itself never silently re-runs, so this is the explicit remedy command.
  // outLoggedIn (optional): if non-null, receives how many members were
  // actually brought online by this call -- lets a caller like OnOwnerLogin
  // below decide whether there's anything worth telling the player, without
  // duplicating the scan.
  bool LoginOfflineRoster(Player *owner, uint32 requestedCount,
                          std::string *resultMessage,
                          uint32 *outLoggedIn = nullptr);

  // Reassigns `memberName`'s persistent role. Enforces the "exactly one
  // MainTank" invariant (GUILDPROGRESSIONDESIGN.md section 31): promoting a
  // second member to MainTank automatically demotes the previous one to Tank
  // rather than creating two, and this is reported in *resultMessage.
  bool SetMemberRole(Player *owner, std::string const &memberName,
                     GuildProgressionRole role, std::string *error);

  void PrintRoster(Player *player) const;

  // PlayerScript::OnPlayerLevelChanged hook body: if `player` owns a managed
  // guild, every currently-online bound member is snapped to the new level.
  // Offline members are caught up later by OnMemberLogin below -- never lost,
  // never silently skipped, just deferred until they're next reachable.
  void OnOwnerLevelChanged(Player *player, uint8 oldLevel);

  // PlayerScript::OnPlayerLogin hook body: if the logging-in character is a
  // bound roster member, catch it up to its guild owner's current level (or the
  // bracket's nominal level if the owner happens to be offline too) right away,
  // rather than waiting for the owner's next level-up to notice the drift.
  void OnMemberLogin(Player *bot);

  // PlayerScript::OnPlayerLogin hook body: if the logging-in character OWNS a
  // managed guild (this is the owner's own login, not a bound member's -- see
  // OnMemberLogin above for that case), bring every currently-offline bound
  // roster member online via LoginOfflineRoster, the same real path
  // ".guildprog online" uses. This is autoLoginWithOwner (v0.3.3): "if the
  // player is on, the guild should be on" -- no manual command needed for
  // ordinary play. Silently does nothing if the player owns no managed guild,
  // GuildProgression.AutoLoginWithOwner is disabled, or every member is
  // already online; only tells the player anything when it actually logged
  // someone in.
  void OnOwnerLogin(Player *player);

  // Gives a genuinely new character all fourteen Wrath professions on its first
  // login. The first-login hook is used instead of character-create because
  // core fires OnPlayerCreate after the initial character transaction has
  // committed.
  void OnPlayerFirstLogin(Player *player) const;
  void ReconcileAccountProfessions(Player *player);
  void RecordAccountProfession(Player *player, uint32 skillId, uint32 value,
                               uint32 maxValue, uint32 step);

  // Credits one distinct level-60 endgame dungeon when its final boss dies. At
  // the data-driven warm-up threshold (three in the shipped catalog), every
  // reachable roster member receives a rare-quality level-60 pre-raid loadout;
  // offline members are caught up on their next login.
  void OnPlayerCreatureKill(Player *killer, Creature *killed);
  void OnPlayerGiveXP(Player *player, uint32 &amount) const;
  bool CanPlayerGiveLevel(Player *player, uint8 newLevel) const;
  bool CanPlayerEnterMap(Player *player, MapEntry const *entry) const;

  // WorldScript::OnUpdate hook body (v0.3.4): periodic safety net under
  // OnOwnerLogin above. Every autoLoginSweepIntervalMs, walks every currently
  // connected player who owns a managed guild and runs the same
  // LoginOfflineRoster catch-up OnOwnerLogin does on their behalf -- catches a
  // roster the login hook missed (for whatever reason) without needing another
  // login to trigger on. `diff` is the same per-tick elapsed-ms
  // WorldScript::OnUpdate always receives; this function owns its own
  // accumulator and only does real work once the interval elapses. No-ops
  // entirely when autoLoginPeriodicSweep or autoLoginWithOwner is off.
  void OnWorldUpdate(uint32 diff);

  // v0.3.7: called from OnWorldUpdate on the same sweep cadence as the login
  // sweep. Walks every managed roster member across every guild (not just
  // online owners' rosters -- a guild bot can be online with its owner offline,
  // e.g. left running from an earlier session), and for each one that's online
  // and NOT currently grouped with a real player, calls the public
  // RandomPlayerbotMgr::ProcessBot(Player*) to nudge it into mod-playerbots'
  // own autonomous grind/quest/gear loop exactly like an ordinary random bot.
  // See autoActivateIdleRoster's comment in GuildProgressionConfig for the full
  // root-cause writeup.
  void ActivateIdleRosterBots();

  void PrintStatus(Player *player) const;

  // ------------------------------------------------------------------
  // Progression Spine (PROGRESSIONSPINEDESIGN.md sections 2/3/12, added
  // 2026-08-30): a read-only milestone catalog loaded from
  // guild_progression_milestone, plus live RAID_CLEAR credit tracking
  // against the (previously schema-only, Phase 1) guild_progression_boss_kill
  // table. Nothing here enforces gating yet (build-order step 11, still
  // blocked on the EnablePlayerSettings/instance-entry work
  // PROGRESSIONSPINEDESIGN.md section 0f describes) -- this is purely
  // catalog + status reporting.
  // ------------------------------------------------------------------

  // Returns bracket's milestone spine in orderIndex order. Empty (never null)
  // if the bracket is unrecognized or the catalog hasn't loaded a row for it.
  std::vector<GuildProgressionMilestone> const &
  GetMilestones(uint32 bracket) const;

  // Records a boss kill toward RAID_CLEAR credit and writes a
  // guild_progression_boss_kill row. `progressionCredit` mirrors that table's
  // own column -- pass false to log a kill that shouldn't count toward the
  // spine (e.g. a lower-difficulty clear a future policy decides not to credit)
  // without losing the historical record. Returns false if managedGuildId
  // doesn't name a known guild.
  //
  // NOT YET CALLED BY ANYTHING: this is the manager-side half of build-order
  // step 8/9 (PROGRESSIONSPINEDESIGN.md section 12). The other half -- Raid
  // Leader noticing a raid's last boss died and calling this -- is Raid
  // Leader's own "expose completion to Guild Progression" hook, not yet built
  // there (see RAIDLEADERAUTOPATHRESEARCH.md / project-status.md for that
  // side's status). Exposed here now so that hook has something real to call
  // once it exists, rather than this module gating its own build order on a
  // different module's unbuilt feature.
  bool RecordBossKill(uint32 managedGuildId, uint32 bracket, uint32 mapId,
                      uint32 bossEntry, std::string const &bossKey,
                      uint32 raidSessionId, bool progressionCredit);

  // Records one full raid clear per instance lockout. Unlike the first-clear
  // Progression Spine credit above, repeat clears are intentional inputs to
  // roster gearing and feat rewards.
  bool RecordRaidClear(uint32 managedGuildId, uint32 bracket, uint32 mapId,
                       uint32 instanceId, uint32 bossEntry,
                       std::string const &raidKey, uint32 raidSessionId);
  uint32 GetRaidClearCount(uint32 managedGuildId,
                           std::string const &raidKey) const;

  std::vector<GuildProgressionStatusSnapshot> GetStatusSnapshots() const;
  uint32 GetRequiredRaidClears(uint32 managedGuildId,
                               std::string const &raidKey) const;

  // True if managedGuildId has ever been credited (progressionCredit=1) a kill
  // of bossKey. Pure in-memory lookup against the set RecordBossKill/Load
  // populate -- never touches the DB itself.
  bool HasBossKillCredit(uint32 managedGuildId,
                         std::string const &bossKey) const;

  // `.guildprog progression`: walks player's guild's current bracket spine in
  // orderIndex order and reports each stage's status. LEVEL and RAID_CLEAR are
  // checked live (player->GetLevel(), HasBossKillCredit); DUNGEON_COUNT and
  // ELITE_KILL_COUNT report "not yet tracked" rather than a guessed pass/fail
  // -- see GuildProgressionMilestoneRequirementType's own comment in
  // GuildProgressionTypes.h for why. Advisory stages are labeled as such and
  // never reported as blocking. No-ops with a clear message if `player`
  // owns/belongs to no managed guild.
  void PrintProgressionStatus(Player *player) const;

  // Reconciles every roster member to the gear stage already earned by the
  // guild. Re-running it is safe: no milestone or reward credit is created,
  // higher stages are never reduced, online members are refreshed through the
  // existing gear path, and offline members remain marked for login catch-up.
  bool ReconcileGuildGear(Player *owner, std::string &resultMessage);
  bool EnchantPlayerEquipment(Player *owner, std::string &resultMessage);

  // Administrator development helper backing `.guildprog simulate`. It uses
  // the same durable credit/reward/unlock paths as a real final-boss kill and
  // is additionally gated by AdminMilestoneSimulation.Enable.
  bool SimulateRaidMilestone(Player *owner, std::string const &raidKey,
                             uint32 count, std::string &resultMessage);

  // v0.4.12 (PROGRESSIONSPINEDESIGN.md section 0j -- user: "we still need the
  // form group function for the guild. The key is it forming a group relative
  // to role, so example if we are damge it need tank healer other damage, if we
  // tank it needs healer and damgage and so forth"). Forms a 5-player party
  // around `player`'s own CURRENT role (their live talent spec, via
  // AiFactory::GetPlayerRoles -- the same real lookup used for every bot's
  // role, confirmed to work identically on a real player character), filling
  // the remaining slots from `player`'s managed guild roster: a tank player
  // gets +1 healer +3 damage, a healer player gets +1 tank +3 damage, anyone
  // else (DPS, or no live spec at all) gets +1 tank +1 healer +2 more damage --
  // matches the user's own two examples exactly. Only ACTIVE roster members are
  // considered (bench/veteran are deliberately excluded, not silently pulled
  // in). An offline candidate is brought online already mastered to `player`
  // (`RandomPlayerbotMgr::AddPlayerBot`, real, same call this module's own
  // roster-online path uses elsewhere) which mod-playerbots' own existing login
  // code groups automatically; an online candidate already mastered to `player`
  // but not yet grouped is invited directly via the real `GroupInviteOperation`
  // primitive mod-playerbots itself uses for this. An online candidate that's
  // unmastered or mastered/grouped elsewhere is skipped in favor of the next
  // roster member with the same role, rather than force-logging them out --
  // disclosed, not silently attempted, since a same-tick logout-then-relog's
  // timing isn't something this project could verify without a live test.
  // Returns true with `resultMessage` left empty on full success; returns false
  // and fills `resultMessage` with a GUILDPROGRESSIONDESIGN.md-section-18-style
  // "Need: X. Eligible: Y." report per unfilled role rather than silently
  // forming an incomplete party.
  bool FormGroupForOwner(Player *player, std::string &resultMessage);

  // Forms the canonical 40-player progression raid: the requesting owner plus
  // up to 39 Active roster members. The roster's persistent MainTank role
  // remains the preferred Main Tank; Raid Leader elects a live Tank replacement
  // if that character dies.
  bool FormRaidForOwner(Player *player, std::string const &contentKey,
                        std::string &resultMessage);

  // Releases only Playerbots from the owner's managed Active roster. The
  // prepared selection is included so a dismissal queued while formation is
  // still settling runs after the outstanding invite operations. Real players
  // and bots outside this managed guild are never removed.
  bool DismissGroupForOwner(Player *player, std::string &resultMessage);

  GuildProgressionPreparedGroup const *
  GetPreparedGroup(uint32 ownerGuidLow) const;
  void PrintGroupPreparationStatus(Player *player) const;

  // Raid Leader calls this from GO. Managed-guild runs require the exact
  // canonical content key and a fully acknowledged 40-player raid;
  // standalone/non-managed raids remain unaffected.
  bool StartPreparedRaid(Player *player, std::string const &contentKey,
                         uint32 mapId, uint32 instanceId, uint32 &raidSessionId,
                         std::string *error);
  void CompletePreparedRaid(Player *player, std::string const &contentKey,
                            uint32 mapId, uint32 bossEntry,
                            uint32 raidSessionId);

  // Sends a "[Guild Progression]" prefixed system message to `player`.
  // Available to any future caller (command or script) that wants the same
  // styled notice PrintStatus() uses without going through a ChatHandler of its
  // own.
  void Tell(Player *player, std::string const &message) const;

private:
  GuildProgressionMgr() = default;

  bool CanQueueRosterMemberForGroup(Player *player,
                                    GuildProgressionMember const &member) const;
  bool QueueRosterMemberForGroup(Player *player,
                                 GuildProgressionMember const &member,
                                 std::set<uint32> &used) const;
  void UpdateGroupPreparations(uint32 diff);

  // Shared by both branches of FoundOrBindGuild: writes the
  // guild_progression_guild row and updates the in-memory maps for an
  // already-resolved real guild.
  bool BindManagedGuild(Player *owner, uint32 realGuildId,
                        std::string const &guildName, uint8 faction,
                        uint32 bracket, std::string const &profileKey,
                        std::string *error);

  // Builds a short, unique-effort candidate name ("<PlayerName>'s Guild", then
  // " 2", " 3", ...) for a guild founded on the spot with no charter. Never
  // exceeds the 24-character guild name limit even for a max-length player
  // name.
  static std::string BuildFoundedGuildName(std::string const &ownerName,
                                           int attempt);

  // Desired composition (role, class, count) for `guild`: reads
  // guild_progression_profile_slot for (profileKey, bracket) if any rows exist
  // there, otherwise falls back to a small built-in default 39-member
  // composition (see GuildProgressionMgr.cpp). MainTank is always clamped to
  // at most 1 regardless of what the profile data says.
  std::vector<GuildProgressionSlotTarget>
  ResolveTargetComposition(GuildProgressionGuild const &guild) const;

  // Snaps `bot` (must be online/loaded) to `newLevel` via PlayerbotFactory,
  // preserving skills/spells/quest progress/talents (incremental=true), then
  // unconditionally calls SyncMemberGear (below) so the bot's equipped items
  // always match the corrected level too -- not just its own incremental
  // pass, which mod-playerbots' own gate can leave incomplete across a large
  // level jump or a prior life's leftover items (see v0.4.6). No-op if
  // GuildProgression.LevelSync is disabled or bot is already at newLevel.
  void SyncBotLevel(Player *bot, uint32 newLevel) const;

  // v0.4.6: the "dedicated item to level syncer" -- always forces a real,
  // deterministic, non-incremental gear pass for bot's CURRENT level:
  // PlayerbotFactory::DestroyEquippedGear (clears every equipped slot) +
  // InitEquipment(false) (fills every slot fresh, not gated by "never
  // downgrade" or "only touches empty-vs-old-item comparisons" the way an
  // incremental pass is). Deliberately unconditional -- called every time
  // SyncBotLevel changes a bot's level, not just for one specific race --
  // so gear can never again silently fail to track a level correction
  // regardless of which path caused the mismatch. Safe to call any time
  // bot's level is already correct for its owner; it is idempotent (a
  // bot correctly geared for its own level gets re-equipped with an
  // equally appropriate loadout, not made worse).
  // Returns true only when the live bot finishes with a usable loadout. Dead characters are never
  // stripped; their earned stage remains pending until login/resurrection reconciliation.
  bool SyncMemberGear(Player *bot) const;

  void ApplyPreRaidGearStage(uint32 managedGuildId);
  void ApplyRaidGearStage(uint32 managedGuildId, uint32 gearStage,
                          std::string const &source);
  uint32 GetDungeonClearRequirement(uint32 bracket) const;
  bool HasDungeonWarmupCredit(uint32 managedGuildId, uint32 bracket) const;
  uint32 GetEarnedGearStage(uint32 managedGuildId, uint32 bracket) const;
  uint32 GetProgressionBracket(Player const *player) const;
  void AdvanceBracketIfComplete(uint32 managedGuildId);
  void EvaluateRaidRewards(GuildProgressionGuild const &guild,
                           std::string const &raidKey, uint32 clearCount);
  bool GrantRewardItem(uint32 managedGuildId, uint32 recipientGuidLow,
                       uint32 itemEntry, std::string const &rewardKey,
                       std::string const &subject, std::string const &body);
  void ApplyPortableProfessionRequirements() const;

  // v0.4.7 (user-reported: "does not show them having any talents applied").
  // Root cause confirmed from mod-playerbots source: SyncBotLevel's incremental
  // Randomize(true) never (re)initializes talents while
  // AiPlayerbot.EquipAndSpecPersistence is on (this server's live default) --
  // correct for preserving a real build, but leaves a genuinely fresh character
  // at zero spent points forever. Only ever acts when
  // bot->GetFreeTalentPoints() > 0 (nothing to do otherwise);
  // PlayerbotFactory::InitTalentsTree(false, true, false) never resets existing
  // talents, so this can never clobber a real, already-invested spec. No-op if
  // GuildProgression.AutoSyncTalents is disabled. See GuildProgressionMgr.cpp
  // for the full mod-playerbots source trail.
  void SyncMemberTalents(Player *bot) const;

  // Makes persistent MainTank/Tank roster roles real Playerbots tank roles
  // before a prepared raid is declared ready. A raid flag alone is
  // insufficient: Playerbots' pull request rejects any bot whose live combat
  // strategy is not STRATEGY_TYPE_TANK.  When necessary this selects the class'
  // tank talent template, refreshes role-appropriate equipment, and rebuilds
  // the bot strategies. Returns false for classes that cannot tank or if
  // conversion failed.
  bool EnsureTankCombatRole(Player *bot) const;

  // Warrior and Paladin tank strategies are prepared with an actual defensive
  // loadout, not merely a tank talent tab. Preserves a valid existing one-hand
  // weapon (including Raider's Thunderfury) and guarantees a shield.
  bool EnsureShieldTankLoadout(Player *bot) const;

  // v0.4.7: grants `bot` the same non-combat "autonomous wander" strategies an
  // ordinary ambient random bot gets by default -- "grind" plus whichever of
  // "new rpg"/"rpg"/ "move random" this server's playerbots.conf prefers
  // (mirrors AiFactory:: AddDefaultNonCombatStrategies' own branch exactly).
  // Root-cause fix for "always idle, never play" -- see the long comment on
  // GuildProgressionConfig::autoGrantAutonomy above for the full mod-playerbots
  // source trail. Idempotent (PlayerbotAI::ChangeStrategy / Engine::addStrategy
  // remove-then-add by name), safe to call every sweep pass on an
  // already-granted bot. No-op if the bot has no PlayerbotAI (e.g. offline) or
  // GuildProgression.AutoGrantAutonomy is disabled. Only ever called for a
  // currently UNGROUPED roster bot -- see RevokeAutonomousStrategies for the
  // grouped case.
  void GrantAutonomousStrategies(Player *bot) const;

  // v0.4.7: the inverse of GrantAutonomousStrategies -- removes the same
  // autonomous-wander strategies the moment a roster bot is grouped (invited
  // into a raid, or Raid Leader's own management), so it goes back to being an
  // obedient follower/combat participant instead of an independently-wandering
  // strategy fighting the group leader's control for the bot's own movement.
  // Idempotent; harmless to call on a bot that was never granted autonomy in
  // the first place.
  void RevokeAutonomousStrategies(Player *bot) const;

  // Inserts one guild_progression_member row + real-guild AddMember for a
  // single adopted candidate and updates every in-memory index. Returns false
  // (and leaves nothing partially applied) if the real-guild join is rejected.
  bool AdoptMember(GuildProgressionGuild &guild, uint32 characterGuidLow,
                   std::string const &name, uint8 race, uint8 playerClass,
                   GuildProgressionRole role);

  // Logs `characterGuidLow` (a bot character) into the world as an ordinary
  // autonomous Playerbot -- NOT as one of `owner`'s personally-controlled
  // companions. v0.3.5 (live-test finding, 2026-08-30): this used to route
  // through the real ".playerbot add <name>" chat command
  // (PlayerbotMgr::HandlePlayerbotMgrCommand), which does far more than log a
  // character in -- it's the command a human uses to build a small personal
  // squad, so it also registered every adopted bot under the owner's own
  // PlayerbotMgr, grouped it with the owner, and moved it to them. Live-tested:
  // the whole 39-member roster ended up teleporting to and following the real
  // player the moment it came online, every periodic sweep retried (and
  // chat-spammed) the members still stuck over the owner's personal
  // PlayerbotAIConfig.maxAddedBots cap, and -- because each bot's Playerbots
  // "master" was now the real player -- any moment Raid Leader's follower-glide
  // suppression lifted (stuck timeout, combat, traversal reset), the whole raid
  // snapped back to the real player's actual position instead of the spectate
  // proxy/Main Tank ("they forget and all go back to player"). Now calls
  // RandomPlayerbotMgr::AddPlayerBot(guid, 0) directly -- the same real,
  // public login entry point ".playerbot add" itself uses internally, but with
  // masterAccountId=0, which is the documented path for logging a bot in as an
  // ordinary unmastered autonomous character: no group invite, no teleport, no
  // master, no ChatHandler/chat spam, and (confirmed from
  // RandomPlayerbotMgr::OnBotLoginInternal) no gear/level side effects. This
  // also matches the project's own design intent (docs/DESIGN.md section 19a):
  // guild members should live ordinary autonomous Playerbots lives between
  // raids, not be permanently glued to the owner as personal followers.
  // Character login triggered this way is inherently asynchronous;
  // OnMemberLogin below is what actually applies the level sync once it
  // completes. Returns false immediately if the character is already online or
  // has no valid GUID; true otherwise means the login was queued, not that it
  // has necessarily completed yet.
  bool BringMemberOnline(Player *owner, uint32 characterGuidLow,
                         std::string const &name) const;

  GuildProgressionConfig _config;

  std::map<uint32 /*managedGuildId*/, GuildProgressionGuild> _guilds;
  std::map<uint32 /*ownerGuidLow*/, uint32 /*managedGuildId*/> _guildIdByOwner;
  std::map<uint32 /*realGuildId*/, uint32 /*managedGuildId*/>
      _guildIdByRealGuild;
  std::map<uint32 /*managedGuildId*/, std::vector<GuildProgressionMember>>
      _membersByGuild;
  std::map<uint32 /*characterGuidLow*/, uint32 /*managedGuildId*/>
      _guildIdByMemberGuid;

  // Progression Spine catalog (loaded once, read-only after Load() -- see the
  // discussion in this table's own migration comment for why this is data, not
  // code). Keyed by bracket; each vector is already in orderIndex order because
  // Load()'s query ORDER BYs it.
  std::map<uint32 /*bracket*/, std::vector<GuildProgressionMilestone>>
      _milestonesByBracket;

  // In-memory mirror of guild_progression_boss_kill rows with
  // progressionCredit=1, for O(log n) HasBossKillCredit lookups without a DB
  // round trip per status check. Kills logged with progressionCredit=0 are
  // written to the DB by RecordBossKill but deliberately NOT added here.
  std::map<uint32 /*managedGuildId*/, std::set<std::string /*bossKey*/>>
      _bossKillCreditsByGuild;

  // One key per distinct final-boss dungeon clear. A repeated run remains
  // useful for ordinary loot but cannot inflate the warm-up milestone.
  std::map<uint32 /*managedGuildId*/, std::set<std::string /*dungeonKey*/>>
      _dungeonClearCreditsByGuild;

  // Full-clear history is keyed by raid and instance id, so Raid Leader's
  // completion callback and the final-boss kill hook collapse into one clear
  // while a fresh lockout of the same raid increments the total.
  std::map<uint32 /*managedGuildId*/, std::set<std::string /*raid#instance*/>>
      _raidClearInstancesByGuild;
  std::map<uint32 /*managedGuildId*/,
           std::map<std::string /*raidKey*/, uint32 /*clearCount*/>>
      _raidClearCountsByGuild;

  // Durable idempotency for mailed/playerbot rewards.
  std::map<uint32 /*managedGuildId*/, std::set<std::string /*rewardKey*/>>
      _rewardClaimsByGuild;

  std::map<uint32 /*ownerGuidLow*/, GuildProgressionPreparedGroup>
      _preparedGroupsByOwner;

  uint32 _nextGuildId = 1;
  uint32 _nextRaidSessionId = 1;
  bool _loaded = false;
  std::set<uint32 /*accountId*/> _professionSyncAccounts;

  // v0.3.4: elapsed-ms accumulator for OnWorldUpdate's periodic auto-login
  // sweep -- WorldScript::OnUpdate's `diff` is a per-tick delta, not a running
  // total, so this is what turns "every tick" into "every
  // autoLoginSweepIntervalMs."
  uint32 _autoLoginSweepAccumMs = 0;
  uint32 _groupPreparationAccumMs = 0;
};

#define sGuildProgressionMgr GuildProgressionMgr::Instance()
