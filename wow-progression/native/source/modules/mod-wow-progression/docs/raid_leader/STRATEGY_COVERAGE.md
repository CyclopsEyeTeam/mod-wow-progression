# Strategy coverage — v0.1.0

This document records the boundary used when creating the first Raid Leader project. It is a **summary**, not a copy of the Playerbots wiki.

Source checked: 26 August 2026.

## Playerbots completion overview

The current Playerbot Raid Completion Status reports:

- Vanilla: Molten Core and Blackwing Lair completable; Zul'Gurub completable without raid strategies; AQ20 completable with Ossirian support; AQ40 WIP; Naxxramas 40 not supported.
- TBC: Karazhan, Magtheridon, Gruul, SSC, Tempest Keep, Hyjal, Black Temple and Zul'Aman completable with implemented strategies; Sunwell WIP.
- Wrath: Naxxramas, Obsidian Sanctum, Eye of Eternity, Onyxia and ICC reported completable; Vault of Archavon, Ulduar, Trial of the Crusader and Ruby Sanctum are WIP to varying degrees. The status page specifically warns that recent AzerothCore boss-script changes may have broken some Ulduar strategies.

Raid Leader therefore does **not** infer that "completable" means the overlay knows every boss. It only automates a manual-gap instruction where the detailed strategy guide supplies enough information to do so safely.

## Automated overlay rules in this project

| Encounter | Overlay | Why |
|---|---|---|
| Razorgore | Orb controller, movement between eggs and Destroy Egg casts | AzerothCore exposes stable orb, egg, spell and instance-state identifiers; ownership ends when all eggs are destroyed. |
| Vaelastrasz | Main Tank selects the opening creature gossip | The core script exposes a stable gossip menu/option and naturally starts combat after its speech. |
| Magmadar | Shamans: `co +tremor` | Guide recommends Tremor support for fear. |
| Nefarian | Shamans: `co +tremor` | Command is explicitly documented in the guide. |
| Nefarian | Optional main tank `co -tank assist` | Guide explicitly recommends it for Phase 3; automatic HP trigger is off by default because the guide does not give a phase threshold. |
| Curator | Raid `co -boost` before combat | Explicit guide recommendation. |
| Curator | Raid `co +boost` at low mana | Evocation is the guide's trigger; mana percentage is this module's stated heuristic. |
| Lurker Below | Raid `equip upgrade` | Guide says fishing bots may retain fishing poles after Lurker spawns. |
| Thaladred | Raid `follow` on encounter end | Guide warns the fixated bot can remain behind after Thaladred dies. |
| Kael'thas | Shamans: `co +tremor` | Guide recommends it for Sanguinar fear in phases 1/3. |
| Anub'Rekhan | Ranged: `disperse set 20` | Detailed Wrath guide recommendation. |
| Koralon | Ranged: `disperse set 6` | Detailed Wrath guide recommendation. |

`co +/-strategy` changes are snapshotted per bot and restored to their original state at encounter end. The `disperse` overlays use Playerbots' documented `disperse disable` cleanup command because disperse is a command state rather than a combat strategy.

## Advisory-only gaps

The first version keeps these as human-leader instructions because the source describes a real gap but does not provide enough stable machine-state information for safe automatic behavior:

- Chromaggus RTSC / doorway LOS positioning.
- Nefarian exact tank position and facing.
- Shade of Aran Flame Wreath persisting beyond boss death.
- Netherspite beam-transition backup.
- Prince Malchezaar bots stuck behind Infernals.
- Nightbane movement between ground/air staging areas.
- Al'ar pre-pull `nc +stay` staging.
- Kael'thas advisor positioning and dead-bot legendary weapon recovery.
- Illidari Council pre-pull Mage-tank staging.
- Lady Vashj rare core-passing LOS/stuck recovery.
- Hyjal trash-wave routing.

These are the prime candidates for the next event/positioning layer.

## Why the Wrath catalog is smaller

The current detailed Playerbot Raid Strategy Guide ends after a handful of Wrath encounter notes (Naxxramas examples and Koralon), even though the separate completion-status page reports much broader Wrath support including ICC. The module therefore does not invent ICC/Ulduar/ToC overlay commands from general WoW knowledge. Those encounters should be added by reading their actual Playerbots strategy source or when the detailed wiki documentation is expanded.
