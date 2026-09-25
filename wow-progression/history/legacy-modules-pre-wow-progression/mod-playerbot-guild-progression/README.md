# Playerbot Guild Progression

`mod-playerbot-guild-progression` is an AzerothCore 3.3.5a module for the WoW Progression repack. It owns **who** is in the persistent bot guild, **what role** they hold, and **what the guild has earned** — the layer beneath `mod-playerbot-raid-leader` (which owns what the raid does next) and Playerbots itself (which owns how a bot fights).

> **Guild Progression owns identity and record. Raid Leader owns raid flow. Playerbots owns combat.**

This module does not move bots, pull bosses, or touch combat AI. Its entire job in this phase is to persist a small set of objects across a server restart without losing or duplicating state, per `GUILDPROGRESSIONPRIORITY.md` Phase 1's acceptance rule.

## Current project status

**v0.6.5 — Cyclops Tool replaces profession-tool clutter.** Item 990204 is the one permanent tool
for mining, skinning, blacksmithing, engineering, enchanting, cooking, and equivalent carried-tool
checks. Profession crafting stations are removed narrowly; recipes, materials, skills, and physical
gathering remain. The matching controlled-client patch keeps its crafting UI in agreement.

**v0.6.4 — raid preparation is now content-safe.** Marshal Ondrik and the Cyclops Eye offer explicit
Molten Core, Blackwing Lair, and Zul'Gurub raid choices. The addon no longer silently holds `mc`
while displaying "Select a raid...", preventing a BWL entry from inheriting an MC preparation.

**v0.6.3 — Molten Core's legendary drops now respect progression time.** Eye of Sulfuras and both
Bindings of the Windseeker have an exact 50% chance from their original bosses. Post-clear automatic
dismissal also preserves the completed preparation state and its recorded progression credit.

**v0.6.2 — prepared plate tanks now arrive with defensive equipment.** Level-60 Warrior and Paladin
Main Tanks/Tanks are validated for a one-hand weapon and shield after every preparation refit. A
valid weapon, including Raider's Thunderfury, is retained; displaced equipment is stored in bags.
Druids and Death Knights keep their natural class loadouts.

**v0.6.1 — formed companies can now stand down cleanly.** `.guildprog dismiss` releases the
managed-roster Playerbots from the owner's current or still-assembling party/raid, without touching
real players or unrelated bots. The same action is available through the Cyclops Eye's Ondrik menu
and the Cyclops Raid Leader addon.

