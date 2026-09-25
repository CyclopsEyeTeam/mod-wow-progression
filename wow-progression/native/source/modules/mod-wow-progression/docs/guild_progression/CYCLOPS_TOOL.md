# Cyclops Tool implementation audit

## Ownership of the requirements

- `Spell.dbc` fields `Totem[2]` and `TotemCategory[2]` define non-consumed
  carried tools. AzerothCore enforces them in `Spell::CheckItems`; the 3.3.5a
  client reads the same fields to enable recipes and show their requirements.
- `Spell.dbc::RequiresSpellFocus` identifies nearby stations such as a forge.
  AzerothCore enforces it in `Spell::CheckSpellFocus`; the client also knows the
  requirement, so changing the server alone leaves a misleading/blocked UI.
- Reagents use separate `Reagent[8]` fields and are not changed.
- Mining veins, herbs, and skinnable creatures are world targets/loot-skill
  checks, not crafting stations, and remain required.
- Playerbots separately checks mining/skinning tool item IDs in
  `LootObjectStack`, creates legacy tools in `PlayerbotFactory`, and classifies
  tools in `ItemUsageValue`.

## Implementation

When `GuildProgression.PortableProfessions` is enabled, startup rewrites only
spells mapped to the fourteen Wrath profession skill lines. Any carried-tool
requirement becomes exact item `990204` and any profession-station focus is
cleared. Generic inventory checks and non-profession spell focuses are untouched.

The controlled client requires `patch-Z.MPQ`, containing the identically patched
`DBFilesClient/Spell.dbc`; otherwise its local crafting UI continues to display
and enforce the old hammer/station requirements even though the server differs.
The reproducible builder is `tools/build_cyclops_tool_client_patch.py`.

Fishing poles remain normal equipped fishing gear: their equipped-weapon check
is distinct from non-consumed profession tools and preserves fishing bonuses and
lures.

New characters receive one through `playercreateinfo_item`. Existing characters
can use `.additem 990204`, and Marshal Ondrik's Cyclops Eye menu replaces a lost
tool while refusing duplicates or a full inventory.
