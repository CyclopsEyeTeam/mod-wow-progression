# Guild Progression design

## Responsibility stack

```text
mod-playerbot-guild-progression
        |
        | who is in the guild, what role, what has been earned (this layer)
        v
mod-playerbot-raid-leader
        |
        | what the raid does next
        v
mod-playerbots
        |
        | how a bot fights
        v
human player
```

Guild Progression is the persistence layer beneath the two execution layers. It never issues a
movement, a pull, or a combat command. Everything it owns is a row in a table and the in-memory
mirror of that row. If a later phase wants to know "does this guild exist", "who is the Main
Tank", or "has this milestone been credited", it asks this module — not the database directly,
and not another module's private state.

## Phase 1 scope

Per `GUILDPROGRESSIONPRIORITY.md`, Phase 1's only job is to prove:

```text
create managed guild -> restart server -> same guild still exists, unchanged
```

That rules out anything that touches raid assembly, Playerbot characters, or combat — those are
Phases 2 through 7. Phase 1 exists so every later phase has somewhere reliable to write to.

## Load-once-then-memory

`GuildProgressionMgr::Load()` runs exactly once, from `WorldScript::OnStartup`, after
`OnAfterConfigLoad` has already populated `_config`. Every other read in this module (status
prints, future roster/raid-assembly queries) works off the in-memory maps built there — no
per-command database round trip. Writes (currently only `CreateGuild`) update both the database
row and the in-memory maps in the same call, so the two never drift apart within a running
server. The Phase 1 acceptance test is exactly this: kill and restart the worldserver, and the
guild a player bound before the restart is there again afterward, byte-for-byte, because `Load()`
reconstructs it from the same rows `CreateGuild()` wrote.

## Founding vs. binding: why this isn't a reimplementation of guild creation

v0.1.0's rule was "bind, don't create": AzerothCore's charter/petition/tabard guild-creation flow
already exists, so the module only ever bound an *existing* real guild the caller led, to avoid
building a second, worse copy of that flow.

v0.2.0 revisits that for one reason: the Envoy NPCs live in starting zones, where by definition
almost every visitor has no guild yet. A "bind only" rule there means every new player's first
interaction with Guild Progression is a dead end ("you must already lead a real guild") — the
opposite of "no fuss." The fix isn't to reimplement guild creation; it's to reuse code that
already does it safely. `mod-playerbots` calls exactly two functions to found a guild for a bot
with no charter involved at all: `Guild* guild = new Guild(); guild->Create(player, name);
sGuildMgr->AddGuild(guild);` (see `PlayerbotGuildMgr::CreateGuild` in that module — verified
against its real source before this module called the same sequence). `Guild::Create` is a public
AzerothCore API specifically meant to be called this way; the charter/petition UI is one caller of
it, not the only legitimate one. So `FoundOrBindGuild()` calls the identical sequence when the
player has no guild, and falls back to the original bind-only behavior when they do. Nothing about
"what is a guild" gained a second implementation — this module still only ever asks `GuildMgr`/
`Guild` to do it, the same as before.

A player who already leads a real guild is completely unaffected by this change: that branch is
byte-for-byte the same bind logic v0.1.0 shipped.

## Schema shape

Six tables, no foreign-key constraints (matching this repack's other custom modules — see
`mod-playerbot-raid-leader` and `mod-optimal-bot-raid`, neither of which uses FKs either):

- `guild_progression_guild` — one row per managed guild. `ownerGuid` and `guildId` are both
  `UNIQUE`: one managed guild per owning character, one managed guild per real in-game guild.
- `guild_progression_member` — roster rows, keyed by `managedGuildId` + `characterGuid`
  (`characterGuid` is `UNIQUE`, so a bot can only be bound to one managed guild's roster at a
  time). Empty until Phase 2 actually binds Playerbot characters.
- `guild_progression_raid_session` — one row per raid attempt/instance, for Phase 3 onward.
- `guild_progression_boss_kill` — kill credit rows, for Phase 5. `raidSessionId` links back to
  the session it happened in.
- `guild_progression_gear_rule` — data-driven item rules for Phase 6, scoped by
  bracket/stage/role and optionally class.
- `guild_progression_profile_slot` — raid composition templates (how many of each role/class a
  given `profileKey` wants), read by future raid-assembly logic in Phase 3.

Phase 1 only writes to `guild_progression_guild`. The other five tables exist now so their shape
is locked in and later phases don't need a schema migration to start using them — but nothing
currently reads or writes them.

## Roles and brackets are closed sets, not free text

`GuildProgressionRole` and the 60/70/80 bracket check
(`IsValidGuildProgressionBracket`) are enums/whitelists, not arbitrary strings or integers,
specifically because `GUILDPROGRESSIONPRIORITY.md` calls out that under-level or malformed
content should **fail**, not be silently substituted or coerced. `GuildProgressionMgr::Load()`
follows the same rule when it encounters a row it can't parse: an unrecognized role string logs
an error and falls back to a safe default rather than crashing the load or silently dropping the
row.

