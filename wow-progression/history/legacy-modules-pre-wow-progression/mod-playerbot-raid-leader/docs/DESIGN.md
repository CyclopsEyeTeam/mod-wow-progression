# Raid Leader design

## Responsibility stack

```text
mod-optimal-bot-raid (optional)
        |
        | builds the roster
        v
mod-playerbots
        |
        | individual combat AI + native boss strategies
        v
mod-playerbot-raid-leader
        |
        | encounter recognition / coordination / correction overlay
        v
human raid leader
```

The intended long-term loop is:

```text
observe -> classify encounter -> trust native AI -> detect documented gap -> command affected bots -> verify -> restore
```

The MC/BWL engagement loop is deliberately narrower than traversal:

```text
ready -> [one main-tank pull | bounded scripted activation] -> combat -> stable recovery -> next encounter watch
```

The encounter order, creature entries, pull policy and optional activation live in catalog data. Razorgore uses
a non-tank orb controller to move the controlled boss between eggs; Vaelastrasz uses the Main Tank to select the
opening gossip. These are bounded activation mechanics, not alternate combat AI. Razorgore hands back after the
instance reports all eggs destroyed; Vaelastrasz hands back when combat begins. Other scripted starts remain
observe-only until a similarly narrow, source-backed activation exists. Timeouts pause safely.

## Why commands go through PlayerbotAI

Playerbots itself routes player whispers and group chat into `PlayerbotAI::HandleCommand`. Raid Leader uses the same public path directly. That means an overlay command such as `co +tremor` is interpreted by the bot exactly like the human raid leader had whispered it.

## Encounter catalog

The catalog deliberately separates:

- native strategy summary;
- remaining human/leader advisory;
- safe on-engage commands;
- safe cleanup commands;
- optional dynamic rules.

This lets a native-complete boss be data-only / observe-only while a manual-gap boss adds a narrow overlay.

## Future movement layer

Raid traversal should be a separate layer from boss combat. Dungeon Clear is a useful architectural reference because it attaches to Playerbots rather than patching Playerbots source, and handles navigation/state as its own concern.

A future raid traversal implementation should probably use per-raid navigation profiles:

```text
RaidProfile
  trash pulls
  staging points
  boss entrance
  boss pre-pull formation
  post-kill exit
  wipe recovery
```

Do not put fixed `sleep()` chains into boss logic. Phase and spell/aura state should drive transitions.

## Repack launcher boundary

The finished WoW Progression repack should ship its own launcher/manager. During development,
`/home/tom/Documents/wow-manage.sh` is the operational reference and compatibility target, not the permanent
distribution boundary. The dedicated launcher should eventually own installation discovery, config activation,
build/update/start/stop flows, progression controls and module status without requiring users to install the
external Dad's MMO Lab manager separately.


## Explicit run boundary

```text
enter raid
.raidleader on
.raidleader go
```

`on` enables observation/orchestration. `go` is the explicit authorization boundary for autonomous raid
actions. Loading the module or merely entering a raid must never trigger a pull.

A full entrance-to-final-boss run still requires traversal/trash route nodes, encounter acquisition and
scripted interaction points. Those should be state/route driven rather than fixed sleep timers.

## v0.3.2: what the live MC test proved about the traversal layer

A real `.raidleader go` run in Molten Core (findings captured in the project's
`RAIDLEADERTESTFINDINGS.md`) confirmed the "future movement layer" section above wasn't
theoretical — the generic nearest-hostile crawl genuinely cannot stand in for real navigation:

- **The leader-anchor mechanism needed to run continuously, not as a one-shot post-combat
  correction.** `AdvanceLeaderToMainTank` existed since v0.3.0 but only fired once, after a
  quiet-window delay — by which point Playerbots' own idle follow behavior had already pulled the
  tank backward, so the fix visible in-game was a yo-yo. The fix (v0.3.2) is mechanical, not
  structural: call the same anchor every out-of-combat tick instead of gating it behind a delay.
- **A no-target scan is not a dead end, it's a decision point** — and the engine had no state for
  it. v0.3.2 adds explicit logging and a bounded forward-nudge stop-gap, but this only fixes "the
  scan radius didn't reach anything." It does not, and cannot, fix "the correct next step is
  around a corner, up a ramp, or behind a door the nearest-hostile scan can't reason about." That
  needs the route-node system this document already called for above — MC is simply the first
  concrete forcing function for actually building it, rather than a hypothetical.
- **Guiding rule for the eventual route-node system** (the user's own framing, worth keeping
  verbatim): *"The route tells Raid Leader where to go. The crawler tells Raid Leader what to
  fight along the way. Playerbots tells each character how to fight it."* That's a clean
  three-layer split worth preserving exactly as the node system gets built — route nodes should
  never try to also decide combat target priority (that's the crawler/Playerbots' job), and the
  crawler should never try to also decide the path (that's the route's job).
- Node shape should converge with `UNDERBELLYOFNORTHRENDDESIGN.md`'s own
  RALLY/MOVE/TRASH/BOSS/INTERACT/WAIT/REGROUP/CHECKPOINT/COMPLETE model rather than invent a
  second, incompatible one — that raid's design already assumes Raid Leader will have this.