**v0.6.0 — raid repetition now develops the company as well as recording first kills.** Full clears
are counted once per instance lockout. The player's first three Molten Core clears each guarantee a
different class Tier 1 item; clear three independently refits the roster from class/spec epic pools.
MC x5 plus Zul'Gurub x1 and Blackwing Lair x1 awards the roster Main Tank the distinct `Raider's
Thunderfury`. Reward claims, mail fallback, and raid totals persist across restarts. Legendary quest
materials retain their raid journeys with substantially less lottery repetition. Raid health and
outgoing damage are independently tunable for the 60, 70, and 80 endgame brackets; shipped values are
neutral pending measured live retuning rather than guessing difficulty multipliers.

**v0.5.4 — the Cyclops Eye is the sole player-facing guild front door.** The eight static starting-
zone Envoys are no longer spawned. Using the Eye summons Ondrik and opens the same menu, which now
contains the real found-or-bind operation and its automatic roster fill. The introductory "The Eye
Opens" quest awards the company's first standard Guild Tabard.

**v0.5.3 — Cyclops war offerings.** Marshal Ondrik now offers repeatable level-60 material-and-gold
turn-ins for the major vanilla world buffs. Completing one applies the selected authentic aura to
every living, online member of the player's current party or raid; the Dire Maul offering grants all
three tribute buffs together. Costs remain deliberately small (one vanilla trade-good stack plus
2–3 gold) so preparation has texture without restoring the original travel and timer burden.

**v0.4.7 — autonomous wander strategies + talent syncer (the "always idle" fix), TOP PRIORITY
user-requested.** Root cause for "always idle, never play regardless of level" confirmed from
mod-playerbots source (`AiFactory::AddDefaultNonCombatStrategies`): the strategies that make a bot
wander/grind/quest on its own are only added when `RandomPlayerbotMgr::IsRandomBot()` is true at
login, which checks membership in a PRIVATE set a roster bot (logged in via the public
`AddPlayerBot(guid, 0)`) is never inserted into — so the entire autonomous-wander block was silently
skipped, 100% reproducible at every level. Fixed without touching mod-playerbots: `GrantAutonomousStrategies`
adds `"+grind"` plus the server-appropriate wander strategy via the same public
`PlayerbotAI::ChangeStrategy` API this project already uses elsewhere, every idle-roster sweep pass,
for every ungrouped roster bot; `RevokeAutonomousStrategies` pulls them back out the instant a bot is
grouped, so it stays obedient under Raid Leader or a real group leader instead of wandering off.
Separately, "does not show them having any talents applied" is confirmed as a real, source-verified
gap: an incremental level-sync never assigns talents while this server's `AiPlayerbot.
EquipAndSpecPersistence` is on (the default) — correct for protecting a real build, but leaves a
genuinely fresh character at zero spent points forever. New `SyncMemberTalents` only ever acts when a
bot has unspent talent points, and can never clobber a real build. `.guildprog version` → v0.4.7.
Build-unconfirmed, not yet live-tested.

**v0.4.6 — dedicated item-to-level gear syncer.** User-requested: "we need a dedicated item to level
syncer that auto updates guild members, gprogression new char > level 60 > bots level 60 but no gear
again." A genuinely fresh (non-recycled) character's adopted member reached level 60 with no gear at
all, through the same incremental `Randomize(true)` path v0.4.2/v0.4.3 already narrowly patched for the
`RandomizeFirst` race — but this wasn't that race, and no single root cause was pinned down from source
alone. Per the user's explicit ask, `SyncBotLevel` still applies the level via the same non-destructive
`Randomize(true)` (talents/spells/quest progress survive it), but now unconditionally calls a new
`SyncMemberGear` on every single level correction: `PlayerbotFactory::DestroyEquippedGear` +
`InitEquipment(false)`, deterministic and non-incremental, always leaves the bot correctly geared for
its current level regardless of which path caused the mismatch. Idempotent — safe to call on an
already-correctly-geared bot. Only equipped item slots touched; bags/skills/spells/quests/talents/pet/
reputation untouched. `.guildprog version` → v0.4.6. Build-unconfirmed, not yet live-tested.

**Still open, confirmed persistent:** "always idle they never play regardless of level" — the user has
explicitly ruled out "just needs more time." The idle-roster sweep is confirmed correctly wired and
firing; a promising, not-yet-investigated lead is `GuildStrategy`/`GuildTriggers` in `mod-playerbots`
source (a real player-led guild may get a different default AI strategy stack than an ambient bot) —
see `TODO.md` for the full trail.

**v0.4.5 — a dead, raid-grouped roster bot can now actually revive.** Live-test finding from a Raid
Leader Molten Core run: "wiped on imps, no recover." Confirmed from mod-playerbots source there was no
revival path at all for a bot that dies while raid-grouped — a dead bot only follows an ALSO-dead
master (no help from a spectating Raid Leader session that never dies), and the real
release-spirit/reclaim-corpse actions only fire by mirroring the human master's own client packets. The
one real self-revive mechanism a roster bot has, `RandomPlayerbotMgr::ProcessBot`'s own randomized
revive timer, only ran because this module's idle-roster sweep called `ProcessBot` on the bot — and
that sweep skipped every grouped bot outright, dead or alive, to avoid fighting Raid Leader's control
of a living bot. Fixed: the sweep now only skips a grouped bot while it's ALIVE; a dead grouped bot
falls through to the same `ProcessBot` call every other roster bot gets — its death branch is a pure
state check/timer, never movement or combat, so this can't pull a bot away from its raid. New debug
counter `dead-grouped-revive`. Does **not** add a synchronized full-raid-wipe recovery system — each
bot still revives on its own random timer, not all together at once; that's still a Raid Leader-side
gap (documented there as explicitly out of scope for its own v0.4.5 pack-to-pack recovery pacing).
`.guildprog version` → v0.4.5. Build-unconfirmed, not yet live-tested.

**v0.4.4 — fresh guilds now adopt the LEAST-leveled pool bots first.** Live-test finding (2026-08-31),
right after v0.4.3: a level 1 character's brand new guild adopted members that were correctly level 1
in body but "learnt everything" — full spellbook, a Felhunter pet (a real level-30+ warlock ability),
achievements already popped. Same "incremental Randomize never downgrades" pattern v0.4.3 found for
gear, showing up in spells/pet/achievements instead — none of which this module can safely strip back
down (no unlearn API used anywhere in this codebase; achievements are a permanent Blizzard-side record
with no supported revoke path). Root cause was this module's own adoption query, not `mod-playerbots`:
`FillRoster`'s candidate SQL used `ORDER BY level DESC`, deliberately picking the MOST-leveled
available AddClass-pool character for each slot — backwards for a fresh low-level guild, since the
shared/reused pool (this session alone has founded roughly a dozen test guilds) has plenty of
characters previously leveled to 60, and adopting one forces `SyncBotLevel` to sync DOWNWARD, the one
direction mod-playerbots' incremental Randomize doesn't fully support. Fixed: `ORDER BY level ASC`
instead — adoption now prefers the least-developed eligible candidate, biasing every future sync
toward the well-tested "up" direction ("level sync works tho, im 60 they are 60") instead of down.
Does not retroactively clean an already-adopted over-leveled member on an existing guild — there is
still no disband/reclaim command. `.guildprog version` → v0.4.4. Build-unconfirmed, not yet
live-tested.

**v0.4.3 — level-sync correction now also fixes gear, not just the level number.** Live-test finding
(2026-08-31), reported right after v0.4.2 shipped: "bots still same, they are level 1 wearing level 60
gear." Root cause confirmed by tracing `PlayerbotFactory::Randomize`/`InitEquipment`: `SyncBotLevel`'s
own incremental `Randomize()` call deliberately never clears items (correct for an ordinary
owner-leveled-up sync — a bot's real earned gear should survive), but `InitEquipment(incremental=true)`
only ever upgrades a gear slot, never downgrades it — so once `RandomizeFirst` had already equipped
level-60 gear (the same race v0.4.2 fixes the level NUMBER for), no level-1-appropriate item ever looks
like an "upgrade," and the erroneous gear survives every future incremental sync indefinitely. Fixed:
`ActivateIdleRosterBots` now captures a bot's level before `ProcessBot()` runs, and when a level
correction fires for a bot that was under level 3 beforehand (the same gate `RandomizeFirst` itself
uses — so an ordinary level-drift correction elsewhere in this loop, which never went through
`RandomizeFirst`, keeps its real earned gear untouched exactly as before), forces a real
non-incremental gear re-init for the corrected level (`PlayerbotFactory::DestroyEquippedGear` +
`InitEquipment(false)`). Bag contents, skills, spells, quests, talents untouched — only what's equipped
on the body. New debug counter `gear-reasserted`, logged unconditionally when nonzero. No
`mod-playerbots`/core changes. `.guildprog version` → v0.4.3. Build-unconfirmed, scope-depth-checked
only, not yet live-tested.

**v0.4.2 — idle-roster sweep no longer fights the level sync.** Live-test finding (2026-08-31): "new
character > form guild > fill guild > all guildies become level 60," uniform across the whole roster.
Root cause confirmed by direct source tracing: the idle-roster sweep's own `RandomPlayerbotMgr::
ProcessBot()` call (v0.3.7, drives gearing/questing for roster bots) internally routes any bot under
level 3 -- i.e. any freshly-adopted roster member, right after this module's own level sync -- through
mod-playerbots' `RandomizeFirst`, which under this server's own live "optimal bot raid" `playerbots.
conf` tuning (`AiPlayerbot.DisableRandomLevels=1`, `RandombotStartingLevel=60`) unconditionally forces
level 60. Two independent level-authority sources sharing one public entry point, not a config mistake
to revert. Fixed entirely within this module: `ActivateIdleRosterBots` now re-asserts the owner-level
sync immediately after every `ProcessBot()` call, every sweep, for every online roster bot with an
online owner. New debug counter `level-reasserted`, logged unconditionally when nonzero. No
`mod-playerbots`/core changes. Build-unconfirmed, scope-depth-checked only, not yet live-tested.

**v0.4.1 — Marshal Ondrik Cyclops, the Progression Spine guidance NPC.** Implements
PROGRESSIONSPINEDESIGN.md build-order step 5: a new gossip NPC (`npc_guild_progression_ondrik.cpp`,
entries 990110 Alliance/990111 Horde) whose "How's my guild doing?" branch calls the exact same
`PrintProgressionStatus` function `.guildprog progression` (v0.4.0) already calls, so the two entry
points can never drift apart. Faction/model reuse the already-verified-real values from this project's
own Envoy NPCs — no new/guessed game data. Deliberately ships with **no spawn row** — a hub-city
placement has no authoritative coordinate source the way the starting-zone Envoys had
(`playercreateinfo`), so placement is a one-line `.npc add 990110`/`990111` in-game step instead of an
invented coordinate. Gossip branches for achievements/rewards/DK exchange are deliberately not stubbed
yet — their schemas don't exist. Build-unconfirmed, scope-depth-checked only, not yet live-tested.

**v0.4.0 — Progression Spine milestone catalog + live `.guildprog progression` status.** Implements
PROGRESSIONSPINEDESIGN.md build-order steps 1/2/4: a new `guild_progression_milestone` table (pure
data, seeded with the full bracket 60/70/80 spine exactly as designed there — LEVEL, RAID_CLEAR, and
advisory stages), plus a new `.guildprog progression` command that walks your guild's bracket spine
and reports each stage live — LEVEL against your actual level, RAID_CLEAR against the (previously
schema-only, now finally wired) `guild_progression_boss_kill` table via new
`GuildProgressionMgr::RecordBossKill`/`HasBossKillCredit`, and DUNGEON_COUNT/ELITE_KILL_COUNT stages
honestly reported "not yet tracked" rather than guessed. **Known gap:** `RecordBossKill` is built but
nothing calls it yet — that needs Raid Leader's own raid-clear completion hook, which isn't built
there either. Also: only `"mc"` is a confirmed-real Raid Leader route key today; every other seeded
raid key is proposed naming, not yet cross-verified. No instance-entry gating yet — that's a later
step, blocked on `worldserver.conf`'s `EnablePlayerSettings`. Build-unconfirmed, scope-depth-checked
only, not yet live-tested.

**v0.3.9 — idle roster bots now force-travel instead of waiting on mod-playerbots' own 2hr–2wk
randomize gate (live-test finding).** Root cause of "bots still idle... same one in graveyard, waited
1min, no movement" confirmed live: "our graveyard bot made soulstones and healthstones and drank up so
it was active" is exactly `Randomize()` firing (gear/consumable prep), and mod-playerbots' own
`ProcessBot` only reconsiders teleporting that bot again after a re-randomize cooldown that on this
server's live `playerbots.conf` is **2 HOURS to 2 WEEKS** (`AiPlayerbot.MinRandomBotRandomizeTime`/
`MaxRandomBotRandomizeTime`). A level-1 retest ruled out level cap as the cause — same no-movement
symptom on a completely fresh roster that leveled and geared fine. Fixed: new
`GuildProgression.AutoForceRosterTravel` (default on) independently calls `RandomTeleportForLevel` — a
public API with no cooldown of its own — every sweep, for any alive/out-of-combat/ungrouped roster bot
found non-idle, paced by its own `GuildProgression.RosterTravelIntervalMs` (default 300000ms) instead
of mod-playerbots' multi-hour/week gate. New debug counter: `forced-travel`. `.guildprog version` →
v0.3.9. Build-unconfirmed, not yet re-tested live.

**v0.3.8 — the idle-roster sweep's debug log now reports WHY a bot wasn't nudged, not just how
many.** Same session as v0.3.7. The deployment-config fix elsewhere on this page got
`GuildProgression.Debug` actually live, and a real `Server.log` trace confirmed the sweep IS running
correctly — 49 bots checked, 31 nudged on the very first pass, then mostly 0 (occasionally 1) nudged
per pass over a long stretch after that. But "bots still idle... confirmed by same one in graveyard"
kept being reported anyway, and the plain checked/nudged aggregate can't say whether that pattern is
healthy (bots busy doing what they were told) or genuinely stuck. `RandomPlayerbotMgr::ProcessBot`
returning `false` covers two very different cases: a bot that's dead and simply waiting out
mod-playerbots' own revive-timer countdown (confirmed from source — self-heals within a few minutes,
not a bug), versus a bot that's alive but stuck non-idle, whose travel target never goes idle again
(which WOULD be a real, unresolved bug this module has no visibility into, since `TravelTarget`
internals aren't public API surface used anywhere else here). Added: the debug log now splits into
`grouped-skipped`/`dead-pending-revive`/`alive-not-idle` counts, plus up to 5 sampled alive-not-idle
bot names — diagnostics only, no behavior change — so the next "confirmed idle" report can be checked
directly against the log instead of guessed at. `.guildprog version` → v0.3.8. Build-unconfirmed, not
yet re-tested live.

**v0.3.7 — idle roster bots now actually grind/quest/gear themselves (live-test finding).** v0.3.5's
login fix was confirmed working live 2026-08-30 (no more teleport/group/chat-flood, inviting a roster
member correctly brings it to the owner's group), but surfaced the next real gap: "bots seem to sit
idle... if our guild bots dont play, they will never gear." Root cause, confirmed from
`mod-playerbots` source: a bot logged in via `RandomPlayerbotMgr::AddPlayerBot(guid, 0)` is never
inserted into `RandomPlayerbotMgr`'s private `currentBots` set — the only thing that makes its
internal per-tick loop drive a bot's autonomous grind/quest/gear behavior — so our roster bots log in
fine but nothing ever tells them to do anything. No `NO_XP_GAIN` or similar leveling block is
involved; this is purely an activation gap. Fix: a new periodic sweep calls the *public*
`RandomPlayerbotMgr::ProcessBot(Player*)` overload (the exact same idle-detection → gear
(`Randomize`) → quest/grind travel (`RandomTeleportForLevel`) → death `Revive` logic, with no
`currentBots` dependency) once per online roster bot that isn't currently grouped with a real player
— skipped while grouped so inviting a bot into a raid doesn't get fought by this nudge randomly
teleporting it off to grind mid-raid. New config `GuildProgression.AutoActivateIdleRoster` (default
on). Build-unconfirmed, scope-depth-checked only, not yet live-tested.

**v0.3.5 — roster no longer logs in as the owner's personal followers (live-test finding).** v0.3.4's
periodic sweep worked -- the roster does come online now -- but login itself was wrong: `BringMemberOnline`
routed every login through the real `.playerbot add <name>` chat command, which is built for a human
manually assembling a small personal squad of controlled bots. That registered every adopted member
under the *owner's own* PlayerbotMgr, grouped it with the owner, and moved it to them. Reported live as
the whole roster teleporting to and following the real player ("stuck with 49 followers"), chat flooding
with repeated failed-add messages once the owner's personal `PlayerbotAIConfig.maxAddedBots` cap was hit
every sweep, and -- because each bot's Playerbots "master" was now the real player -- the whole raid
periodically snapping back to the real player's position instead of the spectate proxy/Main Tank even
after Raid Leader's three traversal hotfixes landed ("returning to player is a problem still"). Fix:
roster login now calls `RandomPlayerbotMgr::AddPlayerBot(guid, 0)` directly -- the same real, public
login entry point `.playerbot add` uses internally, but unmastered: no group invite, no teleport, no
chat spam, and no gear/level side effects. This also matches the project's own design intent
(`docs/DESIGN.md` section 19a): guild members should live ordinary autonomous Playerbots lives between
raids, recalled deliberately when needed, not permanently glued to the owner as personal followers.
Build-unconfirmed, scope-depth-checked only, not yet re-tested live.

**v0.3.4 — periodic auto-login safety-net sweep (live-test finding).** A real retest after v0.3.3 +
a rebuild found the roster still coming up offline sometimes ("no guildies again") even with
`AutoLoginWithOwner` on — root cause not pinned down (possibly a `PLAYERHOOK_ON_LOGIN` timing gap,
possibly something else; core source for the hook isn't available here to dig further). Rather than
keep chasing an unconfirmed cause for a hook that only gets one instant to succeed, this version adds
a standing sweep that only has to succeed once per interval: new `GuildProgressionMgr::OnWorldUpdate`,
wired to `WORLDHOOK_ON_UPDATE` (mirroring `mod-playerbot-raid-leader`'s existing `OnUpdate` pattern),
walks every currently online guild owner every `GuildProgression.AutoLoginSweepIntervalMs` (default
30s) and brings any offline roster member online the same real way `OnOwnerLogin`/`.guildprog online`
already do. New `GuildProgression.AutoLoginPeriodicSweep` config flag (default on; no effect if
`AutoLoginWithOwner` is off). Build-unconfirmed (no compiler available in this environment),
scope-depth-checked only, not yet live-tested — a real retest is still needed before this can be
considered to have actually fixed the "no guildies" reports.

**v0.3.3 — roster auto-logs in with its owner, no command needed.** `.guildprog online` (v0.3.2)
proved the catch-up login mechanism works, but still required the player to remember to run it —
in ordinary play a roster could stay offline across a whole session unless someone typed the
command. New `PlayerScript::OnPlayerLogin` hook (`OnOwnerLogin`): every time a guild owner logs in,
any of their bound roster members who aren't already online are brought online the same real way
`.guildprog online` uses, gated by new `GuildProgression.AutoLoginWithOwner` config flag (default
on). Deliberately silent when everyone's already online, since this fires on every single login.
Build-unconfirmed (no compiler available in this environment), scope-depth-checked only, not yet
live-tested.

**v0.3.2 — fixes from real in-game use of v0.3.1.** Adoption (`.guildprog fill`) itself has been
confirmed working since v0.3.1 (39 bots joined the real guild, screenshot-confirmed), but the
adopted characters were never actually logged into the world — v0.3.2 fixes that (see "Roster
adoption and level sync" below) and adds `.guildprog online` to catch up a roster adopted before
this fix existed. Also fixes `.guildprog role` reporting "no detailed usage" instead of doing
anything. Phase 1 (schema, in-memory manager, guild founding/binding, eight starting-zone Envoy
NPCs, all now placement-verified against real `playercreateinfo` spawn data) is confirmed working
on a real build. 40-player raid assembly, Raid Leader handoff, boss-kill credit, and gear
progression are **not implemented yet** — those are Phases 3–6 in `GUILDPROGRESSIONPRIORITY.md`.

Implemented:

- Standard AzerothCore module layout and config deployment (`conf/mod_playerbot_guild_progression.conf.dist`).
- Current AzerothCore auto-loader function (`Addmod_playerbot_guild_progressionScripts`).
- `data/sql/characters/updates/` schema for six persistent objects: managed guild, guild member, raid session, boss kill, gear rule, profile slot.
- `data/sql/world/updates/` schema + spawns for eight `npc_guild_progression_founder` NPCs, one per classic/TBC starting zone.
- `GuildProgressionMgr`: loads every managed guild and roster member into memory once at startup (`WorldScript::OnStartup`, after config load), keeps everything in memory afterward.
- `.guildprog version | status | create <bracket> [profileKey] [guildName] | fill [count] | online [count] | roster | role <memberName> <role> | reload` commands, and the equivalent "Found my Progression Guild" gossip option on the Envoy NPCs.
- **Roster adoption** (`.guildprog fill`): adopts real Playerbot characters from the `AiPlayerbot.AddClassAccountPoolSize` pool into the guild's resolved composition (a custom `guild_progression_profile_slot` profile, or a built-in default 39-member composition), joins them to the real in-game guild, and (v0.3.2) logs each newly adopted bot into the world through the same real path `.playerbot add <name>` uses.
- **`.guildprog online [count]`** (v0.3.2): logs in up to `count` (or all) of an already-bound roster's currently-offline members — the explicit catch-up command for a roster adopted before `GuildProgression.AutoLoginOnAdopt` existed.
- **Auto-login with owner** (v0.3.3): every guild owner login now runs the same catch-up logic `.guildprog online` does, automatically, via `OnOwnerLogin` (`PlayerScript::OnPlayerLogin`). No command needed for ordinary play. Configurable via `GuildProgression.AutoLoginWithOwner` (default on); only speaks up in chat when it actually logged someone in.
- **Periodic auto-login sweep** (v0.3.4): a standing safety net under the login hook above — every `GuildProgression.AutoLoginSweepIntervalMs` (default 30s), every currently online guild owner is re-checked and any offline roster member is brought online the same real way, in case the login-triggered hook ever misses its one instant to catch someone. Configurable via `GuildProgression.AutoLoginPeriodicSweep` (default on); silent unless it actually logged someone in.
- **Roster login is unmastered/autonomous, not the owner's personal squad** (v0.3.5): every roster login (`OnOwnerLogin`, the periodic sweep, and adopt-time auto-login) now calls `RandomPlayerbotMgr::AddPlayerBot(guid, 0)` directly instead of the real `.playerbot add` chat command — the character logs into the world as an ordinary autonomous bot, never grouped with or teleported to the owner, and never capped by the owner's personal `PlayerbotAIConfig.maxAddedBots`.
- **Idle roster bots grind/quest/gear themselves between raids** (v0.3.7): the same periodic sweep also calls the public `RandomPlayerbotMgr::ProcessBot(Player*)` once per online roster bot that isn't currently grouped with a real player, so a logged-in-but-unused guild bot actually levels and gears via mod-playerbots' own autonomous behavior instead of standing idle wherever it logged in. Skipped entirely while a bot is grouped, so inviting one into your raid doesn't get fought by this. Configurable via `GuildProgression.AutoActivateIdleRoster` (default on).
- **Role assignment** (`.guildprog role <memberName> <role>`) with exactly one MainTank enforced at the data layer.
- **Level sync**: bound-and-online roster members track the guild owner's level automatically (`PlayerScript::OnPlayerLevelChanged`/`OnPlayerLogin`), configurable via `GuildProgression.LevelSync`. Only takes effect once a member is actually online — see "Roster adoption and level sync" below for why that needed its own fix.
- Now has a real build dependency on `mod-playerbots` (`PLAYERBOT_FOUND` CMake guard, mirroring `mod-playerbot-raid-leader`) — Phase 1 didn't need this, Phase 2 does.

- **Marshal Ondrik Cyclops guidance NPC** (v0.4.1): a hub-city gossip NPC (990110 Alliance/990111
  Horde) whose "How's my guild doing?" option reports the exact same live progression status
  `.guildprog progression` does. No spawn row ships with this version — place with `.npc add
  990110`/`990111` once the migration applies.

Not implemented (see `TODO.md` and `docs/DESIGN.md`):

- 40-player raid assembly state machine, including the captured "Guild Ready" busy-bot recall/reservation layer (Phase 3).
- Raid Leader handoff / `MEMBER_FLAG_MAINTANK` (Phase 4).
- Boss-kill credit and milestone progression (Phase 5).
- Gear rule engine (Phase 6).
- 60 → 70 → 80 bracket advancement (Phase 7).

## Founding vs. binding a real guild

`.guildprog create <bracket> [profileKey]` and the Envoy NPC's "Found my Progression Guild" gossip option both call `GuildProgressionMgr::FoundOrBindGuild()`:

- If the caller already leads a real in-game guild, that guild is **bound** as-is — never renamed, never replaced.
- If the caller has no real guild at all, one is **founded on the spot** — no charter, no petition, no trip back to a guild trainer. This uses the exact `Guild::Create()` + `GuildMgr::AddGuild()` sequence `mod-playerbots` itself uses to found its own random bot guilds (see `PlayerbotGuildMgr::CreateGuild` in that module), so it's the same code path the server already trusts for this, not a reimplementation of AzerothCore's guild-creation flow. The founded guild is named `"<PlayerName>'s Guild"` (numbered `"<PlayerName>'s Guild 2"`, etc. on a name collision, up to 5 attempts).
- A caller who is in a guild but isn't its leader gets a clear error rather than a silent no-op — only the real guild's leader can found or bind a managed progression guild for it.

v0.1.0 only supported the bind path (the caller had to already lead a real guild). v0.2.0 added the auto-found path specifically so new characters standing at a starting-zone Envoy — who by definition don't have a guild yet — get a one-click "no fuss" setup instead of being sent away to buy a charter first.

## Roster adoption and level sync (v0.3.0)

`.guildprog fill` adopts real Playerbot characters from the **AddClass account pool** (`AiPlayerbot.AddClassAccountPoolSize` in `mod_playerbots.conf`, default 50 accounts) — deliberately not the ordinary random-bot pool. AddClass accounts are exempt from `RandomPlayerbotMgr`'s periodic online/offline churn and random re-leveling, so once this module adopts a character its identity, level, and roster role only ever change because *this module* changed them. If `.guildprog fill` reports it found no eligible accounts, raise `AiPlayerbot.AddClassAccountPoolSize` in `mod_playerbots.conf` and restart.

Adoption targets a composition: your guild's own `guild_progression_profile_slot` rows for its `profileKey`/bracket if you've defined any, otherwise a built-in default 39-member composition (1 MainTank + 2 Tank Warriors, 11 Healers, 17 Ranged DPS, 8 Melee DPS — see `CHANGELOG.md` v0.3.0 for the exact class breakdown). Run `.guildprog fill` again any time to top up a roster that's short — it only adopts what the composition still needs, never duplicates an existing slot.

Once adopted, `GuildProgression.LevelSync` (on by default) keeps every online bound member's level matching yours: level up, and they level up with you, on the spot, keeping their gear/talents/quest progress (nothing is reset). A member who was offline when you leveled catches up automatically the next time they log in.

**v0.3.2: adoption alone never brought anyone into the world.** This was the real cause behind
"roster shows adopted, but nobody's online and nobody levels" — `.guildprog fill` only ever did
the guild-membership/database side, and the AddClass account pool it adopts from is deliberately
exempt from `RandomPlayerbotMgr`'s own automatic login cycle (that exemption is exactly what
keeps an adopted roster's identity from churning), so nothing else was ever going to log those
characters in either. `AdoptMember` now brings a freshly adopted bot online immediately (through
the same real path `.playerbot add <name>` uses), controlled by `GuildProgression.AutoLoginOnAdopt`
(default on). **If your roster was adopted before this fix, run `.guildprog online` once** to log
in everyone already bound — level sync only ever applies to a bot that's actually in the world,
so this is also the fix for "I leveled up and relogged and they're still offline/level 1." Login
triggered this way is asynchronous, so give it a few seconds after `online`/`fill` before checking
`.guildprog roster` or levels.

**Known limitation, deliberately out of scope for this drop:** an adopted member who's online and doing ordinary Playerbots autonomous activity (questing, grinding, travelling) keeps doing that right up until you ask for a raid — this phase proves identity/membership/role/level stability, not "recall this roster on demand for tonight's raid." That's the planned `.guildready <raid>` reservation layer, captured in `docs/DESIGN.md` (section 19a, generalized to dungeons too in section 19b) and not built yet.

**Roster size:** already fully configurable with no code change — see `data/sql/characters/examples/roster_profile_50_example.sql` for a ready-to-run example that fills 49 bots instead of the built-in default's 39. The long-term plan (`docs/DESIGN.md` section 19b) is for an install-time setup step to write your guild name, Main Tank choice, and custom roster straight into `guild_progression_profile_slot` — this table is already that surface.

v0.3.1: the Envoy NPC's "Found my Progression Guild" option now calls `.guildprog fill` automatically right after founding or binding, so you don't need to type the command yourself the first time.

## The Guild Progression Envoy NPCs

Eight `npc_guild_progression_founder` creature_template rows (entries 990100–990107), one per classic/TBC starting zone: Northshire Valley (Human), Coldridge Valley (Dwarf/Gnome), Shadowglen (Night Elf), Valley of Trials (Orc/Troll), Camp Narache (Tauren), Deathknell (Undead), Sunstrider Isle (Blood Elf), Ammen Vale (Draenei). All eight share one C++ gossip script (`src/npc_guild_progression_founder.cpp`) and one behavior; only name flavor, faction, and model differ per zone, each reusing the faction/model of a real, already-present quest giver native to that zone (see the SQL file headers for exactly which NPC and why) rather than a guessed value.

Gossip flow: "Found my Progression Guild" (hidden once you already have one — replaced by "Show my Progression Guild status") and "What is Guild Progression?". The bracket used when founding through the NPC is always `GuildProgression.DefaultBracket` (60 by default) — starting-zone characters are never asked to pick a bracket, in keeping with the "no fuss" goal. `.guildprog create <bracket>` remains the way to found/bind at 70 or 80 explicitly (e.g. for testing a later bracket without leveling there first).

**Spawn coordinates are best-effort, not guaranteed pixel-perfect.** Each Envoy's position was taken from the real, verified spawn location of an existing quest giver in that same zone (pulled from this fork's own `data/sql/base/db_world/creature.sql`), offset a couple of yards so it doesn't overlap — so every Envoy is guaranteed to be on real, walkable ground in the correct zone on the correct map, but line-of-sight/terrain clipping next to its neighbor wasn't and couldn't be checked from outside the game. Eyeball each one after `dbimport` and nudge with `.npc move` if one looks awkward.

## Requirements

- AzerothCore WotLK 3.3.5a (this repack's fork)
- C++17 toolchain supported by your AzerothCore build
- No hard dependency on `mod-playerbots` in Phase 1 — that arrives when Phase 2 binds Playerbot characters into the roster

## Installation

1. Drop this directory into `modules/mod-playerbot-guild-progression` alongside your other modules.
2. Re-run CMake/build as usual — AzerothCore's module system auto-discovers `src/`, `conf/*.conf.dist`, and `data/sql/`.
3. Run `dbimport` (or restart the worldserver with SQL auto-apply enabled) to apply the schema in `data/sql/characters/updates/` **and** the Envoy NPC template/spawns in `data/sql/world/updates/` — this module now touches both databases, so make sure `include.sh` is picked up (it is, automatically, once the module directory is present) and that `dbimport` runs against both `characters` and `world`.
4. Copy `conf/mod_playerbot_guild_progression.conf.dist` to your config directory as `mod_playerbot_guild_progression.conf` if you want non-default values; the `.dist` ships with sane defaults so this step is optional.
5. In-game, visit any starting zone and look for the "Guild Progression Envoy" to confirm the NPCs spawned; see "Spawn coordinates are best-effort" above if one looks out of place.

## Commands

| Command | Access | Effect |
|---|---|---|
| `.guildprog version` | Player | Prints module version/build stamp. |
| `.guildprog status` | Player | Shows the caller's bound managed guild (if any) and roster size. |
| `.guildprog create <bracket> [profileKey] [guildName]` | Player | Founds or binds a managed progression guild at the given bracket (60/70/80) — see "Founding vs. binding a real guild" above. `guildName` (v0.2.1+) picks your own name for a newly founded guild instead of the auto-generated `"<PlayerName>'s Guild"`; it must be one word (no spaces — this command doesn't support quoted/multi-word arguments yet) and 24 characters or fewer, and fails with a clear error if it's already taken. Ignored when binding an existing real guild — that guild keeps its own name. |
| `.guildprog fill [count]` | Player | (v0.3.0+) Adopts up to `count` eligible Playerbot characters into your guild's roster (omit `count` to fill everything the composition still needs), joining each to the real in-game guild and (v0.3.2) logging each newly adopted bot into the world. Reports how many were adopted and, honestly, what's still short and why — never silently under-fills or invents placeholder members. |
| `.guildprog online [count]` | Player | (v0.3.2) Logs in up to `count` (or all) of your already-bound roster's currently-offline members. Use this once to catch up a roster adopted before v0.3.2, or any time login otherwise didn't stick (e.g. `GuildProgression.AutoLoginOnAdopt` was off). |
| `.guildprog roster` | Player | (v0.3.0+) Lists your guild's bound roster: name, class, role, active/bench/veteran state. |
| `.guildprog role <memberName> <role>` | Player | (v0.3.0+) Reassigns a bound member's role (`MainTank`/`Tank`/`Healer`/`RangedDamage`/`MeleeDamage`). Reassigning MainTank automatically demotes whoever held it before — there is never more than one. Run with no arguments (or just a name) to print usage instead of erroring. |
| `.guildprog group` | Player | Queues a role-balanced five-player party from the active managed roster. |
| `.guildprog raid <contentKey>` | Player | Queues an exact 40-player raid for the explicit canonical content key (`mc`, `bwl`, or `zg`). |
| `.guildprog groupstatus` | Player | Shows whether the selected members have actually joined and whether the prepared group is ready. |
| `.guildprog reload` | GM | Reloads config and reloads all guilds/members from the database. |

The Envoy NPCs' gossip menu is the same "found or bind" action at whatever bracket `GuildProgression.DefaultBracket` is set to, with no bracket prompt.

## Why this architecture

`GUILDPROGRESSIONDESIGN.md` splits the system into a persistent record layer (this module), a per-raid orchestration layer (`mod-playerbot-raid-leader`), and combat execution (Playerbots). Keeping the record layer free of raid-flow and combat logic means it can be trusted as the single source of truth for "does this guild exist, who is on the roster, what have they earned" — the thing every later phase (raid assembly, boss credit, gear, bracket advancement) reads from and writes to.

## License

See `LICENSE`.