## The Envoy NPCs: verified, not guessed, world data

`npc_guild_progression_founder` needed three things a from-memory guess would have been risky
for: the real `creature_template` column list (this fork's schema has been refactored since older
AzerothCore tutorials — model data now lives in a separate `creature_template_model` table, not
`modelid1-4` columns on `creature_template` itself), a faction/model per starting zone that's
actually safe and present, and a spawn position that's actually on walkable ground in the right
zone on the right map. All three were pulled from this fork's own
`data/sql/base/db_world/*.sql` dump rather than assumed:

- The column list was copied from that file's real `CREATE TABLE creature_template` statement.
- Each zone's faction and `CreatureDisplayID` were taken from a real, already-live quest giver
  native to that exact zone (Marshal Dughan for Northshire, Kaltunk for Valley of Trials, and so
  on — the SQL file header lists all eight with their source entry numbers), rather than a
  remembered "generic friendly faction" ID that might not mean what it's assumed to mean in this
  fork.
- Each spawn position is that same real quest giver's real spawn coordinates, offset a couple of
  yards, rather than a coordinate reconstructed from memory of the zone's general layout.

This is the same discipline the Raid Leader compile fix used: prefer the user's real on-disk data
over a plausible-sounding value from training data whenever the real data is reachable. It is
still not a substitute for actually looking at the NPCs in-game — no line-of-sight or fine terrain
check was possible from outside the game — so `TODO.md` explicitly carries a "did these actually
spawn and look right" verification item rather than assuming the SQL alone proves it.

## v0.3.1: NPC "Found" now fills the roster too

`.guildprog fill` existed as a separate step for one turn only. The Envoy NPC's "Found my
Progression Guild" gossip option calls `FoundOrBindGuild()` then immediately calls `FillRoster()`
in the same handler and whispers the result — whether that call just founded a brand-new guild or
bound one the player already led. Both branches of `FoundOrBindGuild()` funnel through this one
call site, so "join through an existing guild" and "found fresh" now get filled identically; there
was previously no reason a player binding an existing guild through the NPC should see an empty
roster while a player founding fresh got one filled by a separate command.

## Roster size: already configurable today, no code change needed

Asked whether the roster should be "opened up to 50" — it already can be, with zero code changes.
`FillRoster()`/`ResolveTargetComposition()` have no hard cap on total member count; they fill to
whatever `guild_progression_profile_slot` specifies for the guild's `profileKey`/bracket, and only
fall back to the built-in 39-member default when that profile has no rows at all. Raising the
target to 49 bots (50 with the player) is purely a data change — insert your own
`guild_progression_profile_slot` rows (see
`data/sql/characters/examples/roster_profile_50_example.sql` for a ready-to-run example: the same
default composition plus 10 bench slots). This is deliberately how it should stay: the real,
durable answer to "custom rosters, custom names, a chosen Main Tank" is profile data, not a bigger
hard-coded constant — see section 19b below for how an install-time setup step (and, eventually, an
in-game addon) should write to exactly this table rather than this module growing more config flags
for things that are really per-guild data.

## Section 19b. Cyclops Group Content Architecture (captured 2026-08-29, not built)

A second captured design, building directly on section 19a's "Guild Ready" idea and generalizing
it: the user's own architecture document
(`WOWPROGRESSIONGROUPCONTENTARCHITECTURE.docx`, saved in full to the claude.ai project as
`WOWPROGRESSIONGROUPCONTENTARCHITECTURE.md`) extends the reservation/recall concept to dungeons as
well as raids, and describes the intended long-term player interface: a Cyclops in-game addon that
replaces typed commands entirely. Recorded here so Phase 2/3 work doesn't accidentally paint this
module into a corner the addon can't later sit on top of.

Key points that affect how this module should evolve:

- **Raid Leader becomes the general "group content director"**, not raid-only: `RAID MODE`
  (authored route nodes, what this module already hands off to) and `DUNGEON MODE` / "Advanced Auto
  Dungeon" (5-player groups drawn from the same persistent roster, more autonomous traversal) share
  one lifecycle: `ASSEMBLE -> READY -> ENTER -> TRAVERSE -> PULL -> COMBAT -> RECOVER -> REGROUP ->
  CONTINUE -> COMPLETE`. Guild Progression's job doesn't change shape between the two — it still
  only ever answers "who is going and are they ready," for a 4-bot dungeon party exactly the same
  way as a 39-bot raid.
