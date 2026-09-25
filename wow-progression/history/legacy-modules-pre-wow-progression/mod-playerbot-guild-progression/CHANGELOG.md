# Changelog

## v0.6.5 — Cyclops Tool

- Added permanent universal profession tool `Cyclops Tool` (item 990204), issued to every new
  character, replaceable through the Cyclops Eye, and available for testing with `.additem 990204`.
- Profession-only carried-tool checks now require Cyclops Tool; recipes, reagents, skill ranks,
  gathering targets, quest items, keys, and unrelated spell focuses remain unchanged.
- Profession station requirements such as forge, anvil, and cooking fire are removed without
  globally disabling `SpellFocus`.
- Playerbots recognises Cyclops Tool for mining and skinning and receives one tool instead of a
  mining pick, hammer, spanner, enchanting rod, and skinning knife.
- Added a reproducible 3.3.5a client DBC patch builder so the crafting UI and server requirements
  remain identical. Fishing poles remain equipped fishing gear.

## v0.6.4 — Content-safe raid formation

- Marshal Ondrik and the Cyclops Eye now offer explicit Molten Core, Blackwing Lair, and Zul'Gurub
  40-player raid choices instead of silently preparing Molten Core for every raid.
- The Cyclops Raid Leader addon no longer holds a hidden `mc` selection while its dropdown says
  "Select a raid..."; formation remains unavailable until the player explicitly selects content.
- `.guildprog raid` likewise requires an explicit content key instead of defaulting to Molten Core.
- Selecting content changes the formation-button label, making the prepared destination visible
  before the command is sent.

## v0.6.3 — Molten Core legendary drops and completed-raid dismissal

- Eye of Sulfuras and both Bindings of the Windseeker now have an exact 50% creature-loot chance
  from Ragnaros, Baron Geddon, and Garr respectively.
- Dismissing a completed managed raid now preserves its completed preparation state and progression
  credit while queueing roster removal; ordinary early/manual dismissal remains an aborted run.

## v0.6.2 — Guaranteed shield-tank loadouts

- Prepared level-60 Warrior and Paladin Main Tanks/Tanks now require a real one-hand weapon and
  shield as well as a tank spec and live tank strategy.
- Existing valid one-hand weapons are preserved, including Raider's Thunderfury. Replaced weapons
  and offhands are moved into bags; a full inventory fails preparation safely instead of deleting
  earned equipment.
- Pre-raid tanks receive Mirah's Song and Draconian Deflector; raid-geared tanks receive Quel'Serrar
  and Drillborer Disk. Druids and Death Knights retain their class-appropriate Playerbots loadouts.

## v0.6.1 — Safe company dismissal

- Added `.guildprog dismiss` and a matching Cyclops Eye / Marshal Ondrik gossip action.
- Dismissal releases only Playerbots belonging to the owner's managed roster. Real players and
  unrelated bots in a mixed group are left untouched.
- Pending formation invitations and removals share Playerbots' ordered world-thread queue. A
  30-second reconciliation window also catches offline members whose login completes after an
  immediate dismissal of a still-assembling party or raid.
- Dismissing an active prepared raid marks its durable raid session aborted; the preparation remains
  visible as dismissed until a new party or raid formation replaces it.

## v0.6.0 — Repeat raid gearing, company feats, and bracket-relative difficulty

- Full Molten Core, Zul'Gurub, and Blackwing Lair clears are now recorded once per raid instance
  lockout. Raid Leader completion and direct final-boss kill observation share the same idempotent
  record, so neither missed callbacks nor double credit can corrupt totals.
- Each of the first three Molten Core clears guarantees the actual guild-owning player a different
  class-appropriate Tier 1 piece. Inventory-full and offline delivery falls back to persistent mail.
- The third Molten Core clear promotes the level-60 roster to gear stage 2. Each bot is independently
  refitted from its own class/spec epic pool rather than receiving a copied universal suit; offline
  members catch up on login.
- Five Molten Core clears plus one Zul'Gurub and one Blackwing Lair clear award the persistent roster
  Main Tank `Raider's Thunderfury` (entry 990203), a distinct item with Thunderfury's authentic model,
  stats, and proc. A durable reward claim prevents duplicate awards across restarts.
- `.guildprog progression` reports both the 3-clear raid-gearing target and the three-part
  Thunderfury feat.
- The original legendary journeys remain raid-based but their lottery grind is reduced: Thunderfury
  bindings, Elementium Ore, Eye of Sulfuras, Sulfuron Ingots, Warglaives, Val'anyr fragments, and
  Shadowfrost Shards receive higher minimum drop chances; Thunderfury needs three Elementium Bars and
  Shadowmourne needs twenty-five shards.
- Added separate level-60, level-70, and level-80 raid health/damage multipliers. They default to 1.0
  so stock encounters remain unchanged until a measured live difficulty pass chooses bracket values.
  Player-owned creatures are never scaled.

## v0.5.4 — Cyclops Eye becomes the guild front door

- Removed all eight static Guild Progression Envoy spawns from the world. Their templates remain
  for compatibility, but no Envoys are placed in starting zones anymore.
- Moved the Envoy's existing no-fuss guild founding/binding and automatic roster-fill flow into
  Marshal Ondrik's gossip. Using the Cyclops Eye summons Ondrik and opens this menu immediately.
- The first quest, "The Eye Opens," now awards a standard Guild Tabard and explains that the guild
  should be founded or bound through the Eye.

## v0.5.3 — Cyclops war offerings

- Marshal Ondrik offers five repeatable level-60 preparation quests for Dragonslayer, Zandalar,
  Songflower, Warchief, and the combined three-buff Dire Maul tribute.
- Each offering consumes a small stack of vanilla trade goods plus 2–3 gold. The quests are
  preparation sinks, not progression gates, and may be repeated after buffs are lost to death.
- Completing an offering applies its authentic world-buff aura to every living, online member of
  the purchaser's current party or raid. An ungrouped player receives it alone.
- Rallying Cry is applied as an aura rather than cast through its original city-wide broadcast
  script, keeping the reward scoped to the paying company even when Ondrik is summoned elsewhere.

## v0.5.2 — Pre-Raid Muster and portable professions

- The bracket-60 dungeon warm-up now records distinct managed-guild clears from the final bosses
  of Blackrock Depths, Blackrock Spire, Dire Maul, Scholomance, and Stratholme.
- Three distinct clears apply gear stage 1: online level-60 roster members receive a role-aware
  rare-quality pre-raid loadout immediately; offline members are caught up on login.
- `.guildprog progression` reports the live distinct-clear tally, and the level-60 Cyclops quest
  explains that the quest is advisory while the shared milestone owns the reward.
- New characters learn all fourteen primary/secondary professions on first login.
- Trade goods stack to 100. Profession tool and workstation checks are removed at startup while
  recipes, reagents, and skill-rank requirements remain unchanged.
- Added `GuildProgression.AllProfessionsOnFirstLogin` and `GuildProgression.PortableProfessions`.
- Docker worldserver build passed with Clang 18.1.3. Deployment requires a worldserver recreate.

## v0.4.12 — Ondrik forms a group relative to your role

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren/bracket/quote
balance check on both changed source files. No new config keys, so no config-drift check applies. Not
yet pushed to the device or live-tested (no compiler on the device bridge, and no in-game confirmation
from the user yet).**

**User request (2026-09-02), same message as the tabard feature above:** "we still need the form group
function for the guild. The key is it forming a group relative to role, so example if we are damge it
need tank healer other damage, if we tank it needs healer and damgage and so forth."

