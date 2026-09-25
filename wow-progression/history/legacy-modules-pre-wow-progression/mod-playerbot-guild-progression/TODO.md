# TODO

Ordered per `GUILDPROGRESSIONPRIORITY.md`. Do not start a phase before the previous one's
acceptance target is proven — the priority doc is explicit that progression rewards should
not be built before roster identity is reliable, and that is the general rule throughout.

## Phase 1 — foundation (v0.1.0) — DONE, confirmed on a real build

- [x] Module structure, config, logging, database schema.
- [x] Persistent objects: managed guild, guild member, raid session, boss kill, gear rule, profile slot.
- [x] Load-once-at-startup, in-memory afterward.
- [x] Confirmed against a real build: `dbimport` applied the schema cleanly, worldserver booted, `.guildprog create` + a full worldserver restart did not lose or duplicate the row. User-confirmed on the real server.

## v0.2.0 — NPC-driven founding (this drop) — DONE, not yet build-confirmed

- [x] `FoundOrBindGuild`: auto-founds a real guild (`Guild::Create` + `GuildMgr::AddGuild`) when the caller has none, binds as before when they already lead one.
- [x] Eight-zone `npc_guild_progression_founder` gossip NPC + world DB schema/spawns.
- [x] Bugfix (2026-08-29, from a real `dbimport` run): `2026_08_29_01_guild_progression_npc_spawns.sql` used `id1`/`id2`/`id3` columns on `creature`, copied from the fork's base `data/sql/base/db_world/creature.sql` dump — that dump does not match this server's actual live schema, which has a single `id` column (confirmed via `SHOW COLUMNS FROM creature;` on the real database). File corrected to use `id`; the `creature_template` file (`..._00_...`) was unaffected, it applied cleanly on the first attempt.
- [x] Bugfix (2026-08-29): file now `DELETE`s 990100-990107 from `creature` before re-inserting, so an edited spawn file replaces the old rows instead of duplicating them.
- [x] Bugfix (2026-08-29, from in-game testing): Human Envoy was at Goldshire (Marshal Dughan), not the actual starting zone — moved to Northshire Abbey (Deputy Willem's spot). User confirmed Human and Night Elf Envoys both found and correctly placed after this and the schema fix.
- [x] v0.2.1: `.guildprog create <bracket> [profileKey] [guildName]` — optional custom guild name for the founding path, since the NPC gossip menu can't take free-text input.
- [x] **Resolved (2026-08-29):** Dwarf/Gnome, Undead, Blood Elf, and Draenei Envoys were reported "not found" — turned out to be a false alarm, not a spawn/data bug. `.go xyz` teleporting straight to each row's exact coordinates showed every one of them standing correctly next to their real anchor NPC (screenshots confirmed: Coldridge Valley, Deathknell/Tirisfal Glades, Sunstrider Isle, Ammen Vale all fine). The player just hadn't walked to the exact spot; `creature_template`/`creature` rows, faction, and model were correct the whole time. One follow-up worth doing, not urgent: the Undead anchor (Deathguard Simmer) turned out to be well past the actual Deathknell starting corridor ("miles off" per the user, zone tag read "Tirisfal Glades" not "Deathknell" at that spot) — a closer anchor nearer the literal character-creation spawn point would serve the "no fuss" goal better, even though the current spot is technically valid, real, and reachable.
- [ ] Confirm against a real build: `dbimport` applies the world-DB rows cleanly, the eight Envoys actually spawn and look reasonable in their zones, `.guildprog create`/the gossip "Found" option both work for a player with no guild at all (the new path v0.1.0 never exercised) as well as for a player who already leads one (the old path, re-verify it still works after the refactor).

## Phase 2 — persistent roster (v0.3.0) — DONE, not yet build-confirmed

- [x] Bind actual Playerbot characters as `guild_progression_member` rows (`GuildProgressionMgr::FillRoster`/`AdoptMember`). Adoption source is the `AiPlayerbot.AddClassAccountPoolSize` account pool (`playerbots_account_type` type=2) specifically, not the ordinary random-bot pool — those accounts are exempt from `RandomPlayerbotMgr`'s periodic online/offline churn and random re-leveling, which is the stability a persistent roster identity needs. Candidates are matched by class + faction against the guild's resolved composition (the guild's `guild_progression_profile_slot` rows for its `profileKey`/`bracket`, or a built-in default 39-member composition if none exist) and adopted via the real `Guild::AddMember(ObjectGuid)` — confirmed from source that it works for offline characters too (it loads `CHAR_SEL_CHAR_DATA_FOR_GUILD` directly when there's no live `Player*`), so this doesn't need an async login queue to prove roster identity/guild membership.
- [x] Guarantee stable bot GUID/name retention across restarts — adoption is a one-time DB write (`guild_progression_member.characterGuid` is `UNIQUE`), and `Load()` reloads the exact same rows every startup, same pattern already proven for `guild_progression_guild` in Phase 1.
- [x] Join bound members to the real in-game guild via `Guild::AddMember`.
- [x] Enforce exactly one `MainTank` role per managed guild at the data layer: `ResolveTargetComposition()` clamps any profile requesting >1 MainTank down to 1, and `SetMemberRole()` auto-demotes the existing MainTank to Tank rather than ever creating a second one.
- [x] `.guildprog roster` command to list bound members and roles; `.guildprog role <name> <role>` to reassign one.
- [x] `.guildprog fill [count]` — adopts up to `count` (or "everything the composition still needs" if omitted) eligible bots; reports an honest partial-fill/shortfall message rather than silently under-filling or fabricating placeholder members.
- [x] Level sync (user-requested, "Direct sync"): `PlayerScript::OnPlayerLevelChanged` snaps every online bound member to the guild owner's new level the instant the owner levels up (`PlayerbotFactory` + `GiveLevel`, `incremental=true` — gear/talents/quest progress survive); `OnPlayerLogin` catches up any member who was offline when the owner leveled; `FillRoster`/`AdoptMember` also syncs immediately if the newly adopted bot happens to already be online. `GuildProgression.LevelSync` config flag to disable if a server wants manual control instead.
- [x] **Bug found from live test, fixed in v0.4.2 (2026-08-31): "new character > form guild > fill
      guild > all guildies become level 60."** Root cause confirmed by source tracing: the idle-roster
      sweep's (v0.3.7) own `RandomPlayerbotMgr::ProcessBot()` call routes any under-level-3 bot (i.e.
      any freshly-adopted, freshly-synced member) through mod-playerbots' `RandomizeFirst`, which under
      this server's own live `playerbots.conf` "optimal bot raid" tuning (`AiPlayerbot.
      DisableRandomLevels=1`, `RandombotStartingLevel=60`) unconditionally forces level 60 — silently
      undoing this module's own level sync on the very next sweep tick, every time, for every guild.
      Not a `playerbots.conf` misconfiguration (reverting it would break the intended ambient-bot
      tuning) — two independent level-authority sources share one public entry point. Fixed entirely
      within this module: `ActivateIdleRosterBots` now re-asserts `SyncBotLevel` immediately after
      every `ProcessBot()` call, every sweep, for every online roster bot with an online owner. New
      debug counter `level-reasserted`, logged unconditionally (not gated on `GuildProgression.Debug`)
      whenever nonzero. No `mod-playerbots`/core changes. `.guildprog version` → v0.4.2.
      Scope-depth-checked, build-unconfirmed, not yet live-tested — needs a real rebuild + retest.
- [x] **Live-test finding (2026-08-31), fixed in v0.4.3: "bots still same, they are level 1
      wearing level 60 gear" — v0.4.2 corrected the level NUMBER but never touched the gear
      itself.** Root cause confirmed by source tracing of `PlayerbotFactory::Randomize`/
      `InitEquipment`: `SyncBotLevel`'s own `Randomize(incremental=true)` call deliberately never
      clears items (`ClearAllItems()` is gated on `!incremental` by design, correct for an ordinary
      owner-leveled-up sync where a bot's real earned gear should survive) — but `InitEquipment
      (incremental=true)` only ever UPGRADES a gear slot, never downgrades it, so once
      `RandomizeFirst` had already equipped level-60 gear in the same race v0.4.2 fixes the level
      for, no level-1-appropriate item ever looks like an "upgrade" over it, and the erroneous gear
      survives every future incremental sync indefinitely. Fixed: `ActivateIdleRosterBots` now
      captures the bot's level BEFORE `ProcessBot()` runs (`preProcessLevel`); when a level
      correction fires AND `preProcessLevel < 3` (the same gate `RandomizeFirst` itself uses, so an
      ordinary small level-drift correction elsewhere keeps its real earned gear untouched exactly
      as before), forces a real non-incremental gear pass for the corrected level: `PlayerbotFactory
      ::DestroyEquippedGear(bot)` (public, static) + a fresh `PlayerbotFactory` for the corrected
      level calling `InitEquipment(false)`. Bag contents, skills, spells, quests, talents untouched
      — only what's equipped on the body. New debug counter `gear-reasserted`, logged unconditionally
      whenever nonzero. No `mod-playerbots`/core changes. `.guildprog version` → v0.4.3.
      Scope-depth-checked, build-unconfirmed, not yet live-tested — needs a real rebuild + retest.
- [x] **Live-test finding (2026-08-31), fixed in v0.4.4: a fresh level 1 guild's roster came in
      level 1 in body but "learnt everything" — full spellbook, a Felhunter pet (level 30+ warlock
      ability), achievements already popped.** Same "incremental Randomize never downgrades"
      pattern as v0.4.3, but in spells/pet/achievements instead of gear — none of which this module
      can safely strip back down (no unlearn API used anywhere in this codebase; achievements have
      no supported revoke path). Root cause was this module's OWN query, not `mod-playerbots`:
      `FillRoster`'s candidate SQL used `ORDER BY level DESC`, deliberately grabbing the
      MOST-leveled available AddClass-pool character first — backwards for a fresh low-level guild,
      since the shared/reused pool (this session alone made ~12 test guilds) has plenty of
      previously-60 characters, and adopting one forces `SyncBotLevel` to sync DOWNWARD, the one
      direction mod-playerbots' incremental Randomize doesn't fully support. Fixed: `ORDER BY level
      ASC` instead — adoption now prefers the LEAST-developed candidate, biasing every future sync
      toward the well-tested "up" direction. Does not retroactively clean an already-adopted
      over-leveled member on an existing guild — still no disband/reclaim command (see the AddClass
      pool-exhaustion note above; same underlying gap). `.guildprog version` → v0.4.4.
      Scope-depth-checked, build-unconfirmed, not yet live-tested — needs a real rebuild + retest.
- [x] **Live-test finding (2026-08-31), fixed in v0.4.5: "wiped on imps, no recover" during a Raid
      Leader run — a dead, raid-grouped roster bot had NO revival path at all.** Confirmed from
      mod-playerbots source: a dead bot only follows an ALSO-dead master (a spectating Raid Leader
      doesn't die), and the real release-spirit/reclaim-corpse packets only fire by mirroring the
      human master's own client actions. The one real self-revive mechanism (`ProcessBot`'s own
      randomized revive timer, same "self-heals in a few minutes" behavior already relied on for an
      ungrouped dead bot) only ran because this sweep called `ProcessBot` on the bot — and the sweep
      skipped every grouped bot outright, dead or alive, to avoid fighting Raid Leader's control of
      a living bot. Fixed: only skip a grouped bot while it's ALIVE; a dead grouped bot now falls
      through to the same `ProcessBot` call, whose death branch is a pure state check/timer that
      can't touch movement or combat, so this can't pull a bot away from its raid. New debug
      counter: `dead-grouped-revive`. Does NOT add synchronized full-raid-wipe recovery — each bot
      still revives on its own random timer, not all together; that's still Raid Leader's own gap
      to close if wanted. `.guildprog version` → v0.4.5. Scope-depth-checked, build-unconfirmed, not
      yet live-tested — needs a real rebuild + retest.
- [x] **v0.4.6 (2026-08-31, user-requested: "we need a dedicated item to level syncer that auto
      updates guild members, gprogression new char > level 60 > bots level 60 but no gear again").**
      New finding on a genuinely fresh (non-recycled) character: an adopted member reached level 60
      with no gear at all, through the same incremental `Randomize(true)` path v0.4.2/v0.4.3 already
      narrowly patched for the `RandomizeFirst` race — but this wasn't that race. No single confirmed
      root cause pinned down from source alone this time. Per the user's explicit ask, built a
      dedicated mechanism instead of chasing another narrow condition: `SyncBotLevel` still applies
      the level via the same non-destructive `Randomize(true)`, but now unconditionally calls a new
      `SyncMemberGear` (`PlayerbotFactory::DestroyEquippedGear` + `InitEquipment(false)`) on every
      single level correction — deterministic, non-incremental, idempotent, always leaves the bot
      correctly geared for its current level regardless of which path caused the mismatch. Only
      equipped item slots touched; bags/skills/spells/quests/talents/pet/reputation untouched.
      `.guildprog version` → v0.4.6. Scope-depth-checked, build-unconfirmed, not yet live-tested.
- [x] **RESOLVED, v0.4.7 (2026-08-31), TOP PRIORITY user-requested: "always idle they never play
      regardless of level."** The `GuildStrategy`/`GuildTriggers` lead flagged below (this file's own
      earlier entry) turned out to be a dead end on closer reading: `"guild"` strategy is registered in
      `StrategyContext`'s factory map but never actually `AddStrategy`'d onto any bot's default stack
      anywhere in `mod-playerbots` source — it's dead/unused for this purpose, not a root cause. The
      REAL root cause, confirmed by reading `AiFactory::AddDefaultNonCombatStrategies`
      (`Bot/Factory/AiFactory.cpp`, ~lines 591-631): the strategies that actually drive a bot to
      wander/grind/quest on its own (`"grind"`, plus `"new rpg"`/`"rpg"`/`"move random"`) are ONLY added
      when `RandomPlayerbotMgr::IsRandomBot(player)` is true at `ResetStrategies()` time — and
      `IsRandomBot()` checks membership in `RandomPlayerbotMgr`'s PRIVATE `currentBots` set, which a
      roster bot (logged in via the public `AddPlayerBot(guid, 0)`) is never inserted into. So the
      entire autonomous-wander block was silently skipped at strategy-BUILD time for every roster bot,
      100% of the time — not a cooldown, not a timing gap, which is exactly why it was reproducible at
      every level. `PlayerbotAI::ResetStrategies`'s own `load` parameter is dead/unused
      (`void PlayerbotAI::ResetStrategies(bool /*load*/)`), ruling out the earlier hypothesis that
      `IsRandomBot` differentiated the CALL path itself — it only gates what gets added inside
      `AddDefaultNonCombatStrategies`. Fix, entirely within this module: `GrantAutonomousStrategies`
      adds `"+grind"` plus the config-appropriate wander strategy via the same public
      `PlayerbotAI::ChangeStrategy` API already used elsewhere in this project (Raid Leader's
      follow-suppression), every idle-roster sweep pass, for every currently-ungrouped roster bot;
      `RevokeAutonomousStrategies` strips it back out the instant a bot is grouped. New
      `GuildProgression.AutoGrantAutonomy` (default on). `.guildprog version` → v0.4.7.
      Scope-depth-checked, build-unconfirmed, not yet live-tested.
- [x] **RESOLVED, v0.4.7 (2026-08-31), user-reported: "not sure if this a playerbot bug/feature, but it
      does not show them having any talents applied."** Confirmed real and source-verified, not a
      playerbot bug: `PlayerbotFactory::Randomize`'s incremental path (which `SyncBotLevel` uses) only
      (re)initializes talents when `!incremental || !equipAndSpecPersistence || bot->GetLevel() <
      equipAndSpecPersistenceLevel`; this server's live `playerbots.conf` has both
      `AiPlayerbot.EquipAndSpecPersistence=1` and `EquipAndSpecPersistenceLevel=1` (defaults), so
      `bot->GetLevel() < 1` is never true — the incremental sync NEVER assigns talents, by design (the
      feature exists to protect a bot's real, deliberately-set spec from an ordinary level-up sync). New
      `SyncMemberTalents`, same "dedicated syncer" philosophy as v0.4.6's gear fix: only acts when
      `bot->GetFreeTalentPoints() > 0`, calling `PlayerbotFactory::InitTalentsTree(false, true, false)`
      (`reset=false` — never clears existing talents, can't clobber a real build). Wired into
      `SyncBotLevel` for future level-ups AND a standalone idle-sweep catch-up for already-synced,
      already-talentless bots. New `GuildProgression.AutoSyncTalents` (default on).
      Scope-depth-checked, build-unconfirmed, not yet live-tested.
- [ ] Dead lead, kept for the record (2026-08-31): `GuildStrategy.h`/`GuildTriggers.h`
      (`mod-playerbots/src/Ai/Base/Strategy/GuildStrategy.h`, `.../Ai/Base/Trigger/GuildTriggers.h`) was
      flagged as a promising idle-bot lead in an earlier handoff. Read in full this session:
      `GuildStrategy` (a `NonCombatStrategy` subclass wrapping `PetitionTurnInTrigger`/
      `BuyTabardTrigger`/`LeaveLargeGuildTrigger`) is registered in `StrategyContext`'s factory map
      (`creators["guild"] = &StrategyContext::guild;`) but never actually `AddStrategy`'d onto any bot's
      default stack anywhere else in `mod-playerbots` source — confirmed dead for the "why are roster
      bots idle" question. The real cause is the `IsRandomBot()`/`currentBots` gap above.
- [ ] Not yet covered: an adopted member who is *currently online and doing ordinary Playerbots autonomous activity* keeps doing that activity — Phase 2 only guarantees identity/membership/role/level stability, not "on call and ready to raid." See the "Guild Ready" reservation-layer note below and in `docs/DESIGN.md` — that's Phase 3/4 territory, deliberately deferred until roster identity (this phase) is proven, per the priority doc's own ordering rule.
- [x] **Confirmed against a real build (2026-08-29):** `.guildprog fill` (via the Envoy NPC, which now auto-calls it — v0.3.1) adopted 39 real characters into the real in-game guild roster window (screenshot-confirmed: "40 Guild Members (1 Online)... Adopted 39 member(s). Roster now has 39 member(s)."). `.guildprog roster`/`.guildprog role` and the level-sync hooks are still unconfirmed in-game (not yet exercised in the test session).
- [x] v0.3.1: NPC "Found" gossip now auto-fills the roster right after founding/binding (previously a separate `.guildprog fill` step) — covers both branches (fresh-found and bind-existing) identically.
- [x] Roster size ("open it up to 50?") answered: already fully data-driven via `guild_progression_profile_slot`, no code change needed. Example 49-bot profile added at `data/sql/characters/examples/roster_profile_50_example.sql`.
- [x] **Bug found from the real-server test, fixed in v0.3.2:** `.guildprog role` reported "no detailed usage" for any invocation — root cause was two plain (non-`Optional`) `std::string` params; fixed by matching the `Optional<std::string>` pattern `.guildprog fill`/`create` already use, with real usage text on a missing argument.
- [x] **Bigger bug found from the same test, fixed in v0.3.2:** none of the 39 adopted characters were ever actually online, and none leveled up even after the owner leveled and relogged. Root cause: `FillRoster`/`AdoptMember` only ever did the guild-membership/database side — it never logged a single adopted character into the world, and the AddClass account pool it adopts from is deliberately exempt from `RandomPlayerbotMgr`'s own automatic login cycle (that's what keeps identity stable), so nothing else was going to either. `AdoptMember` now calls the real `.playerbot add <name>` command path itself (`PlayerbotMgr::HandlePlayerbotMgrCommand`) to bring a freshly adopted bot online, gated by new `GuildProgression.AutoLoginOnAdopt` (default on); new `.guildprog online [count]` command catches up rosters (like this one) adopted before the fix existed.
- [ ] Get a real `docker compose build` + in-game confirmation of the v0.3.2 fixes: `.guildprog online` actually logs in the existing 39-member roster, `.guildprog role` prints usage/works correctly, and level sync applies once members are online.
- [x] **v0.3.3: roster auto-logs in with its owner, no command needed.** `.guildprog online` (v0.3.2)
      proved the login mechanism works but still required the player to remember to run it. New
      `OnOwnerLogin` `PlayerScript::OnPlayerLogin` hook body: on every owner login, calls the same
      `LoginOfflineRoster(owner, 0, ...)` path `.guildprog online` already uses (requestedCount=0 =
      no cap, catch the whole bound roster up). Gated by new `GuildProgression.AutoLoginWithOwner`
      config flag (default on); silent unless it actually logged someone in, so an already-fine
      roster is never spammed on every relog. `.guildprog version` bumped to v0.3.3.
      Scope-depth-checked, build-unconfirmed, not yet live-tested.
- [ ] **Live-test finding (2026-08-30): v0.3.3 alone was not enough.** After a real rebuild+restart,
      the roster still came up offline ("guild not working all offline", "no guildies again").
      Root cause not pinned down (possibly `PLAYERHOOK_ON_LOGIN` timing, possibly something else;
      core source for the hook isn't available here to dig further) — rather than keep chasing an
      unconfirmed cause, **v0.3.4** adds a periodic `WORLDHOOK_ON_UPDATE` safety-net sweep
      (`GuildProgressionMgr::OnWorldUpdate`, mirroring Raid Leader's existing `OnUpdate` pattern):
      every `GuildProgression.AutoLoginSweepIntervalMs` (default 30s), every currently online guild
      owner is re-checked and any offline roster member is brought online the same real way. New
      `GuildProgression.AutoLoginPeriodicSweep` config flag (default on). `.guildprog version`
      bumped to v0.3.4. Scope-depth-checked, build-unconfirmed, not yet live-tested — this needs a
      real retest before it can be called done, and if the roster still comes up offline even with
      the sweep running, that points at something more structural (e.g. `_guildIdByOwner` not being
      populated at all after a restart) rather than a login-hook timing gap.
- [x] **Live-test finding (2026-08-30): v0.3.4's sweep worked, but login itself was wrong.** User
      confirmed the roster does come online now, but reported it teleporting to and grouping with
      them ("stuck with 49 followers"), chat flooding with repeated add attempts every sweep, and —
      most consequential — the whole raid periodically snapping back to the real player's position
      instead of the spectate proxy/Main Tank even after Raid Leader hotfixes 1-3 landed ("returning
      to player is a problem still"). Root cause: `BringMemberOnline` routed every login through the
      real `.playerbot add <name>` command, which registers the bot as the *owner's own* controlled
      companion (grouped, moved, capped by `maxAddedBots` — and, critically, its Playerbots "master"
      becomes the real player from then on, which is exactly what `FollowAction` snaps back to
      whenever Raid Leader's follow-suppression lifts). **v0.3.5** fixes this: login now calls
      `RandomPlayerbotMgr::AddPlayerBot(guid, 0)` directly, the same real entry point but unmastered
      — no group, no teleport, no chat spam, no gear side effects, matching this project's own
      "autonomous until recalled" design intent (`docs/DESIGN.md` §19a). Scope-depth-checked,
      build-unconfirmed, not yet re-tested live.
  - [x] Live-retested 2026-08-30: confirmed working — no more teleport/group/chat-flood, and
        inviting a roster member correctly brings it to the owner's group (normal WoW group-invite
        behavior). Surfaced the next real gap, see v0.3.7 below.
- [x] **v0.3.7 (live-test finding, 2026-08-30): idle roster bots now actually grind/quest/gear
      themselves.** "bots seem to sit idle... if our guild bots dont play, they will never gear,
      which i did account for with auto gearing but i didnt account for gearing in leveling."
      Root cause, confirmed from `mod-playerbots` source: `RandomPlayerbotMgr::AddPlayerBot(guid,
      0)` (our v0.3.5 login fix) never inserts the bot into `RandomPlayerbotMgr`'s private
      `currentBots` set, which is the ONLY thing that makes its internal per-tick loop
      (`ProcessBot(uint32)`, private) drive a bot's autonomous grind/quest/gear behavior — so our
      roster bots log in fine but are structurally invisible to the mechanism that would otherwise
      make them play on their own. No `NO_XP_GAIN` or similar leveling block found — purely an
      activation gap. Fix: a new periodic sweep (`ActivateIdleRosterBots`, same cadence as the
      login sweep) calls the PUBLIC `RandomPlayerbotMgr::ProcessBot(Player*)` overload — the exact
      same idle-detection/gear/quest-travel logic, no `currentBots` dependency — once per online
      roster bot that isn't currently grouped with a real player (skipped while grouped so
      inviting a bot into a raid doesn't get fought by this nudge). New config
      `GuildProgression.AutoActivateIdleRoster` (default on). Scope-depth-checked,
      build-unconfirmed, not yet live-tested.
  - [ ] Not yet tested live: whether the activation actually produces visible leveling/gearing
        over a real play session (needs enough real time online-and-ungrouped to see Randomize/
        RandomTeleportForLevel actually fire and stick — mod-playerbots' own randomize/teleport
        intervals can be many minutes, so this needs a longer soak than a quick smoke test).
- [x] **v0.3.8 (2026-08-30, same session): idle-roster sweep now reports WHY a bot wasn't nudged.**
      The deployment-config fix below got `GuildProgression.Debug` actually live, and a real
      `Server.log` trace confirmed the sweep IS running correctly (49 checked, 31 nudged on the
      first pass, then settling to mostly 0/occasionally 1 nudged per pass over a long stretch) --
      but "bots still idle... confirmed by same one in graveyard" kept being reported, and the plain
      checked/nudged counters can't say whether that's healthy (bots busy with what they were told)
      or stuck. `ProcessBot` returning false covers two different cases this module previously
      couldn't tell apart: dead-and-waiting-out-mod-playerbots'-own-revive-timer (self-heals within a
      few minutes, confirmed from source -- not a bug), versus alive-but-stuck-non-idle (a real,
      unresolved bug this module has no visibility into, since `TravelTarget` internals aren't public
      API surface used anywhere else here). Added: the debug log now splits into
      `grouped-skipped`/`dead-pending-revive`/`alive-not-idle` counts plus up to 5 sampled
      alive-not-idle bot names, so the next "confirmed idle" report can be checked directly against
      the log instead of guessed at. Diagnostics only -- no behavior change. `.guildprog version` ->
      v0.3.8. Scope-depth-checked, build-unconfirmed, not yet re-tested live.
  - [x] Live retest happened faster than expected and answered its own question: "our graveyard bot
        made soulstones and healthstones and drank up so it was active" (v0.3.8's own diagnostic was
        never needed to catch this in the log -- the user's direct observation confirmed
        `Randomize()` had fired) followed by continued no-movement, and a level-1 retest reproduced
        the exact same symptom on a fresh roster, ruling out level cap. Root cause confirmed from
        source without needing `TravelTarget` internals at all: see v0.3.9 below.
- [x] **v0.3.9 (2026-08-30, same session): idle roster bots now force-travel independent of
      mod-playerbots' own randomize gate.** Root cause: `ProcessBot`'s idle detection is a two-stage
      gate -- first pass only calls `Randomize()`, then arms a re-randomize cooldown of
      `AiPlayerbot.MinRandomBotRandomizeTime`..`MaxRandomBotRandomizeTime` (2 HOURS to 2 WEEKS on this
      server's live `playerbots.conf`) before `ProcessBot` looks at its teleport sub-branch again for
      that bot. Fixed: `GuildProgression.AutoForceRosterTravel` (default on) calls
      `RandomTeleportForLevel` directly every sweep (public API, no cooldown of its own) for any
      alive/out-of-combat/ungrouped roster bot found non-idle, paced by its own
      `GuildProgression.RosterTravelIntervalMs`-backed event key (default 300000ms) instead of
      mod-playerbots' multi-hour/week gate. `.guildprog version` -> v0.3.9. Scope-depth-checked,
      build-unconfirmed, not yet re-tested live.
  - [ ] Needs a live retest: confirm the graveyard-stuck bot and similar reports actually start
        moving again within `RosterTravelIntervalMs`, and that `forced-travel` shows non-zero in the
        debug log during a real idle stretch.
  - [ ] Not yet verified: whether level cap independently affects `RandomTeleportForLevel`/
        `GetTeleportLocations` for a max-level character (the user's original hypothesis) -- ruled out
        as the PRIMARY cause of the no-movement symptom by the level-1 retest, but worth confirming
        max-level bots actually receive valid teleport destinations once force-travel is live-tested.
  - [ ] Open design question, not addressed by this fix: mod-individual-progression (a well-known
        third-party AzerothCore module the user evaluated and decided NOT to adopt directly — see
        `PROGRESSIONSPINEDESIGN.md`) demonstrates real per-character content soft-locking via
        NPCs/GameObjects that are progression-aware. The user wants that same idea (soft-locked
        content gating, not a revived attunement quest chain) built as our own custom system
        through the progression-spine NPC (Marshal Ondrik Cyclops) instead of adopting the
        third-party module. Not yet designed — see PROGRESSIONSPINEDESIGN.md for the next pass.

## Progression Spine (PROGRESSIONSPINEDESIGN.md build order) — catalog started, v0.4.0/v0.4.1/v0.4.2

- [x] Step 1: `guild_progression_milestone` schema (`2026_08_30_00_guild_progression_milestone.sql`).
- [x] Step 2: seed the full bracket 60/70/80 spine exactly per PROGRESSIONSPINEDESIGN.md section 3.
- [x] Step 4: `.guildprog progression` read-only status command — LEVEL/RAID_CLEAR checked live,
      DUNGEON_COUNT/ELITE_KILL_COUNT honestly reported "not yet tracked."
- [x] `GuildProgressionMgr::RecordBossKill`/`HasBossKillCredit` built, wiring `guild_progression_boss_kill`
      (schema-only since Phase 1) up to real reads/writes for the first time.
- [x] **Step 5 (v0.4.1): Marshal Ondrik Cyclops guidance NPC.** `npc_guild_progression_ondrik.cpp`,
      gossip branch 1 only ("How's my guild doing?") wired to the same `PrintProgressionStatus` step 4
      already built. Two `creature_template` rows (990110 Alliance, 990111 Horde), faction/model reused
      verbatim from the already-verified-real Envoy rows — no new/guessed game data. Deliberately no
      spawn row (no authoritative hub-city coordinate source, unlike the Envoys' `playercreateinfo`
      data) — placement is `.npc add 990110`/`990111` in-game once the migration applies. Branches 2/3/4
      (achievements/rewards/DK exchange) deliberately not stubbed — their schemas don't exist yet.
      Scope-depth-checked, build-unconfirmed, not yet live-tested.
  - [ ] Needs a real `docker compose build` (both `ac-worldserver` and `ac-db-import`, per the
        `cyclops.sh` fix below) + in-game confirmation: the migration applies cleanly, both entries
        spawn correctly via `.npc add`, gossip branch 1 reports the same status `.guildprog progression`
        does, and placing a copy near a raid entrance (the design doc's other placement note) works the
        same way.
- [ ] **Not wired: nothing calls `RecordBossKill` yet.** Needs Raid Leader's own "expose completion to
      Guild Progression" hook (a raid's last boss dying) — that hook isn't built in
      `mod-playerbot-raid-leader` yet either. Until it exists, every RAID_CLEAR stage will report "not
      yet" even after a real clear. Tracked in `RAIDLEADERAUTOPATHRESEARCH.md`/project-status.md too.
- [ ] Raid-key accuracy pass: only `"mc"` is a confirmed-real `RaidLeaderRaidFlowProfile::key` today —
      every other seeded raid key (`ony`, `bwl`, `zg`, `aq20`, `aq40`, `naxx40`, `kara`, `gruul`, `mag`,
      `ssc`, `tk`, `hyjal`, `bt`, `za`, `sunwell`, `naxx80`, `os`, `eoe`, `ulduar`, `toc`, `icc`, `rs`) is
      proposed naming, not cross-verified (most have no Raid Leader profile at all yet) — a SQL edit to
      `guild_progression_milestone.requirementValue`, not a recompile, once/if a raid's real key differs.
- [ ] Step 11 (PROGRESSIONSPINEDESIGN.md section 0f/12): instance-entry gating via
      `Player::GetPlayerSetting`/`UpdatePlayerSetting`, blocked on flipping `worldserver.conf`'s
      `EnablePlayerSettings` (currently 0) and confirming that's safe to turn on for this server.
- [ ] Steps 0b/0c/0d/0e (GEAR_STEP mechanism, Death Knight exchange, dungeon-quest-via-NPC, difficulty
      tuning) — not yet started, not yet researched.
- [ ] Get a real `docker compose build` + in-game confirmation: `dbimport` applies the new milestone
      schema/seed cleanly, `.guildprog progression` prints the right spine for a real guild's bracket,
      LEVEL stages flip to "cleared" as the player actually levels.

## Phase 3 — 40-player raid assembly

- [ ] Asynchronous state machine: validate → select 39 eligible bots → request login → wait → invite/group → convert/form raid → set Main Tank flag → stage → READY.
- [ ] Strict bracket eligibility — never fill a missing slot with an under-level bot; fail observably instead.
- [ ] Structured failure logging for every state-machine transition and rejection.
- [ ] **Cyclops Group Content Architecture** (user-captured, 2026-08-29, `docs/DESIGN.md` section 19b): generalizes "Guild Ready" below to cover 5-player dungeon content too (Raid Leader becomes a general "group content director" with RAID MODE / DUNGEON MODE sharing one lifecycle), proposes a small `ContentRequest`/`PreparedGroup`/`RunResult` handoff contract with Raid Leader, and sets the long-term direction: setup-time roster configuration (guild name, Main Tank, custom names) via a launcher step writing to `guild_progression_profile_slot`, and an eventual in-game Cyclops addon as the normal player interface, with commands staying a dev/debug surface underneath it. Read this before designing Phase 3/4's actual handoff struct.
- [ ] **"Guild Ready" reservation layer** (user-captured idea, 2026-08-29, see `docs/DESIGN.md` section 19a for the full writeup): a generic "grab whichever bots are idle" raid assembler isn't good enough for a persistent roster — an adopted member who's mid-quest/travelling/otherwise busy with ordinary Playerbots autonomous life must be *recalled*, not silently swapped for an arbitrary idle stranger. Planned as `.guildready <raid>`: reserve the canonical roster (new ownership state `NORMAL -> GUILD_RESERVED -> ...`), safely end/interrupt busy members' current activity per a busy-bot handling matrix (idle/grinding/combat/dead/flight-path/other-group all handled differently), log in anyone offline, group, apply roles + MT, stage at an authored per-raid staging point (`GuildProgression.RaidAssembly.TravelMode` config: TELEPORT first, HYBRID/NATURAL later), then hand off to Raid Leader the same way section 19 already describes. This is the mechanism that will make "the composition Phase 2 filled" and "the raid you can actually start tonight" the same thing.

## Phase 4 — Raid Leader handoff

- [ ] Expose the active roster through normal AzerothCore group state.
- [ ] Set `MEMBER_FLAG_MAINTANK` on the assembled raid's Main Tank.
- [ ] Verify Playerbots recognizes the same MT Guild Progression assigned.
- [ ] Hand control to `mod-playerbot-raid-leader` without duplicating its navigation/pull logic — Guild Progression stages the raid, Raid Leader runs it.

## Phase 5 — boss credit and milestones

- [ ] Persist boss kills into `guild_progression_boss_kill`, keyed so duplicate credit processing (e.g. a log replay or double hook fire) is safe.
- [ ] Data-driven milestone requirements, including multi-boss milestones.
- [ ] Progression stage advances exactly once per milestone; restart preserves it.
- [ ] Mechanism to exclude practice/test clears from credit.

## Phase 6 — gear progression

- [x] Guarantee prepared level-60 Warrior/Paladin tanks have a one-hand weapon and shield while
      preserving valid weapons and storing displaced equipment safely.
- [ ] Role/class item-rule engine driven by `guild_progression_gear_rule`.
- [ ] Start with a small proof library (a handful of items/roles), not full raid coverage.
- [ ] Offline catch-up: a member who was absent for a kill can still receive rule-eligible gear later.
- [ ] Expand curated 60/70/80 libraries as data, not code.

## Phase 7 — continuous 60 → 70 → 80 guild

- [ ] Advance the same persistent identities across brackets rather than replacing them.
- [ ] Preserve names, GUID/identity where appropriate, guild membership, roles, history, legendary ownership.
- [ ] Bench/veteran policy (`GuildProgressionRosterState`) instead of character replacement.

## Phase 8 — wider progression systems

- [ ] Bot legendary rewards.
- [ ] Simplified attunements / guidance NPC.
- [ ] Death Knight recruitment/replacement.
- [ ] Dungeon roster selection (separate from the raid system).
- [ ] Guild achievements and rewards.
- [ ] Launcher/status integration (`wowprogressionlauncherv0.2.sh` or its successor).

## Phase 9 — guild-life features

- [ ] Attendance tracking.
- [ ] First-kill history.
- [ ] Promotions.
- [ ] Former Main Tanks record.
- [ ] Wipe/clear records.
- [ ] Personality/chat flavor.
- [ ] Hall of Fame / presentation features.

## Housekeeping

- [x] **Launcher fix (2026-08-30): `cyclops.sh` only ever rebuilt `ac-worldserver`, never
      `ac-db-import`.** Live-reported blocker: worldserver aborted on startup with `[1146] Table
      'acore_characters.guild_progression_milestone' doesn't exist`, even though the v0.4.0 migration
      was correctly written and committed. Root cause, confirmed from `apps/docker/Dockerfile`:
      `ac-db-import` is a SEPARATE Docker build target/image that COPYs `modules/`/`data/` in at BUILD
      time and applies any pending SQL under each module's `data/sql/*/updates/` at container start —
      `ac-worldserver`'s own image deliberately never runs migrations itself
      (`AC_UPDATES_ENABLE_DATABASES=0`). `cyclops.sh`'s `rebuild_worldserver()` only ever built
      `ac-worldserver`, so a new migration (this module's own `guild_progression_milestone` table)
      never made it into the db-import image and therefore never got applied — not a bug in this
      module's SQL or C++. Fixed in the launcher itself (not this module): `rebuild_worldserver()` now
      also rebuilds and runs `ac-db-import` on every rebuild, so this class of bug can't silently
      recur. Immediate unblock for an already-broken deploy: `docker compose build ac-db-import &&
      docker compose up ac-db-import`, then start worldserver as usual.
- [x] **Deployment fix (2026-08-30): the live server never had a `mod_playerbot_guild_progression.conf`
      at all.** While chasing why roster bots still sit idle after v0.3.7 (live-confirmed idle for
      3+ minutes), found the deployed `env/dist/etc/modules/` directory only ever had a
      `.conf.dist` template stuck at a very early version (stops right after `DefaultBracket` —
      missing `LevelSync`, `AutoLoginOnAdopt`, `AutoLoginWithOwner`, `AutoLoginPeriodicSweep`,
      `AutoActivateIdleRoster`, everything) and no live `.conf` at all, so literally every option
      this module reads has been running on hardcoded C++ defaults this whole project — including
      `GuildProgression.Debug`, which meant the idle-roster sweep's own diagnostic log line
      (gated `if (_config.debug && rosterSize > 0)`, `GuildProgressionMgr::ActivateIdleRosterBots`)
      could never appear, and there is no in-game command to toggle it (confirmed: no
      `HandleDebug`-style handler exists in this module's source). Fixed by writing a real,
      complete `.conf` (matching the current source-tree template, with `Debug = 1`) and a
      refreshed `.conf.dist` directly to the deployed path via the device bridge. This does not by
      itself fix the idle-roster symptom — it makes the sweep's own log line finally able to appear
      after the next restart, which is the next real diagnostic step. Same open question as
      `mod-playerbot-raid-leader`: why isn't the normal deploy/rebuild step syncing `conf.dist`
      templates from the module source tree into `env/dist/etc/modules/`?
- [x] `PLAYERBOT_FOUND` CMake guard added back (mirrors `mod-playerbot-raid-leader/CMakeLists.txt`) now that Phase 2 has a real hard dependency on `mod-playerbots` headers (`RandomPlayerbotMgr.h`, `PlayerbotFactory.h`, `PlayerbotAIConfig.h`).
- [x] Undead Envoy (990105) re-anchored from Deathguard Simmer to Calvin Montague — closer to the real Deathknell starting corridor (see v0.2.1/v0.3.0 changelog entries).
- [ ] Get a real `docker compose build` / `dbimport` pass from the user's server for the Phase 2 drop (roster adoption, `.guildprog fill/roster/role`, level sync) — written and reviewed against the user's real fork headers but not yet compiled.
- [ ] Open: verify all eight Envoy spawn points against `playercreateinfo` (the authoritative character-creation spawn table), not just "a real nearby quest giver" — user asked that every Envoy stand right where a brand-new character of that race actually appears, not just somewhere real in the correct zone.