- **Proposed shared handoff contract** between Guild Progression and Raid Leader: a small
  `ContentRequest` (contentId, contentType DUNGEON|RAID, requiredSize) in, a `PreparedGroup`
  (leader, members, mainTank, tanks, healers, damage, stagingState, readyState) out, and a
  `RunResult` (COMPLETE|FAILED|ABORTED, bossesDefeated, completionData) back. This is the
  concrete shape section 19's "loosely coupled, small contract" principle should probably take —
  worth designing Phase 3/4's actual handoff struct against this rather than inventing a
  differently-shaped one later.
- **Setup-time roster configuration, not hard-coded composition**: the user explicitly wants guild
  name, Main Tank, and custom named rosters to be entered once during install/setup (a launcher
  step), not baked into this module's C++. This module's job is to make that easy to *write to* —
  `guild_progression_profile_slot` (and, later, named-slot Phase B identities per
  `GUILDPROGRESSIONDESIGN.md` section 8) already is that surface; a launcher step should write rows
  there, not call new bespoke commands. Nothing here needs to change to support that — it's a
  reason to keep resisting the urge to add more hard-coded defaults.
- **Commands stay a debug interface, not the final UI.** `.guildready`, `.guildprog fill/roster/
  role`, `.raidleader on/go` etc. all remain exactly as useful as they are today for development,
  recovery, and diagnostics — the addon is planned to issue the same underlying actions, not replace
  them. Nothing here should be designed as "only reachable by typing a command" if it can reasonably
  be reachable through whatever mechanism the addon will eventually use to talk to the server (an
  open question — the doc explicitly leaves "supported communication mechanism" unspecified).
- **Dependency safety**: pin AzerothCore/Playerbots/any dungeon dependency to known-good commits per
  repack release; prefer adapters over editing dependency internals (this module already follows
  that — see "why adoption sources from the AddClass pool" below, which reads real Playerbots
  source rather than patching it); if a dungeon dependency breaks, Raid Mode and Guild Progression
  should keep working.