**What shipped:** a new "Form a group for me" gossip option on Marshal Ondrik, shown to any guilded
character (not leadership-gated -- unlike the tabard option, any member drawing from their own guild's
roster is the whole point, matching the user's own "if we are damge..." framing). Clicking it reads the
player's own current role and fills the rest of a 5-person party from the guild's roster.

**Composition rule, exactly matching the user's own examples:**

- Player is Tank -> +1 Healer, +3 Damage.
- Player is Healer -> +1 Tank, +3 Damage.
- Player is Damage (or unspecced/no talents) -> +1 Tank, +1 Healer, +2 Damage.

**How it works, real mechanics only:**

- `AiFactory::GetPlayerRoles(Player*)` (real, public, `mod-playerbots`' `Bot/Factory/AiFactory.h`) reads
  the clicking player's OWN live talent-spec tab -- works identically on a real character, nothing
  bot-specific about it, confirmed from its own header (`Player*` in, `BotRoles` out, no bot-only
  precondition).
- Candidates are drawn only from `GuildProgressionMgr::GetMembers()`'s `GuildProgressionRosterState::
  Active` roster members -- Bench/Veteran deliberately excluded, a disclosed scope limit, not a silent
  omission. `MainTank`+`Tank` share the tank bucket, `RangedDamage`+`MeleeDamage` share the damage
  bucket (the user's own phrasing, "other damage", doesn't distinguish melee/ranged).
- An eligible candidate already offline is logged in mastered directly to the clicking player via the
  real, public `RandomPlayerbotMgr::AddPlayerBot(guid, accountId)` -- confirmed from
  `PlayerbotMgr::OnBotLoginInternal` that a freshly-mastered bot's own login automatically queues its
  group invite, no extra step needed here.
- An eligible candidate already online, already mastered to the clicking player, and not yet grouped is
  queued for a real invite via `GroupInviteOperation` on `PlayerbotWorldThreadProcessor::
  QueueOperation` -- both confirmed real, public, and safe to call off the world thread from this
  project's own `mod-playerbots` source this session (`Script/WorldThr/PlayerbotWorldThreadProcessor.h`,
  `PlayerbotOperations.h`).

**One thing disclosed, not silently assumed:** a candidate who is online but mastered to someone else,
or already in a different group, is skipped rather than force-logged-out and reclaimed -- same-tick
logout/relog timing couldn't be verified without a live test, so this ships as an honest engineering
boundary rather than a guessed workaround. If a role bucket can't be fully filled from eligible
candidates, nothing partial is invited for that bucket -- Ondrik whispers a "Need: X <role>. Eligible:
0." report per short bucket instead (same report format `PROGRESSIONSPINEDESIGN.md` section 18 already
established for other guild-progression shortfalls).

**Files touched:** `src/GuildProgressionMgr.h` (new `FormGroupForOwner` declaration), `src/
GuildProgressionMgr.cpp` (implementation + three new includes: `AiFactory.h`, `PlayerbotOperations.h`,
`PlayerbotWorldThreadProcessor.h`), `src/npc_guild_progression_ondrik.cpp` (new `GPO_ACTION_FORM_GROUP`
gossip option + handler), `src/cs_playerbot_guild_progression.cpp` (`.guildprog version` text), this
file.

## v0.4.11 — Ondrik designs guild tabards

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren/quote balance
check on the one changed source file. No new config keys, so no config-drift check applies. Pushed
this pass along with v0.4.10 below -- not yet live-tested (no compiler on the device bridge, and no
in-game confirmation from the user yet).**

**User request (2026-09-02), same message as the role-based-group request below:** "if we can can we
get the guild form npc to be able to create guild tabard that would be great also so its not hidden
away in the city but apart of our guild progression npc."

**What shipped:** a new "Design our guild tabard" gossip option on Marshal Ondrik, shown to any
guilded character. Clicking it opens the real client tabard-design window (the same one a dedicated
city tabard vendor would open) directly from Ondrik, with no separate NPC or trip into town needed.

**How it works, real mechanics only:**

- `UNIT_NPC_FLAG_TABARDDESIGNER` OR'd onto Ondrik's `creature_template.npcflag` (both faction
  entries, 990110/990111), idempotently, same pattern as v0.4.10's quest-giver flag.
- The gossip click calls `WorldSession::SendTabardVendorActivate(guid)` directly -- the same real,
  public function `NPCHandler.cpp`'s own `HandleTabardVendorActivateOpcode` calls, just invoked one
  step earlier from a gossip action instead of waiting for the client's own follow-up packet.
  Confirmed from source that this is a genuinely separate opcode from the gossip menu packet (unlike
  quests, which DO share the gossip packet and needed the explicit `PrepareQuestMenu` wiring in
  v0.4.10) -- so Ondrik's custom `OnGossipHello` returning `true` does not block this at all, and no
  equivalent extra wiring was needed here.
- The actual tabard save is untouched, existing core code: the client sends the finished design back
  via `CMSG_SAVE_GUILD_EMBLEM`, which the core already routes to `Guild::HandleSetEmblem` (10 gold
  cost, guild-master-only, both enforced there already). Ondrik's script never touches the save path
  at all -- it only ever opens the window.
- Guild-master gate, checked a second time (friendlier than a raw client error): `Player::GetGuild()`
  + `Guild::GetMember()`/`Member::GetRankId()` against `GR_GUILDMASTER` -- all real, public functions
  -- before calling `SendTabardVendorActivate`. A non-leader gets a whisper pointing them at their
  guild master instead of a window they couldn't save from anyway.

**One thing disclosed, not silently assumed:** `UNIT_NPC_FLAG_TABARDDESIGNER`'s exact numeric value
(524288 / 0x80000) was initially sourced from a comment in this repo's own `GossipDef.h` (line 46, next
to an unrelated gossip-option enum) -- cross-checked directly against the real `UnitDefines.h` enum
declaration once the device bridge reconnected this session (`UNIT_NPC_FLAG_TABARDDESIGNER =
0x00080000`, `src/server/game/Entities/Unit/UnitDefines.h` line 341) and confirmed exact; see the
migration SQL's own header for the confirmed result.

**Files touched:** `src/npc_guild_progression_ondrik.cpp` (new `GPO_ACTION_TABARD` gossip option +
handler), `data/sql/world/updates/2026_09_02_01_guild_progression_ondrik_tabard.sql` (new),
`src/cs_playerbot_guild_progression.cpp` (`.guildprog version` text), this file.

**Companion feature from the same user message:** role-relative auto group forming -- now built, see
the new v0.4.12 entry above. It was deferred earlier in this same pass pending three headers
(`PlayerbotWorldThreadProcessor.h`, `Group.h`, `WorldSession.h`) that weren't staged yet; all three were
found and read this session (see v0.4.12) and the feature shipped in the same pass as this tabard work.

## v0.4.10 — Marshal Ondrik's level-milestone quest ladder (level 5-60)

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren/quote balance
check, a header pointer-type audit, and an independent Python parity check confirming all 24 new
`quest_template` rows have exactly the 104 values the real column list requires (column order itself
extracted directly from `ObjectMgr.cpp::LoadQuests()`'s own SELECT string, not guessed). No new config
keys, so no config-drift check applies. Pushed this pass along with v0.4.11 above -- not yet
live-tested in-game (no compiler on the device bridge to build it, and no in-game confirmation from
the user yet).**

**User request (2026-09-02), right after confirming v0.4.9 works and asking to keep working while
away from the computer:** "Sweet yea crack on pal. Also start filling out the cyclops npc with
quests. Quests like get level 5 get bags, level 10 mount etc fill it out with revelant content and
rewards up to level 60."

**What shipped:** Marshal Ondrik Cyclops now offers 12 level-gated milestone quests per faction (24
`quest_template` rows total, IDs 990300-990311 Alliance / 990320-990331 Horde), one every 5 levels
from 5 to 60. Each is a real, zero-objective quest (no required kills/items) so it can be accepted and
immediately turned back in during a single Cyclops Eye summon window -- same reasoning as the item
itself. Rewards, all real verified `item_template` entries:

- L5 "A Place to Put It All" -- Small Brown Pouch + Green Woolen Bag (2s)
- L10 "Room to Grow" -- Netherweave Bag, 16 slots (1g)
- L15 "Building the War Chest" -- 2g
- L20 "Ready to Ride" -- a 60%-speed mount, faction-appropriate (Brown Horse Bridle Alliance /
  Horn of the Brown Wolf Horde) (1g)
- L25 "Steady Progress" -- 3g
- L30 "A Bigger Pack" -- Onyxia Hide Backpack, 18 slots (4g)
- L35 "Halfway There" -- 5g
- L40 "Full Speed Ahead" -- a 100%-speed epic mount (White Stallion Bridle Alliance / Horn of the
  Red Wolf Horde) (3g)
- L45 "Seasoned Adventurer" -- 8g
- L50 "Deep Pockets" -- Mooncloth Bag, 16 slots (6g)
- L55 "Almost There" -- 12g
- L60 "Marshal Ondrik's Salute" -- Frostweave Bag, 20 slots (20g)

**Two disclosed engineering decisions, not silent deviations from the request:**

1. The user's own example was "level 10 mount." A basic mount's summon spell in real WotLK 3.3.5a
   data carries its own level gate independent of anything a quest's fields can set -- confirmed
   directly from this server's own `item_template` rows (Brown Horse Bridle etc.: RequiredLevel 20,
   Apprentice Riding rank 75; White Stallion Bridle etc.: RequiredLevel 40, Journeyman Riding rank
   150). Handing out a mount-teaching item at level 10 would let a character learn the spell early but
   not actually summon the mount until they separately reached the real gate anyway -- so the reward
   would sit inert rather than working the moment it's received. Moving the milestone to the mount's
   real functional level was judged better than shipping a reward that doesn't work yet; flagged here
   rather than silently departing from the user's own example.
2. Making Ondrik a real quest-giver needed two changes beyond just SQL rows, both confirmed necessary
   from this project's own core source rather than assumed: `UNIT_NPC_FLAG_QUESTGIVER` OR'd into his
   existing `creature_template.npcflag` (idempotent, his existing gossip-only behavior untouched), and
   an explicit `player->PrepareQuestMenu(...)` call added to `ShowGuildProgressionOndrikGossip` (the
   shared gossip function v0.4.9 introduced) before it builds its own gossip options. Necessary because
   this script's `OnGossipHello` returning `true` skips the AzerothCore default that would otherwise
   populate the quest menu automatically (confirmed from `NPCHandler.cpp`'s `HandleGossipHelloOpcode`)
   -- without this call, the new quests would never have appeared on him regardless of the SQL being
   correct.

**Verification, done rather than left open:** the chosen quest-ID range (990300-990311 Alliance,
990320-990331 Horde, continuing this project's own 990100s-creatures/990200s-items custom-content
numbering) was diffed directly against a live `quest_template` dump once the device bridge reconnected
this session -- zero collisions found; the highest real quest ID in the base dataset is 26034, so this
custom range is clear by a wide margin. See the migration SQL's own header for the confirmed result.

**Files touched:** `src/npc_guild_progression_ondrik.cpp` (`UNIT_NPC_FLAG_QUESTGIVER` handling +
`PrepareQuestMenu` wiring), `data/sql/world/updates/2026_09_02_00_guild_progression_ondrik_quests.sql`
(new), `src/cs_playerbot_guild_progression.cpp` (version text), this file. No new config keys.

## v0.4.9 — Cyclops Eye opens Ondrik's gossip menu immediately

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren/quote balance
check and a header pointer-type audit. No new config keys or SQL, so no drift check needed. Not yet
live-tested.**

**User request (2026-09-01), same-session follow-up after confirming v0.4.8 works live:** "sweet, work
on the cyclops eye item... also can cyclops eye open interface or menu instead, its call i like it but
the description is kinda off ha, be better if we click it get the options the npc has and our planned
quests, if not possible this is fine."

**What shipped:** using the Cyclops Eye now opens Marshal Ondrik Cyclops's own gossip menu the instant
he's summoned, instead of requiring the player to walk up and click him separately. The menu itself is
completely unchanged -- same "How's my guild doing?" / "Who are you?" options from
`npc_guild_progression_ondrik.cpp` -- just triggered one step earlier.

**The one real engineering constraint, disclosed rather than worked around silently:** the request as
asked ("cyclops eye open interface or menu instead") -- a gossip window the ITEM holds on its own, with
no NPC involved at all -- isn't possible. Confirmed from this project's own core source
(`NPCHandler.cpp`): `HandleGossipHelloOpcode` resolves its guid exclusively via
`Player::GetNPCIfCanInteractWith`, a live in-range **Creature** lookup, and the only implementation on
record of `HandleGossipSelectOptionOpcode` in this codebase (present but commented out, meaning nothing
else in this tree provides an alternate implementation) does the identical lookup for the reply leg. An
Item's own guid can never survive that round trip end-to-end -- there is no code path where the server
opens or continues a gossip session keyed to an item rather than a Creature/GameObject.

What ships instead is the closest real equivalent: since `item_guild_progression_cyclops_eye.cpp`'s
`OnUse` already summons a real, in-world Ondrik before returning, his gossip menu can be opened right
then against his real post-summon guid -- exactly the same `SendGossipMenuFor`/`AddGossipItemFor` calls
his own `OnGossipHello` already uses when clicked manually (proven live pre-v0.4.9). Pulled into one
shared free function, `ShowGuildProgressionOndrikGossip` (now defined in
`npc_guild_progression_ondrik.cpp`, called from both `OnGossipHello` and the item's `OnUse`), so the two
entry points can't drift apart -- the same "one backend, multiple entry points" discipline this module
already uses for `PrintProgressionStatus`.

The "description is kinda off" complaint is the same disclosed v0.4.8 tooltip-mismatch cost (the item's
"Use:" line is spell 49844's own real flavor text, not fixable without client-side DBC tooling this
sandbox doesn't have) -- unchanged by this pass, not re-solved here.

Quest-related planned content ("our planned quests") is out of scope for this pass -- branches 2/3/4 of
Ondrik's gossip menu (achievements/rewards/DK exchange, PROGRESSIONSPINEDESIGN.md section 7) still
don't exist yet, same build-order gap `npc_guild_progression_ondrik.cpp`'s own header comment already
flags; this pass only changes how branch 1 is reached, not what's on the menu.

**Files touched:** `npc_guild_progression_ondrik.cpp` (extracted `ShowGuildProgressionOndrikGossip`),
`item_guild_progression_cyclops_eye.cpp` (calls it after summon), `cs_playerbot_guild_progression.cpp`
(version text). No SQL, no config, no CMakeLists changes.

## v0.4.8 — the "Cyclops Eye" item (PROGRESSIONSPINEDESIGN.md section 0g)

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren/quote balance
check, a config-key drift check (both new keys added to conf.dist), and a header pointer-type audit.
Not yet live-tested.**

**User request (2026-09-01), while looking for a real landmark to hand-place Marshal Ondrik Cyclops
at instead:** "can you put the npc in a ingame item? like we use item and npc spawn there for 2min,
all new character get one. Cyclops Eye", then immediately "if not just put all function in it, so
much better actually, can we put quests in it also? save this spine npc, could all be in the Cyclops
Eye", and "fits ur creativity with the cyclops npc sayin he seen alot, the cyclops eye seen alot."

**What shipped:** a new item, "Cyclops Eye" (entry 990200), granted to every new character
automatically via `playercreateinfo_item` (a native AzerothCore mechanism -- a wildcard `race=0`/
`class=0` row applies to every race/class combination, confirmed from `ObjectMgr::LoadPlayerInfo`
source; no C++ hook needed, same table the game already uses for real class starting gear). Using it
summons Marshal Ondrik Cyclops -- the existing NPC and gossip menu from `npc_guild_progression_ondrik.cpp`,
completely unchanged -- at the player's own position, facing them, for 2 minutes by default
(`GuildProgression.CyclopsEyeSummonDurationMs`), not consumed, with a 1-minute default reuse cooldown
(`GuildProgression.CyclopsEyeReuseCooldownMs`) purely to stop spam-summoning, not a balance concern.
This replaces section 7's original "one Ondrik per hub city + one per raid entrance" placement plan
outright (superseded by section 0g, 2026-09-01): no physical spawn point at all, no landmark
coordinates to source, works inside instances/raids too (a player can check status mid-raid instead
of running back to a hub).

**The one real engineering constraint, disclosed rather than worked around silently:** AzerothCore
requires an item's `spellid_1` to reference a real, DBC-loaded spell before the client will even show
a "Use" button or the server will accept the cast request (confirmed from this project's own core
source, `SpellHandler.cpp`'s `WorldSession::HandleUseItemOpcode`) -- inventing a brand-new spell id
isn't possible without a client-side DBC/MPQ patch, and no tooling for that exists in this sandbox
(confirmed via AzerothCore's own GitHub discussion #19840 on adding custom spells). So this item
reuses spell 49844 purely as a "carrier": the real, live-database-confirmed `spellid_1` of item entry
37863 ("Direbrew's Remote", a real WotLK Brewfest item -- confirmed two ways, via Wowhead for its
sibling spell 49468, and directly from this server's own `data/sql/base/db_world/item_template.sql`
for the actual `spellid_1` that real item uses). The new item's own `OnUse` script
(`item_guild_progression_cyclops_eye.cpp`) unconditionally intercepts and returns true, which skips
`Player::CastItemUseSpell` entirely (confirmed from the same core source) -- so spell 49844's own
real effect never actually fires; the item's behavior is 100% custom C++. The one disclosed cosmetic
cost: the item's native tooltip "Use:" line still shows spell 49844's own real flavor text, not
anything about Ondrik, since fixing that needs the DBC edit this sandbox can't make -- the item's
separate `description` field carries the real "seen every guild's climb..." line instead. Icon/class/
subclass (a genuinely eye-shaped icon, not invented) are similarly copied from a real item, entry
34823 ("Beautiful Glass Eye").

**Reuse cooldown mechanics:** the normal item-cooldown path lives inside `CastItemUseSpell`, which
this item's `OnUse` skips -- so the cooldown is applied by hand via the same public
`Player::AddSpellCooldown`/`HasSpellItemCooldown` API the core itself uses (confirmed exact semantics
from `Player.cpp`: the duration argument is added to "now" internally, not an absolute timestamp).
One real, disclosed edge case: AzerothCore's per-player cooldown map is keyed by spell id only (one
entry per spell id, storing which item triggered it) -- `HasSpellItemCooldown` correctly checks the
stored item id before reporting "on cooldown" (so this item's own gate is never falsely tripped by an
unrelated item on the same spell id), but a player who happens to ALSO own the real Direbrew's Remote
(vanishingly unlikely on this server -- seasonal holiday item) would have whichever of the two they
used last overwrite the other's cooldown timer in that shared map slot. Minor, disclosed, not a
crash or duplication exploit either direction.

**New config:** `GuildProgression.CyclopsEyeSummonDurationMs` (default 120000), `GuildProgression.
CyclopsEyeReuseCooldownMs` (default 60000, clamped up to 5000). Both added to `conf.dist`; config-key
drift check re-run clean for these two (pre-existing drift for v0.4.7's `AutoGrantAutonomy`/
`AutoSyncTalents`, never added to `conf.dist` at the time, noted separately -- not touched by this
pass, flagged for its own fix).

**New files:** `src/item_guild_progression_cyclops_eye.cpp` (the `ItemScript`), `data/sql/world/
updates/2026_09_01_00_guild_progression_cyclops_eye_item.sql` (the `item_template` row + the
`playercreateinfo_item` grant row). Registered in `mod_playerbot_guild_progression_loader.cpp`.

## v0.4.7 — autonomous wander strategies + talent syncer (the "always idle" fix)

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren balance check
only. Not yet live-tested.**

**User-requested, TOP PRIORITY (2026-08-31):** "still idle though, not playing or moving" (explicitly
confirmed persistent at every level tested, ruling out "just needs more time") and, separately, "does
not show them having any talents applied."

**Idle-bot root cause, confirmed from `mod-playerbots` source** (`Bot/Factory/AiFactory.cpp`,
`AiFactory::AddDefaultNonCombatStrategies`, ~lines 591-631): the strategies that actually make a bot
wander/grind/quest on its own -- `"grind"`, plus whichever of `"new rpg"`/`"rpg"`/`"move random"` the
server prefers -- are added to a bot's non-combat strategy engine ONLY when
`RandomPlayerbotMgr::IsRandomBot(player)` is true at the moment `ResetStrategies()` runs (every login).
`IsRandomBot()` checks membership in `RandomPlayerbotMgr`'s PRIVATE `currentBots` set -- and a roster
bot logged in through the public `AddPlayerBot(guid, 0)` entry point (this module's own
`BringMemberOnline`, v0.3.5) is never inserted into it. So the entire autonomous-wander strategy block
is silently skipped at strategy-build time, for the bot's whole online life -- not a cooldown, not a
timing gap. This module's own `ProcessBot`/`RandomTeleportForLevel` calls could reroll gear or
reposition a bot, but nothing in its own strategy engine ever decided to walk anywhere or fight
anything unprompted, because the deciding strategy was never added. Matches the live report exactly:
combat/utility strategies (felhunter, self-soulstone, food, buff -- added unconditionally to every bot
regardless of `IsRandomBot`) DID fire ("made soulstones and healthstones and drank up"), while
wandering/questing never did.

**Fix, entirely within this module, no `mod-playerbots`/core changes:**

- `GrantAutonomousStrategies(Player*)`: adds `"+grind"` plus the server-config-appropriate wander
  strategy (`"+new rpg"` if `AiPlayerbot.EnableNewRpgStrategy`, else `"+rpg"` if
  `AiPlayerbot.AutoDoQuests`, else `"+move random"` -- mirrors `AiFactory`'s own branch exactly) via
  the same public `PlayerbotAI::ChangeStrategy` API this project already relies on elsewhere (Raid
  Leader's follow-suppression). Idempotent (`Engine::addStrategy` removes-then-re-adds by name), so
  calling it every idle-roster sweep pass on an already-granted bot is a safe no-op -- required because
  `ResetStrategies()` wipes anything granted here on every login/relog.
- `RevokeAutonomousStrategies(Player*)`: the inverse, called every pass a roster bot is found alive and
  grouped, so a previously-autonomous bot goes back to being an obedient follower/combat participant
  the instant it's invited into a raid, instead of independently wandering off against the group
  leader's (or Raid Leader's) own control.
- New `GuildProgression.AutoGrantAutonomy` (default on).

**Talent root cause, confirmed from source** (`PlayerbotFactory::Randomize`): the incremental
`Randomize(true)` call `SyncBotLevel` already uses only (re)initializes talents when `!incremental ||
!equipAndSpecPersistence || bot->GetLevel() < equipAndSpecPersistenceLevel`. This server's live
`playerbots.conf` has `AiPlayerbot.EquipAndSpecPersistence=1` and `EquipAndSpecPersistenceLevel=1`
(both defaults) -- so `bot->GetLevel() < 1` is never true, meaning the incremental sync path NEVER
touches talents, at any level, by design (the whole point of `EquipAndSpecPersistence` is protecting a
bot's deliberately-set spec from being clobbered on an ordinary level-up sync). Correct for a bot that
already has a real build -- but a genuinely fresh AddClass-pool character that's never had a talent
tree touched just stays at zero spent points forever.

**Fix, same "dedicated syncer, not another narrow patch" philosophy as v0.4.6's gear fix:**
`SyncMemberTalents(Player*)` only ever acts when `bot->GetFreeTalentPoints() > 0`, calling
`PlayerbotFactory::InitTalentsTree(false, true, false)` -- `reset=false` never clears existing talents,
so a bot that already has a real, deliberately-built spec (free points already at 0) is left completely
untouched; this can never clobber real progress. Wired into every future `SyncBotLevel` call AND a
standalone idle-sweep catch-up, so an already-synced, already-talentless bot from before this fix also
gets covered, not just future level-ups. New `GuildProgression.AutoSyncTalents` (default on).

## v0.4.6 — dedicated item-to-level gear syncer

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren balance check
only. Not yet live-tested.**

**User-requested (2026-08-31):** "we need a dedicated item to level syncer that auto updates guild
members, gprogression new char > level 60 > bots level 60 but no gear again, and yes always idle they
never play regardless of level, think about how we will implement this." The idle-bot half of this
report is tracked separately (not yet resolved, see TODO.md); this entry covers the gear-sync half.

**New finding:** on a genuinely fresh character (not a recycled AddClass-pool character -- the
scenario v0.4.4 fixed), an adopted member reached level 60 with no gear at all, through the same
`PlayerbotFactory::Randomize(true)` incremental path v0.4.2/v0.4.3 already narrowly patched for the
`RandomizeFirst` race. Extensive source review did not pin down a single confirmed root cause for this
specific new case -- the incremental gear pass has more than one gate (`old_score` comparison, empty
vs occupied slot, item-quality resolution) and any of them could plausibly leave a slot unfilled across
a large level jump without a live rebuild + log capture to isolate which one actually fired.

**Fix, per the user's explicit request to design a dedicated mechanism instead of chasing another
narrow condition:** `SyncBotLevel` still applies the level itself via the same non-destructive
`Randomize(true)` (talents/spells/quest progress survive it, unchanged from before), but now
unconditionally calls a new `SyncMemberGear` on every single level correction, not just the narrow
`RandomizeFirst` window v0.4.3 originally scoped to.

- `SyncMemberGear(Player* bot)`: `PlayerbotFactory::DestroyEquippedGear(bot)` (clears every equipped
  slot) followed by `PlayerbotFactory(bot, bot->GetLevel()).InitEquipment(false)` (fills every eligible
  slot fresh from the bot's CURRENT level's real item pool, not gated by "never downgrade" or an
  old-item comparison the way an incremental pass is).
- Deterministic and idempotent: no matter which path put a mismatch there, or whether the bot's gear
  was already correct, the bot always ends up correctly equipped for its own current level when this
  returns.
- Scope: only equipped item slots. Bags, skills, spells, quest progress, talents, pet, and reputation
  are untouched.
- Does not touch `mod-playerbots` or Raid Leader source -- `PlayerbotFactory` is the same public API
  this module already called for the level-sync itself.

## v0.4.5 — a dead, raid-grouped roster bot can now actually revive

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren balance check
only. Not yet live-tested.**

**Live-test finding (2026-08-31), from a Raid Leader Molten Core run:** "wiped on imps, no recover."
Asked separately whether mod-playerbots bots can do a real "death run" (release spirit, run back to
corpse) -- investigated from source rather than guessed.

**Root cause confirmed from `mod-playerbots` source (read-only, no `mod-playerbots` changes made):**
there was no revival path AT ALL for a bot that dies while grouped into a raid.

- `FollowAction::CanDeadFollow` only lets a dead bot follow a target that is ALSO dead/a ghost -- a
  spectating Raid Leader session doesn't die, so a wiped raid's bots have no living-or-dead master to
  chase toward a graveyard.
- The real release-spirit (`CMSG_REPOP_REQUEST`) / reclaim-corpse (`CMSG_RECLAIM_CORPSE`) actions only
  fire by mirroring the human MASTER's own client packets -- nothing triggers them on a bot's own
  initiative.
- The one actual self-revive mechanism a roster bot has is `RandomPlayerbotMgr::ProcessBot`'s own
  randomized revive timer (the same "self-heals within a few minutes" behavior this module's idle
  sweep already relies on for an ordinary ungrouped dead bot) -- but that only ever runs because THIS
  module's `ActivateIdleRosterBots` sweep calls `ProcessBot` on the bot, and the sweep was skipping
  EVERY grouped bot outright, dead or alive, specifically to avoid fighting Raid Leader's control of a
  living, fighting bot. That protective skip had the side effect of leaving a bot that died mid-raid
  with nothing driving it back to life at all, until it was manually removed from the group.

**Fix, narrowly scoped to the exact gap:** the sweep now only skips a grouped bot while it is ALIVE --
that is the case that could actually interfere with Raid Leader's own movement/targeting of an active
bot. A bot that is grouped AND dead now falls through to the same `ProcessBot` call every other roster
bot already gets. Its death branch is a pure state check/timer (mark dead, arm a randomized revive
window, call `Revive()` once it expires) -- it never touches movement, targeting, or combat -- and the
sweep's separate force-travel branch further down stays gated on the bot being alive, so a dead
raid-grouped bot can never get teleported away from its raid by this change. New debug counter:
`dead-grouped-revive`, logged unconditionally (like `level-reasserted`/`gear-reasserted`) whenever
nonzero, alongside the existing counters in the debug summary line.

**Known limitation, explicitly not addressed by this fix:** this restores each dead bot's own
INDIVIDUAL randomized revive timer -- it is not a synchronized full-raid-wipe recovery system. If
several bots died at once, they'll each come back on their own random schedule (the same few-minutes
window used elsewhere in this project), not all together. Whether Raid Leader's own traversal/flow
logic needs a raid-wide "wait for everyone, then resume together" mechanism on top of this is a
separate, Raid Leader-side design question -- Raid Leader's own v0.4.5 already documented pack-to-pack
recovery pacing as explicitly not a full wipe-recovery system, and that gap still stands.

**No changes to `mod-playerbots` or `mod-playerbot-raid-leader` or AzerothCore core.**

## v0.4.4 — fresh guilds now adopt the LEAST-leveled pool bots first

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren balance check
only. Not yet live-tested.**

**Live-test finding (2026-08-31), on the v0.4.3 rebuild:** a level 1 character made a brand new
character, founded a guild, and filled the roster. The adopted members came in correctly at level 1
(the sync itself, and v0.4.3's gear fix, both held) -- but they "learnt everything," achievements
popped off immediately, and a level 1 warlock had a Felhunter pet, which is a real level-30+ warlock
ability a level 1 character has no business owning.

**Root cause confirmed from source, this module's own query, not `mod-playerbots`:** `FillRoster`'s
candidate SQL selected eligible AddClass-pool characters with `ORDER BY level DESC` -- deliberately
grabbing the MOST-leveled available character for each open slot first. On a server whose AddClass pool
is shared and reused across every guild ever created (this session alone has founded roughly a dozen
test guilds), that pool contains plenty of characters that were previously leveled up to 60 (by
mod-playerbots' own ambient random-bot leveling, or by an earlier guild's own level sync) before ever
being touched by this module. Adopting one of those into a level 1 owner's fresh guild forces
`SyncBotLevel` to correct the bot's level **downward** -- and just like v0.4.3 found for gear,
`PlayerbotFactory`'s incremental `Randomize()` path is built to let a bot's progress survive an
ordinary sync, which for spells (`InitClassSpells`), pet selection (`InitPet`), and reputation is
implemented as "only ever add, never remove." A bot that already knew Felhunter from a previous life at
level 60 keeps knowing it forever; achievements are a permanent Blizzard-side record with no supported
revoke path at all. The level number was correctable (v0.4.2/v0.4.3 proved that); spells, pet choice,
and achievements are not safely correctable the same way -- there is no "unlearn" API in use anywhere
in this codebase, and reaching into `character_achievement` directly would be data-layer surgery well
outside this module's scope.

**Fix, at the source of the problem rather than trying to undo it after the fact:** `ORDER BY level
DESC` changed to `ORDER BY level ASC`. Adoption now prefers the LEAST-developed eligible character for
each slot. Since `SyncBotLevel` will still need to bring every adopted member to the owner's current
level either way, biasing candidate selection toward "already at or below where they need to be" means
that sync is structurally much more likely to only ever need to go **up** -- the well-tested,
already-confirmed-working direction ("level sync works tho, im 60 they are 60") -- instead of down, the
direction that leaves stale spells/pets/achievements behind. This is a one-line change to this module's
own adoption query; nothing about `mod-playerbots`' leveling/randomize logic changes.

**Known limitation, not fixed by this change:** does not retroactively clean up a member already
adopted onto an existing guild before this fix -- that roster's affected members keep whatever they
picked up in a prior life. There is still no disband/reclaim command to return an over-leveled member to
the pool or swap it for a fresh one (tracked as a known gap in project-status.md, same root gap noted
for the AddClass-pool-exhaustion finding earlier this session). The practical workaround for continued
testing is founding a new test guild after this fix lands, which will draw from the low end of the pool
going forward.

**No changes to `mod-playerbots` or AzerothCore core.**

## v0.4.3 — level-sync correction now also fixes gear, not just the level number

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/paren balance check
only. Not yet live-tested.**

**Live-test finding (2026-08-31), on the v0.4.2 rebuild:** "bots still same, they are level 1 wearing
level 60 gear." The user's level-1 test guild synced correctly to level 1 (v0.4.2's own fix confirmed
working -- a separate live test at level 60 also confirmed the sync tracks the owner's level correctly
both ways), but roster members were visibly still equipped with level-60-appropriate gear.

**Root cause confirmed from `mod-playerbots` source** (`PlayerbotFactory.cpp`, read-only, no
`mod-playerbots` changes made):

- `SyncBotLevel` (added in v0.4.2) calls `PlayerbotFactory::Randomize(incremental=true)` specifically
  because that path does NOT clear items (`ClearAllItems()` is gated on `!incremental`) -- by design,
  so a bot's real earned gear survives an ordinary owner-leveled-up sync instead of getting reset every
  tick.
- `Randomize(true)` still calls `InitEquipment(incremental=true, ...)`, but that pass only ever
  *upgrades* a slot if the candidate item scores better than what's already equipped -- it never
  downgrades.
- The v0.4.2 race this module already corrects (`ActivateIdleRosterBots` re-asserting level right after
  `ProcessBot()`'s own `RandomizeFirst` call) means a freshly-adopted low-level bot can get a **full,
  non-incremental** gear-up to level 60 from `RandomizeFirst` moments before this module's own
  incremental level correction runs. Once that level-60 item is equipped, no level-1-appropriate item
  will ever look like an "upgrade" over it to the incremental pass -- so the erroneous gear survives
  every future sync indefinitely. The level number gets fixed every sweep; the gear never does, on its
  own.

**Fix, scoped narrowly to the exact race, not every sync:** the sweep now also captures the bot's level
*before* calling `ProcessBot()` this tick (not just before the level-correction call, which was already
too late -- `ProcessBot` has already run by then). When a level correction fires (`levelReasserted`)
**and** that pre-`ProcessBot` level was under 3 -- the same threshold `RandomizeFirst` itself gates on,
so an ordinary small level-drift correction elsewhere in the loop never triggers this and keeps its real
earned gear untouched exactly as before -- the sweep also forces a real gear correction:
`PlayerbotFactory::DestroyEquippedGear(bot)` (public, the same helper mod-playerbots' own full-Randomize
path uses) clears whatever is currently equipped, then a fresh `PlayerbotFactory` constructed for the
now-corrected level calls `InitEquipment(incremental=false)`, which is not gated by "never downgrade."
Bag contents, skills, spells, quests, and talents are untouched -- this only ever replaces what's
equipped on the body, and only immediately after a level correction the loop already determined was
necessary. New debug counter: `gear-reasserted`, logged alongside `level-reasserted` in both the
unconditional correction-notice log and the debug summary line.

**No changes to `mod-playerbots` or AzerothCore core.**

## v0.4.2 — idle-roster sweep no longer fights the level sync

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet live-tested.**

**Live-test finding (2026-08-31):** "new character > form guild > fill guild > all guildies become
level 60." Uniform across the whole roster, every time -- pointing at a systemic override, not a
per-bot flake.

**Root cause confirmed by direct source tracing** across this module, `mod-playerbots`, and the live
`playerbots.conf` (this module's own `ActivateIdleRosterBots` sweep, `RandomPlayerbotMgr.cpp`, and
`PlayerbotFactory.cpp` were all read; `mod-playerbots` itself was not modified, per the standing
core/mod-playerbots read-only rule):

- The idle-roster sweep (v0.3.7) calls the public `RandomPlayerbotMgr::ProcessBot(Player*)` to drive
  gearing/questing for roster bots that mod-playerbots' own ambient loop doesn't see.
- `ProcessBot` internally calls `Randomize(bot)`, which routes **any bot under level 3** to
  `RandomizeFirst(bot)` -- and a freshly-adopted roster member is exactly that, right after this
  module's own owner-level sync brings them in at a low level.
- `RandomizeFirst`, under this server's own live `playerbots.conf` tuning (`AiPlayerbot.
  DisableRandomLevels = 1`, `AiPlayerbot.RandombotStartingLevel = 60`, `AiPlayerbot.RandomBotMinLevel
  = 60`, `AiPlayerbot.RandomBotMaxLevel = 60` -- changed from the default 80, set for this server's
  own "optimal bot raid" ambient-bot tuning), unconditionally forces the bot to level 60.
- That happens on the very next sweep tick after adoption, every time, for every guild -- silently
  undoing this module's own level sync.

This is a genuine architecture conflict, not a `playerbots.conf` misconfiguration to revert: two
independent level-authority sources (this module's owner-level sync, and mod-playerbots' own ambient
random-bot leveling for the separate ambient population) share one public entry point (`ProcessBot`).
Reverting the "optimal bot raid" tuning would fix Guild Progression's symptom but break the ambient
population's own intended behavior, so the fix belongs in this module, not in `playerbots.conf` or
`mod-playerbots` itself.

**Fix:** `ActivateIdleRosterBots` now re-asserts `SyncBotLevel(bot, owner->GetLevel())` immediately
after every `ProcessBot()` call in the sweep, for every online roster bot with a currently-online
owner -- this module now deliberately wins the race every tick instead of losing it once per adopted
bot. `owner` is resolved once per guild per sweep pass (not per member) to avoid a redundant lookup.
New debug counter: `level-reasserted`. Logged **unconditionally** (not gated on `GuildProgression.
Debug`, unlike the rest of the summary line) whenever it's nonzero, the same way the periodic login
sweep's own "brought N roster member(s) online" line is -- this is worth surfacing in a normal log
even without debug on, since it means the ambient random-bot system just overrode a roster bot's
level and this module corrected it back. `.guildprog version` bumped to v0.4.2.

No changes to `mod-playerbots` or AzerothCore core -- entirely within this module's own sweep,
consistent with the standing read-only rule for both.

## v0.4.1 (progression spine) — Marshal Ondrik Cyclops, the guidance NPC

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet live-tested.**

Implements PROGRESSIONSPINEDESIGN.md's build order step 5, deliberately scoped narrow per that doc's
own wording: "reuse the Envoy NPC pattern, gossip branch 1 wired to the same status read step 4 already
built." Same session as v0.4.0, entirely new/uncontested files -- no edits to any file the parallel
ChatGPT-assisted Raid Leader track touches.

Added `src/npc_guild_progression_ondrik.cpp`: a `CreatureScript` gossip NPC ("Marshal Ondrik Cyclops")
mirroring `npc_guild_progression_founder.cpp`'s existing pattern exactly. Gossip branch 1 ("How's my
guild doing?") calls `GuildProgressionMgr::Instance().PrintProgressionStatus(player)` directly -- the
identical function `.guildprog progression` (v0.4.0) already calls, so the gossip option and the chat
command can never drift apart. A second flavor branch ("Who are you?") whispers a description drawn
from PROGRESSIONSPINEDESIGN.md section 7's own characterization of him. Registered via a new
`AddGuildProgressionOndrikScripts()`, wired into `mod_playerbot_guild_progression_loader.cpp` alongside
the existing Envoy/core script registrations.

Added `data/sql/world/updates/2026_08_30_00_guild_progression_ondrik_template.sql`: two
`creature_template`/`creature_template_model` rows (990110 Alliance, 990111 Horde), `ScriptName =
'npc_guild_progression_ondrik'`, `gossip_menu_id = 0` (entirely code-driven, `DEFAULT_GOSSIP_MESSAGE` --
no `npc_text`/`gossip_menu` rows needed). Faction and display model are **not new/guessed data** -- both
rows reuse the exact already-verified-real faction+`CreatureDisplayID` pairs from this project's own
Envoy rows (990100 Human/Northshire for Alliance, 990103 Orc-Troll/Valley-of-Trials for Horde), which
were themselves confirmed real (reused from Deputy Willem and Kaltunk) in the 2026-08-29 Envoy work.

**Deliberately no `creature` (spawn) row in this migration.** Unlike the eight starting-zone Envoys,
where `playercreateinfo` gave an authoritative real spawn coordinate to import, a hub-city placement
(Stormwind/Orgrimmar, per the design doc) is a "stand somewhere visible" judgment call this project has
no coordinate source for -- and this project's own standing rule is to verify real data, never fabricate
it (the Undead Envoy's original placement being hundreds of units off is exactly the failure this rule
exists to prevent). Placing him is a two-command, zero-risk step instead, once this migration applies:
`.npc add 990110` (Alliance) or `.npc add 990111` (Horde), standing wherever the spawn should go -- no
further setup needed, gossip is entirely code-driven.

**Deliberately not built this pass:** gossip branches 2 (achievements), 3 (rewards), 4 (Death Knight
exchange) -- their backing schemas don't exist yet (build-order steps 6/7/12), and a menu option that
opens onto nothing is worse than not offering it. `HandleVersion` bumped to report v0.4.1.

## v0.4.0 (progression spine) — milestone catalog + live `.guildprog progression` status

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

Implements PROGRESSIONSPINEDESIGN.md's build order steps 1/2/4 inside this module only, deliberately
staying out of the actively-contested `mod-playerbot-raid-leader` module this session (see
project-status.md's "parallel ChatGPT-assisted live-iteration track" note).

Added: `guild_progression_milestone` (new migration `2026_08_30_00_guild_progression_milestone.sql`),
a pure data catalog (PROGRESSIONSPINEDESIGN.md section 2's own words: "adding, reordering, or
retuning a stage is a SQL row change, never a recompile") seeded with the full bracket 60/70/80 spine
exactly as designed in that doc's section 3 -- LEVEL, RAID_CLEAR, and advisory (ZG/AQ20/NAXX40, GRUUL/
MAG/ZA, OS/EOE/RS, WARM-UP) stages. `GuildProgressionMilestoneRequirementType` (LEVEL/RAID_CLEAR/
DUNGEON_COUNT/ELITE_KILL_COUNT/ITEM) added to `GuildProgressionTypes.h`/`.cpp` alongside the new
`GuildProgressionMilestone` struct.

`GuildProgressionMgr::Load()` now also loads the milestone catalog and mirrors credited
(`progressionCredit=1`) rows from `guild_progression_boss_kill` into memory for instant lookups --
that table has existed since the Phase 1 schema but had no reader or writer anywhere until this pass.
New `GuildProgressionMgr::RecordBossKill(...)` writes a boss-kill row and, when credited, updates the
in-memory set; `HasBossKillCredit(managedGuildId, bossKey)` is the O(log n) query
`PrintProgressionStatus` uses for every RAID_CLEAR stage.

New command: `.guildprog progression` (`GuildProgressionMgr::PrintProgressionStatus`) walks the
caller's guild's current bracket spine in order and reports each stage: LEVEL checked live against
the player's actual level, RAID_CLEAR checked live via `HasBossKillCredit`, DUNGEON_COUNT/
ELITE_KILL_COUNT honestly reported "not yet tracked" (no completion hook for those is source-confirmed
yet -- reporting a guessed pass/fail would be worse than saying so), advisory stages labeled as such
and never treated as blocking.

**Known gap, called out explicitly so it isn't mistaken for "done":** `RecordBossKill` is built but
nothing calls it yet. The other half of build-order step 8/9 -- Raid Leader noticing a raid's last
boss died and calling this -- is Raid Leader's own "expose completion to Guild Progression" hook, not
yet built there. Until that hook exists, every RAID_CLEAR stage will correctly show "not yet" even
after a real clear. Also: only `"mc"` (Molten Core) is a raid key this session actually confirmed
exists as a real `RaidLeaderRaidFlowProfile::key` in Raid Leader's own catalog -- every other raid key
seeded into the spine (`ony`, `bwl`, `zg`, `aq20`, `aq40`, `naxx40`, `kara`, `gruul`, `mag`, `ssc`,
`tk`, `hyjal`, `bt`, `za`, `sunwell`, `naxx80`, `os`, `eoe`, `ulduar`, `toc`, `icc`, `rs`) is proposed
naming from PROGRESSIONSPINEDESIGN.md section 3 itself, not yet cross-verified (most of those raids
have no Raid Leader profile built at all yet). No instance-entry gating is added by this version --
that's build-order step 11, still blocked on flipping `worldserver.conf`'s `EnablePlayerSettings`.

## v0.3.9 (idle-roster sweep) — force-travels idle bots instead of waiting on mod-playerbots' own 2hr-2wk randomize gate

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

**Fix (same session, real compiler error from the live rebuild):** the first cut of this passed a
numeric seconds value as `SetValue`'s 4th argument, assuming it was a numeric expiry -- it's actually
an optional `std::string` label, so that failed to compile ("no matching member function for call to
'SetValue'"). `SetEventValue` (which does take a numeric `validIn`) turned out to be private to
`RandomPlayerbotMgr` and inaccessible here. Fixed by tracking the cooldown ourselves: the cooldown key
now stores our own computed expiry (`GameTime::GetGameTime()` + `RosterTravelIntervalMs`/1000) in
`SetValue`'s numeric `value` slot and compares it against the current game time on each sweep, using
only the public `GetValue(uint32, ...)`/`SetValue(uint32, ..., uint32, ...)` overloads correctly typed.

Same session as v0.3.8. Root cause of "bots still idle... same one in graveyard, waited 1min, no
movement" finally confirmed live, combining source analysis with two field observations: "our
graveyard bot made soulstones and healthstones and drank up so it was active" (this is exactly
`Randomize()` firing -- gear/consumable prep) followed by no further movement, and a level-1 retest
("they all leveled to 60 and geared, no movement while level 1 either") that ruled out level cap as
the cause -- the same no-movement symptom reproduced on a completely fresh roster.

`RandomPlayerbotMgr::ProcessBot`'s idle detection is a two-stage gate, confirmed from source: the
first idle pass only calls `Randomize()` and arms a re-randomize cooldown of
`AiPlayerbot.MinRandomBotRandomizeTime`..`MaxRandomBotRandomizeTime` -- **2 HOURS to 2 WEEKS** on this
server's live `playerbots.conf` -- before `ProcessBot` will even look at its teleport sub-branch again
for that bot. Exactly the right pace for mod-playerbots' own ambient random-bot world population; far
too slow for an actively leveling/gearing guild roster.

Added: `GuildProgression.AutoForceRosterTravel` (default on). Every idle-roster sweep, independent of
`ProcessBot`'s own result, calls `RandomTeleportForLevel` directly -- a public API with no cooldown
check of its own -- for any alive, out-of-combat, ungrouped roster bot the sweep found non-idle this
pass. Paced by a new namespaced key (`guildprogTravel`, via the public `GetValue`/`SetValue` value
store, with our own manually-tracked expiry timestamp -- see the Fix note above) and
`GuildProgression.RosterTravelIntervalMs` (default 300000ms / 5 minutes), so it never collides with
mod-playerbots' own "randomize"/"teleport" bookkeeping and doesn't fight its per-teleport
movement/loading work every sweep (values below 30000ms are clamped up with a log warning). Dead bots
still use `ProcessBot`'s own revive path; a bot mid-fight is left alone. New debug counter:
`forced-travel`.

## v0.3.8 (idle-roster sweep) — reports WHY a bot wasn't nudged, not just how many were

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live. Diagnostics only -- no behavior change.**

Same session as v0.3.7. The deployment-config fix below got `GuildProgression.Debug` actually live,
and the sweep is now confirmed running correctly in `Server.log` (`[GuildProgression] idle-roster
activation sweep: N checked, M nudged` prints every pass, as designed). But "bots still idle...
confirmed by same one in graveyard" kept being reported anyway, and the plain checked/nudged
aggregate can't say why a pass nudges almost nobody -- a live trace showed 49 bots nudged 31 times on
the very first pass, then settling to 0 (occasionally 1) nudged per pass over a long stretch after
that, with no way to tell whether that's healthy (bots busy doing what they were told) or stuck.

`RandomPlayerbotMgr::ProcessBot` returning `false` covers two very different situations this module
previously couldn't tell apart: a bot that's dead and simply waiting out mod-playerbots' own
`MinRandomBotReviveTime`/`MaxRandomBotReviveTime` countdown (confirmed from source: the death branch
sets a "revive" event valid for a random 60-300s window and only actually revives once it expires --
this self-heals within a few minutes and is not a bug), versus a bot that's alive but stuck non-idle,
whose `TravelTarget` never returns to `TravelState::TRAVEL_STATE_IDLE` -- which WOULD be a real,
unresolved bug this module has no visibility into today (Travel/TravelTarget internals aren't public
API surface this module reads anywhere else, and are out of scope for a fix here without much deeper
research).

Added: the sweep now splits its debug log into `grouped-skipped` / `dead-pending-revive` /
`alive-not-idle` counts (checked via `bot->isDead()` immediately after the `ProcessBot` call, which
only stays true if that exact call did not just revive the bot), plus up to 5 sampled bot names from
the `alive-not-idle` bucket. This is diagnostic only -- no change to which bots get nudged or when.
The point is that the NEXT "confirmed idle" report can be checked directly against this log (is the
named bot dead-pending-revive, which will resolve on its own, or alive-not-idle across many
consecutive sweeps, which is the real signal to chase) instead of guessed at from a distance.

Files touched: `GuildProgressionMgr.cpp` (`ActivateIdleRosterBots`), `cs_playerbot_guild_progression.cpp`
(`.guildprog version` bump). No config changes.

## Deployment fix (2026-08-30) — the live server never had a config file for this module at all

Not a code/version bump. While investigating why guild-roster bots still sat idle after v0.3.7 (live-
confirmed idle for 3+ real minutes), found that `env/dist/etc/modules/` only ever had a
`mod_playerbot_guild_progression.conf.dist` frozen at a very early version (stops right after
`DefaultBracket` — missing `LevelSync`, `AutoLoginOnAdopt`, `AutoLoginWithOwner`,
`AutoLoginPeriodicSweep`, `AutoActivateIdleRoster`, everything), and there was no live `.conf` file
at all. Every option this module reads has therefore been running on hardcoded C++ defaults this
entire project, including `GuildProgression.Debug` — which meant the idle-roster sweep's own
diagnostic line (`ActivateIdleRosterBots`, gated on `_config.debug`) could never print, and there is
no in-game command to toggle it (confirmed: no debug-toggle handler exists in this module's source).
Fixed by writing a real, complete `.conf` (current template, `Debug = 1`) and a refreshed
`.conf.dist` directly to the deployed path via the device bridge. Does not by itself fix the idle-
roster symptom — makes the sweep's own log line able to appear after the next restart, which is the
next diagnostic step. See TODO.md Housekeeping for the still-open question of why the normal
deploy/rebuild step isn't syncing these.

## v0.3.7 — idle roster bots now actually grind/quest/gear themselves

**Status: build-unconfirmed (no compiler available here) — verified via a brace/string/comment-aware
scope-depth check only. Not yet live-tested.**

Live-test report 2026-08-30, same session v0.3.5's login fix was confirmed working: "guild
progression - confirmed working, the only issue with it is the bots seem to sit idle... the problem
is gearing really, if our guild bots dont play, they will never gear, which i did account for with
auto gearing but i didnt account for gearing in leveling." Inviting a roster member correctly
teleports it to the owner's group (normal WoW group-invite behavior, matches this project's design
intent) — the actual problem is what a roster bot does with the rest of its time, logged in but not
currently in anyone's group.

**Root cause, confirmed from `mod-playerbots` source (`RandomPlayerbotMgr.h`/`.cpp`):** every
"random bot" — the whole mechanism that makes a bot autonomously travel, quest, grind, and gear
itself with zero human involvement — is driven by a per-tick internal loop
(`RandomPlayerbotMgr::ProcessBot(uint32)`, private) that only ever processes bots present in a
private `currentBots` set. That set is populated exclusively by the mod's own bot-spawning paths
(`AddRandomBots()`, and `GetBots()` on restart) — nothing else ever inserts into it, and there is no
public setter. A bot logged in through `RandomPlayerbotMgr::AddPlayerBot(guid, 0)` (our
`BringMemberOnline`, v0.3.5) is never added to `currentBots`, so it is structurally invisible to that
loop: it logs in fine, but nothing ever tells it to do anything. No `NO_XP_GAIN` or similar
mechanical block is involved — confirmed from source, this is purely an activation gap, not a
leveling restriction.

**Fix:** `RandomPlayerbotMgr` also exposes a *public* overload, `ProcessBot(Player*)` — the exact
same idle-detection → `Randomize` (gear) → `RandomTeleportForLevel` (quest/grind travel) → death
`Revive` logic the internal loop runs, but callable directly with no `currentBots` dependency. A new
periodic sweep (`GuildProgressionMgr::ActivateIdleRosterBots`, same cadence as the existing login
sweep) calls it once per online roster member across every managed guild — except one currently
`GetGroup()`-grouped with a real player, which is skipped deliberately: a bot the human just invited
into a raid should keep doing what it's told, not get teleported off mid-raid by this nudge. Verified
from source that `ProcessBot`'s own leave-group check (`IsRandomBot(group->GetLeader())`) only fires
for groups led by *another* random bot, so it doesn't fight a real player's group either way — the
explicit `GetGroup()` skip here is purely about not disrupting active use, not a correctness
requirement. `ProcessBot` self-throttles per bot via mod-playerbots' own event-timer system
(`ScheduleRandomize`/`ScheduleTeleport`), so calling it every sweep is cheap, not spammy. New config:
`GuildProgression.AutoActivateIdleRoster` (default on).

## v0.3.5 — roster no longer logs in as the owner's personal followers

**Status: build-unconfirmed (no compiler available here) — verified via a brace/string/comment-aware
scope-depth check only. Not yet live-tested.**

v0.3.4's periodic sweep worked — the user confirmed the roster does come online now — but surfaced a
much bigger problem with *how* it comes online: `BringMemberOnline` routed every login (both the
sweep's and `OnOwnerLogin`'s) through the real `.playerbot add <name>` chat command
(`PlayerbotMgr::HandlePlayerbotMgrCommand`). That command does far more than log a character in —
it's built for a human manually assembling a small personal squad of controlled bots, so it also
registers each one under the *owner's own* `PlayerbotMgr`, invites it into the owner's group, and
moves it to them.

Live-tested and reported directly: "guild works well... all teleport and auto group with me now im
stuck with 49 followers", "it keeps flooding chat with commands trying to bring more online" (every
periodic sweep retried every member still stuck over the owner's personal
`PlayerbotAIConfig.maxAddedBots` cap, and each attempt's `ChatHandler` printed its own success/failure
line), and — the most consequential one — because each bot's Playerbots "master" was now the real
player, any time Raid Leader's follower-glide suppression lifted (a stuck timeout, combat, a
traversal reset), the whole raid snapped back to the *real player's actual position* instead of the
spectate proxy or Main Tank: "so yea working, but returning to player is a problem still." This is a
different, deeper cause than hotfix1/2/3's traversal-side bugs — those were all real and needed
fixing, but this is what was pulling the raid back to the human even after all three landed.

- **Root cause, confirmed from source:** `PlayerbotHolder::AddPlayerBot(guid, masterAccountId)` — the
  function `.playerbot add` itself calls — behaves completely differently depending on
  `masterAccountId`. With the owner's real account ID (what `BringMemberOnline` was passing), the bot
  becomes that account's controlled companion: grouped, moved, capped by `maxAddedBots`, and its
  Playerbots "master" (`FollowAction`'s `botAI->GetMaster()`) becomes the real player from then on.
- **Fix:** `BringMemberOnline` now calls `RandomPlayerbotMgr::instance().AddPlayerBot(guid, 0)`
  directly — the exact same real, public login entry point, but with `masterAccountId=0`, the
  documented "isRndbot" path: the character logs in as an ordinary autonomous world character. No
  group invite, no teleport, no master, no `ChatHandler` (so no chat spam), and — confirmed from
  `RandomPlayerbotMgr::OnBotLoginInternal` — no gear/level/spec side effects.
- **This also matches the project's own design intent**, not just a bug fix: `docs/DESIGN.md` section
  19a ("Guild Ready" reservation layer) already says guild members should be living ordinary
  autonomous Playerbots lives between raids, recalled deliberately when needed — not permanently
  glued to the owner as personal followers. That recall/assembly layer is still future work; this
  fix is what makes "autonomous until recalled" the actual default instead of "instantly the owner's
  entourage."
- `BringMemberOnline`'s signature changed from `(Player* owner, std::string const& name)` to
  `(Player* owner, uint32 characterGuidLow, std::string const& name)` — both call sites
  (`LoginOfflineRoster`, `AdoptMember`) already had the GUID on hand, so this also drops a
  now-unnecessary name-based chat-command lookup. `owner` is kept only for the log line and may be
  null — the login call itself no longer needs a live owner session at all.
- `.guildprog version` bumped to v0.3.5, with the same not-yet-live-tested caveat.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not yet
  build-confirmed or live-tested.

## v0.3.4 — periodic auto-login safety-net sweep (live-test finding)

**Status: build-unconfirmed (no compiler available here) — verified via a brace/string/comment-aware
scope-depth check only. Not yet live-tested.**

Live retest after v0.3.3 + a rebuild reported the roster still coming up offline ("guild not
working all offline", "no guildies again") despite `GuildProgression.AutoLoginWithOwner = 1` being
on. The exact root cause isn't pinned down — whether `PLAYERHOOK_ON_LOGIN` isn't firing before the
roster/member maps are ready at that instant, some other one-shot timing gap, or a login this build
predates — and core source for the login-hook timing isn't available to inspect further here. Rather
than keep chasing an unconfirmed cause for a hook that only gets one instant to succeed, this adds a
standing safety net that only has to succeed once per sweep interval instead.

- **New `GuildProgressionMgr::OnWorldUpdate(uint32 diff)`**, wired to `WORLDHOOK_ON_UPDATE` on
  `playerbot_guild_progression_world` — mirrors `mod-playerbot-raid-leader`'s existing
  `OnUpdate` → `RaidLeaderEngine::Update` pattern exactly. Accumulates `diff` and, once
  `GuildProgression.AutoLoginSweepIntervalMs` (default 30000ms) has elapsed, walks every guild
  owner this module manages (`_guildIdByOwner`), checks which are currently online via
  `ObjectAccessor::FindConnectedPlayer`, and calls the same `LoginOfflineRoster` catch-up
  `OnOwnerLogin` and `.guildprog online` already use for each one found.
- **A safety net under `OnOwnerLogin`, not a replacement for it.** The login hook still fires
  first and is still the primary path; the sweep only matters when that hook is missed for
  whatever reason. Both call the same underlying `LoginOfflineRoster`, so behavior is identical
  either way — only the trigger differs.
- **New `GuildProgression.AutoLoginPeriodicSweep` config flag (default on).** No effect if
  `AutoLoginWithOwner` is off. Set to 0 to run with only the login-triggered hook.
- **New `GuildProgression.AutoLoginSweepIntervalMs` config value (default 30000).** Clamped up to
  a 5000ms minimum with a log warning if set lower — this does real per-owner login work, not
  cheap bookkeeping, so it deliberately runs far less often than the raid coordinator's own
  update tick (`RaidLeader.UpdateIntervalMs = 500`).
- **Deliberately silent on the common case**, matching `OnOwnerLogin`'s existing pattern — a
  sweep that finds nothing to do (the expected outcome once the login hook has done its job)
  prints nothing to chat or log; only a sweep that actually brings someone online reports it.
- `.guildprog version` bumped to report v0.3.4, with the same login-hook-still-unconfirmed
  caveat as here.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not
  yet build-confirmed or live-tested.

## v0.3.3 — roster auto-logs in with its owner, no command needed

**Status: build-unconfirmed (no compiler available here) — verified via a brace/string/comment-aware
scope-depth check only.**

v0.3.2 added `.guildprog online` so a roster adopted before the auto-login fix existed could be
caught up by hand, and that command works — but it still requires the player to remember to run
it. In ordinary play a roster stays offline across whole sessions unless someone thinks to type the
command. This version closes that gap for good.

- **New `OnOwnerLogin` hook.** `PlayerScript::OnPlayerLogin` already called `OnMemberLogin` (a bound
  roster member catching itself up to its owner's level); it now also calls `OnOwnerLogin` on the
  same login event — a guild owner logging in triggers their bound roster to log in with them. Both
  checks are independent and non-exclusive (a player is never both an owner and a member of the same
  guild, but each hook early-returns on its own lookup miss, so calling both unconditionally is
  correct and cheap).
- **`OnOwnerLogin` reuses `LoginOfflineRoster` exactly** — the same real per-member `.playerbot add`
  login path `.guildprog online` already uses, called with `requestedCount = 0` (no cap: an owner
  logging in wants the whole bound roster caught up, not a partial batch). No new login mechanism,
  no new risk surface — just a new trigger for the one that already existed.
- **New `GuildProgression.AutoLoginWithOwner` config flag (default on).** Set to 0 to go back to
  logging the roster in by hand via `.guildprog online`.
- **Deliberately silent on the common case.** This hook fires on every single login. If every bound
  member is already online (or the player owns no managed guild at all), nothing is printed — only a
  login that actually brought someone online gets a chat line ("Welcome back -- brought N roster
  member(s) online with you."), so an already-fine roster never gets spammed on every relog.
- `.guildprog version` bumped to report v0.3.3.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not yet
  build-confirmed or live-tested.

## v0.3.2 — adopted bots now actually log in; `.guildprog role` usage fixed

Both bugs reported directly from real in-game use of v0.3.1.

- **Root cause found: `.guildprog fill` never logged anyone in.** `FillRoster`/`AdoptMember`
  only ever did the DB-level work (`guild_progression_member` row + real `Guild::AddMember`) —
  it never brought a single adopted character into the world. This went unnoticed at first
  because the adoption *itself* (roster membership) was what got screenshot-confirmed, not
  online presence. The deeper reason it stayed hidden: the AddClass account pool
  (`.guildprog fill`'s adoption source, chosen specifically for its stability) is *deliberately*
  exempt from `RandomPlayerbotMgr`'s own automatic login/churn cycle — that exemption is
  exactly what makes an adopted roster's identity stable, but it also means nothing in
  Playerbots itself was ever going to log these characters in on our behalf. A level-up (or a
  relog) can't sync a level onto a bot that was never in the world to begin with.
- **Fix:** `AdoptMember` now brings a freshly adopted bot online immediately (when its guild
  owner is in the world), through the exact same real command path `.playerbot add <name>`
  itself uses (`PlayerbotMgr::HandlePlayerbotMgrCommand`) — reused verbatim rather than
  hand-rolling `PlayerbotMgr` registration, which this module has no reliable visibility into.
  New `GuildProgression.AutoLoginOnAdopt` config flag (default on).
- **New `.guildprog online [count]`** catches up a roster that was adopted *before* this fix
  existed (like the user's already-confirmed 39-member roster) — logs in up to `count` (or all)
  currently-offline bound members the same way. Character login triggered this way is
  inherently asynchronous; `OnMemberLogin` (already existing from v0.3.0) is what actually
  applies the level sync once each login completes a moment later, so a `.guildprog online`
  won't show levels updated instantly — give it a few seconds per batch.
- **Fixed `.guildprog role` reporting "no detailed usage."** The handler took two plain
  (non-`Optional`) `std::string` parameters, so any invocation the chat-command framework
  couldn't cleanly bind (most likely: running `.guildprog role` alone to see its syntax, since
  that's exactly what a two-mandatory-argument command with no help text does) fell through to
  the framework's generic fallback instead of reaching this module's own code at all. Both
  parameters are now `Optional<std::string>` (matching the same pattern already used by
  `.guildprog fill`/`create`), so the command always matches and a missing argument now prints
  real usage text (`.guildprog role <memberName> <role>` + the valid role list) instead.
- `.guildprog version` bumped to report v0.3.2.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) —
  not yet build-confirmed.

## v0.3.1 — NPC auto-fill, roster-size answer, captured architecture

- The Envoy NPC's "Found my Progression Guild" gossip option now calls `FillRoster()` right after `FoundOrBindGuild()` succeeds and whispers the result — covers both the "founded fresh" and "bound an existing guild" branches identically, so joining through an already-existing guild no longer needs a separate `.guildprog fill` afterward.
- **Roster size ("should we open it up to 50?")**: answered with no code change — `FillRoster`/`ResolveTargetComposition` have no hard cap, they fill to whatever `guild_progression_profile_slot` specifies. Added `data/sql/characters/examples/roster_profile_50_example.sql` (not auto-applied — see its header) as a ready-to-run example that reaches 49 bots + the player.
- Captured two architecture documents into `docs/DESIGN.md` (sections 19a/19b) and the claude.ai project, confirmed **not yet built**: the "Guild Ready" busy-bot recall/reservation layer, and the user's own `WOWPROGRESSIONGROUPCONTENTARCHITECTURE` doc generalizing it into a Guild Progression <-> Raid Leader handoff contract that also covers 5-player dungeon content, plus the long-term vision of a Cyclops in-game addon replacing typed commands as the normal player interface (commands stay a debug/dev surface underneath it).
- `.guildprog version` bumped to report v0.3.1.

## v0.3.0 — Phase 2: persistent roster adoption, roles, level sync

- **Roster adoption** (`GuildProgressionMgr::FillRoster`/`AdoptMember`, `.guildprog fill [count]`): adopts real Playerbot characters from the `AiPlayerbot.AddClassAccountPoolSize` account pool (`playerbots_account_type` type=2) — deliberately *not* the ordinary random-bot pool, since AddClass accounts are exempt from `RandomPlayerbotMgr`'s periodic online/offline churn and random re-leveling, which is exactly the stability a persistent roster identity needs. Candidates are matched against the guild's resolved composition — its own `guild_progression_profile_slot` rows for its `profileKey`/`bracket` if any exist, otherwise a built-in default 39-member composition (1 MainTank + 2 Tank Warriors, 11 Healers across Priest/Paladin/Druid, 17 Ranged DPS across Mage/Warlock/Hunter, 8 Melee DPS across Rogue/Warrior — adapted from `GUILDPROGRESSIONDESIGN.md` section 7's own example table) — and joined to the real in-game guild via `Guild::AddMember(ObjectGuid)`. Confirmed from `Guild.cpp` source that `AddMember` works for **offline** characters too (it loads character data directly via `CHAR_SEL_CHAR_DATA_FOR_GUILD` when there's no live `Player*`), so this doesn't need an async bot-login queue to prove real guild membership — that keeps this drop's scope to what the priority doc actually asks Phase 2 to prove.
- **Exactly one MainTank, enforced at the data layer**: `ResolveTargetComposition()` clamps any composition asking for more than one MainTank down to 1; `.guildprog role <name> MainTank` auto-demotes whoever currently holds it to Tank instead of creating a second.
- **`.guildprog roster`**: lists the caller's bound roster (name, class, role, active/bench/veteran state).
- **`.guildprog role <name> <role>`**: reassigns a bound member's persistent role (`MainTank`/`Tank`/`Healer`/`RangedDamage`/`MeleeDamage`).
- **Level sync** ("stay relevant to the player's level," user-requested — chose "Direct sync" over a capped/manual alternative): a `PlayerScript` hook (`OnPlayerLevelChanged`) snaps every currently-online bound roster member to the guild owner's new level the instant the owner levels up, via `PlayerbotFactory(bot, level).Randomize(true)` — the same non-destructive, incremental path `RandomPlayerbotMgr::IncreaseLevel` itself uses internally, so gear/talents/quest progress are preserved rather than reset. A second hook (`OnPlayerLogin`) catches up any member who was offline when the owner leveled, the moment they next log in. `FillRoster`/`AdoptMember` also does an immediate sync at adoption time if the newly bound bot happens to already be online. New `GuildProgression.LevelSync` config flag (default on) to disable and manage levels by hand instead.
- **`CMakeLists.txt`** now gates the build on `mod-playerbots` being present (`PLAYERBOT_FOUND`, mirroring `mod-playerbot-raid-leader`'s own guard) — Phase 2 has a real hard dependency on Playerbots headers (`RandomPlayerbotMgr.h`, `PlayerbotFactory.h`, `PlayerbotAIConfig.h`) that Phase 1 never had.
- **Undead Envoy (990105) re-anchored** from Deathguard Simmer to Calvin Montague (entry 6784) — the user found the original spot "miles off" from the real Deathknell starting corridor (zone tag read "Tirisfal Glades" there); Montague sits at a meaningfully higher elevation consistent with the actual starting-chapel area new Undead characters spawn near. Same faction (68) as the original anchor, so no other row needed to change.
- Explicitly **out of scope for this drop, captured for later**: an adopted member who's online and doing ordinary Playerbots autonomous activity (questing, travelling, etc.) keeps doing that right up until a raid needs them — Phase 2 only proves identity/membership/role/level stability, not "recall this roster for a raid on demand." See `docs/DESIGN.md` section 19a ("Guild Ready / Raid Assembly Reservation Layer") for the captured design, deferred to Phase 3/4 on purpose.
- `.guildprog version` bumped to report v0.3.0.

## v0.2.1 — Bugfixes from real dbimport/in-game testing, custom guild naming

- Fixed `2026_08_29_01_guild_progression_npc_spawns.sql`: this fork's `creature` table has a single `id` column, not `id1`/`id2`/`id3` — the base `data/sql/base/db_world/creature.sql` dump used to write the original file doesn't reflect this server's live schema. Confirmed via `SHOW COLUMNS FROM creature;` on the real database.
- Added a `DELETE FROM creature WHERE id IN (...)` before the `INSERT` in that same file, matching the template file's own pattern, so re-running it after an edit replaces the old spawns instead of duplicating them.
- Moved the Human Envoy (990100) from Goldshire (Marshal Dughan's spot) to Northshire Abbey itself (next to Deputy Willem) — Goldshire is a town Humans travel to a few levels after character creation, not the actual starting zone. All seven other zones were re-verified against their anchor NPC's real spawn row and are unaffected.
- `FoundOrBindGuild()` gained an optional `customName` parameter: `.guildprog create <bracket> [profileKey] [guildName]` now lets a player pick their own guild name instead of always getting the auto-generated "`<PlayerName>'s Guild`". A taken or server-rejected name fails with a clear error rather than silently falling back to auto-naming. The Envoy NPCs still auto-name for speed, but their "What is Guild Progression?" info now mentions the command as the way to choose a name. (No free-text gossip input exists in this client, so this is command-only; the NPC can't yet prompt for a name in dialogue.)
- `.guildprog version` bumped to report v0.2.1.

## v0.2.0 — NPC-driven "no fuss" guild founding

- `GuildProgressionMgr::CreateGuild` renamed/expanded to `FoundOrBindGuild`: if the caller has no real guild at all, one is now founded on the spot via `Guild::Create()` + `GuildMgr::AddGuild()` (the same sequence `mod-playerbots`' `PlayerbotGuildMgr::CreateGuild` uses for its own bot guilds) instead of requiring the caller to already lead one. A caller who already leads a real guild still just gets it bound, unchanged from v0.1.0 — nothing is ever silently renamed or replaced.
- Added `src/npc_guild_progression_founder.cpp`: a single `CreatureScript` gossip handler ("Found my Progression Guild" / "Show my Progression Guild status" / "What is Guild Progression?") shared by eight new `creature_template` rows, one per classic/TBC starting zone.
- Added `data/sql/world/updates/2026_08_29_00_guild_progression_npc_template.sql` and `..._01_guild_progression_npc_spawns.sql`; `include.sh` now also registers `DB_WORLD_CUSTOM_PATHS`.
- `.guildprog create` now shares the exact same founding/binding logic as the NPC (same underlying call), so the two never drift apart.
- `.guildprog version` bumped to report v0.2.0.

## v0.1.0 — Phase 1 foundation

Initial drop. Implements `GUILDPROGRESSIONPRIORITY.md` Phase 1 in full:

- Module scaffolding (`CMakeLists.txt`, `include.sh`, `conf/mod_playerbot_guild_progression.conf.dist`).
- `data/sql/characters/updates/2026_08_29_00_guild_progression_schema.sql`: `guild_progression_guild`, `guild_progression_member`, `guild_progression_raid_session`, `guild_progression_boss_kill`, `guild_progression_gear_rule`, `guild_progression_profile_slot`.
- `GuildProgressionTypes.h/.cpp`: pure data model (`GuildProgressionGuild`, `GuildProgressionMember`, role/state enums), unit-testable without a core build.
- `GuildProgressionMgr`: config load, full in-memory load from the character DB at `OnStartup`, guild create/bind, in-memory accessors, `.guildprog status` printer.
- `cs_playerbot_guild_progression.cpp`: `WorldScript` (config + startup load hooks) and `.guildprog version|status|create|reload` `CommandScript`.
- `tests/GuildProgressionTypesTest.cpp`: bracket validation, role string round-trip, default-value sanity.

Not yet built: roster binding to real Playerbot characters, raid assembly, Raid Leader handoff, boss-kill credit, gear rules, bracket advancement. See `TODO.md`.