- **Suggested build order** (from the doc, consistent with this project's existing phase ordering):
  stabilize Guild Progression roster adoption + roles (this session) -> reliable guild-ready
  recall/assembly (section 19a) -> define the minimal handoff contract -> keep current Raid Leader
  raid flow working through it -> addon buttons for Guild Ready/Start Raid -> prototype Dungeon Mode
  on the existing dungeon automation as a backend -> expose dungeon runs through the same addon ->
  only then decide whether Advanced Auto Dungeon needs to become native Raid Leader code.

## Phase 2: why adoption sources from the AddClass pool, not the random pool

The obvious-looking approach — adopt any currently-active random bot — was rejected. Random-pool
bots are managed by `RandomPlayerbotMgr`'s own churn: `ProcessBot()` can log one out on a timer
(`SetEventValue(bot, "logout", 1, ...)`), and `ScheduleRandomize`/`IncreaseLevel` can re-roll its
level and gear, all independent of anything this module does. Binding a `guild_progression_member`
row to one of those characters would make their *database identity* stable but not their
*behavior* — exactly the "not silently replaced by random bots" failure mode
`GUILDPROGRESSIONPRIORITY.md` explicitly calls out Phase 2 as needing to avoid.

`mod-playerbots` already has a pool built for exactly this kind of player-directed, non-churning
use: accounts assigned `account_type = 2` ("AddClass", sized by
`AiPlayerbot.AddClassAccountPoolSize`), normally the source for the `.playerbot addclass` command.
`RandomPlayerbotMgr::AssignAccountTypes()`'s own comment confirms type 1/2 assignments are
"permanent, unless MaxRandomBots/AddClassAccountPoolSize are set to 0" — this module reads that as
license to treat those accounts' characters as safe, stable adoption candidates, verified by
reading that function's real source rather than assumed from the account-type number alone.

Adoption itself calls `Guild::AddMember(ObjectGuid)` directly rather than requiring the candidate
to be online. Reading `Guild::AddMember`'s real implementation confirmed it already handles the
offline case: if `ObjectAccessor::FindConnectedPlayer(guid)` comes back null, it loads the row it
needs straight from `characters` via a prepared statement (`CHAR_SEL_CHAR_DATA_FOR_GUILD`) instead
of requiring a live `Player*`. That one fact is what let Phase 2 skip building an asynchronous
bot-login queue (`GUILDPROGRESSIONDESIGN.md` section 17) just to prove "members join the real
in-game guild" — a queue is still coming, but for raid assembly (Phase 3/4), not for this.

## Phase 2: level sync mechanism

`PlayerbotFactory(bot, level).Randomize(true)` is the exact call `RandomPlayerbotMgr::IncreaseLevel`
uses internally for its own bots, read from that function's real body before reuse here.
`incremental=true` is what makes it safe to call repeatedly on a member who already has gear and
progress: it calls `bot->GiveLevel(level)` + `bot->InitStatsForLevel(true)` but skips
`ClearSkills()`/`ClearSpells()`/`ResetQuests()` and the destructive item-clearing path a full
(`incremental=false`) randomize would otherwise take. Two `PlayerScript` hooks drive it:
`OnPlayerLevelChanged` (fires on the guild owner, syncs every online bound member immediately) and
`OnPlayerLogin` (fires on the bot, catches up anyone who was offline when the owner leveled). A
bot that's offline at both moments simply picks up the owner's current level next time it logs in
— never lost, never silently left behind, just deferred.

## Section 19a. Guild Ready / Raid Assembly Reservation Layer (captured 2026-08-29, not built)

Captured design idea (from the user, refined with outside discussion) for Phase 3/4, recorded here
so it isn't lost before that phase starts. It answers a real gap: a raid assembler that only grabs
bots currently "idle" in Playerbots isn't good enough once a persistent roster exists — a canonical
roster member who happens to be mid-quest, travelling, or otherwise engaged in ordinary Playerbots
autonomous life must be *recalled* for a raid, not silently swapped out for an arbitrary idle
stranger the way a generic bot-raid assembler would.

**Ownership state machine** (layered on top of, not replacing, normal Playerbots AI):

```text
NORMAL -> GUILD_RESERVED -> RAID_ASSEMBLING -> RAID_READY -> IN_RAID -> RECOVERING -> NORMAL
```

Playerbots' own AI owns a member while `NORMAL`. A raid call moves it to `GUILD_RESERVED` and
Guild Progression becomes the higher-level coordinator — this only tells the bot's normal
autonomous activity to stand down, it never replaces Playerbots combat AI.

**`.guildready <raid>` flow** (e.g. `.guildready mc`): identify the guild -> determine the
canonical roster for that raid -> reserve those characters -> log in anyone offline -> safely end
busy members' current activity (see below) -> recover the dead -> pull members out of incompatible
groups -> assemble player + roster -> convert to raid -> apply persistent roles -> set the
authoritative Main Tank -> stage at the raid's authored staging point -> verify readiness (reusing
`GUILDPROGRESSIONDESIGN.md` section 18's readiness-reporting design) -> report READY, at which
point `.raidleader go` becomes the next step. `.guildraid <raid>` is the eventual single-command
version of the whole chain.

**Busy-member handling** — never violently interrupt: idle -> reserve and assemble immediately;
grinding/travelling/other autonomous activity -> cancel and begin assembly; in combat -> let it
resolve or disengage safely first, never touch group/map/player state mid-combat; dead ->
recover/resurrect first; on a flight path -> wait for a safe transition point or fall back to a
controlled teleport; in a dungeon/battleground/other group -> exit and clean up safely first. The
principle: busy progression bots are recalled, not silently excluded and replaced.

**Raid travel mode** (new config, not added yet): `GuildProgression.RaidAssembly.TravelMode` —
`0 = TELEPORT` (move the assembled roster to an authored staging point; the reliable first
implementation), `1 = HYBRID` (nearby bots travel naturally, distant ones fall back to a staged
teleport with a timeout; the preferred eventual mode), `2 = NATURAL` (every bot independently
pathfinds; explicitly experimental — 39 bots independently pathfinding across Azeroth before every
raid is too fragile to be the first implementation). Each raid needs an authored staging location
(e.g. Molten Core -> Blackrock Mountain/MC entrance); staging belongs to Guild Progression, and
traversal ownership transfers to Raid Leader once the raid enters the instance, matching the
existing section 19 handoff contract.

**Suggested build order** (after Phase 2 roster reliability is proven, per the priority doc's own
"don't build the next layer before the current one is solid" rule): 1. Reservation
(`.guildready` selects/marks the roster regardless of idle status) -> 2. Assembly (login/recover/
group) -> 3. Roles (apply persistent roles + Main Tank) -> 4. Reliable staging (teleport-only,
no natural travel yet) -> 5. Raid Leader handoff (`.raidleader go` becomes available) -> 6.
Single-command raid (`.guildraid <raid>`) -> 7. Immersive travel (Hybrid/Natural, only once 1-6 are
proven).

This doesn't change Phase 1/2 scope. It's exactly why Phase 2 stayed scoped to identity/membership/
role/level: a recall/reservation layer only has something meaningful to reserve once the roster it
recalls is reliable, which is what this phase proves.

## What later phases will need to change here

- Phase 2 will add real `PLAYERBOT_FOUND`-gated code once it starts calling into Playerbots
  headers to resolve bot characters (see `TODO.md`) — Phase 1 deliberately has zero Playerbots
  dependency.
- Phase 3's raid-assembly state machine will likely live in a new source file rather than
  `GuildProgressionMgr`, to keep the persistence layer from absorbing orchestration logic — the
  same separation this document opens with.
- Phase 4 is the first point this module needs to know about `mod-playerbot-raid-leader` at all,
  and even then only to hand off a staged roster, not to drive it.
