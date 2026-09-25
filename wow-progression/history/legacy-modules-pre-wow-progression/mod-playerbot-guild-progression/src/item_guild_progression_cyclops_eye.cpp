// item_guild_progression_cyclops_eye -- the "Cyclops Eye" item (PROGRESSIONSPINEDESIGN.md section 0g,
// build order step 5/16). Use-effect summons Marshal Ondrik Cyclops (the existing
// npc_guild_progression_ondrik.cpp NPC, unchanged -- same creature entries 990110/990111 the
// 2026-08-30 placement migration already created) at the player's own position, facing them, for a
// configurable duration (default 2 minutes, GuildProgression.CyclopsEyeSummonDurationMs -- matches
// the user's own "spawn there for 2min" spec). This is how section 0g replaces section 7's original
// "stand him at a hub city" placement plan: no physical spawn point needed at all, the item brings
// him to wherever the player already is (hub city, raid entrance, or mid-dungeon).
//
// User, in three rapid messages while looking for a real landmark to hand-place Ondrik at instead:
// "can you put the npc in a ingame item? like we use item and npc spawn there for 2min, all new
// character get one. Cyclops Eye" / "if not just put all function in it, so much better actually,
// can we put quests in it also? save this spine npc, could all be in the Cyclops Eye" / "fits ur
// creativity with the cyclops npc sayin he seen alot, the cyclops eye seen alot." The NPC's own
// gossip menu (branch 1 this pass, per npc_guild_progression_ondrik.cpp's own header comment) is
// completely unchanged by this -- 0g only decides how the player reaches him, not what he says once
// they do.
//
// v0.4.9 follow-up (user: "would be better if we click it get the options the npc has ... if not
// possible this is fine"): OnUse below now also opens that gossip menu itself, immediately after
// summoning Ondrik, via ShowGuildProgressionOndrikGossip (npc_guild_progression_ondrik.cpp) -- no
// separate walk-up-and-click needed. See that function's own header comment for why this couldn't
// be the ITEM's own independent gossip session (the real gossip opcodes only ever resolve through a
// live Creature guid), and why triggering Ondrik's already-working menu against his real post-summon
// guid is the closest real equivalent.
//
// WHY THIS ITEM NEEDS A "CARRIER" SPELL (spellid_1 = 49844) THAT ISN'T OURS:
// Confirmed from this project's own core source (SpellHandler.cpp, WorldSession::HandleUseItemOpcode,
// ~line 88): the client echoes back item_template.spellid_1 in its USE_ITEM packet, and the server
// rejects the request outright ("unknown spell id") unless that id resolves to a real, DBC-loaded
// SpellInfo -- BEFORE sScriptMgr->OnItemUse (this file) ever runs. Inventing a brand-new spell id
// isn't an option without editing the client's Spell.dbc via an MPQ patch (confirmed via
// AzerothCore's own GitHub discussion #19840 on adding custom spells -- no DBC-editing tooling is
// available in this sandbox), so this item reuses spell 49844 ("Using Direbrew's Remote") purely as
// that carrier. That spell is REAL, verified two ways: (1) Wowhead confirms its sibling entry
// 49468/item 37863 ("Direbrew's Remote", a real Brewfest item) is a reusable, not-consumed "Use:"
// trinket with its own item-level cooldown -- structurally the closest real analog to what this item
// needs to be; (2) this project's OWN live world database (data/sql/base/db_world/item_template.sql,
// entry 37863) confirms the ACTUAL spellid_1 that real item uses is 49844, not 49468 -- so this
// item's item_template row (see the matching SQL migration) was built by copying that real row's
// class/subclass/bonding/spellid_1 shape directly, not guessed.
// OnUse below (IsDatabaseBound = true, dispatched only for THIS item's entry via
// item_template.ScriptName -- confirmed from ItemScript.h and the same dispatch pattern already
// proven working for npc_guild_progression_ondrik's CreatureScript) unconditionally returns true,
// which (confirmed from the same SpellHandler.cpp call site) skips Player::CastItemUseSpell
// entirely -- so spell 49844's own real effect (whatever AzerothCore's default Brewfest content does
// with it) never actually fires. The one real, disclosed cost: the item's native tooltip "Use:" line
// still shows spell 49844's own flavor text, not anything about Ondrik, since fixing that requires a
// client-side DBC edit this sandbox can't make. The item's own `description` field (set in the SQL
// migration, separate from the spell tooltip) carries the real Cyclops Eye line instead.
//
// Reuse cooldown: NOT handled by the normal item-cooldown path (that lives inside
// CastItemUseSpell, which OnUse skips -- see above), so it's applied by hand here via the same
// public Player::AddSpellCooldown/HasSpellItemCooldown API the core itself uses (confirmed call-site
// pattern and exact semantics from Player.cpp: AddSpellCooldown's third argument is a plain
// millisecond DURATION added to "now" internally, not an absolute timestamp -- ~line 11250,
// `sc.end = GameTime::GetGameTimeMS().count() + end_time`). One real, disclosed edge case: AC's
// m_spellCooldowns map is keyed by SPELL id only (one entry per spell id per player, storing which
// item triggered it) -- confirmed from the same source (~line 11266, a flat map write, no merge by
// item). HasSpellItemCooldown itself correctly checks the stored itemid before reporting "on
// cooldown" (~line 16717), so this item's own gate is never falsely tripped by an unrelated item on
// the same spell id. But a player who happens to ALSO own the real Direbrew's Remote (same carrier
// spell, vanishingly unlikely on this server -- Brewfest is a seasonal holiday item) would have
// whichever of the two they used LAST overwrite the other's cooldown entry in that shared map slot --
// a minor, disclosed timer-overwrite quirk, not a crash or a duplication exploit either direction.

#include "GuildProgressionMgr.h"

#include "Chat.h"
#include "Creature.h"
#include "Item.h"
#include "Language.h"
#include "Player.h"
#include "ScriptMgr.h"

#include <cmath>

// v0.4.9: defined in npc_guild_progression_ondrik.cpp -- see that file's own header comment
// (right above the function) for why an item can't host its own gossip session, and why reusing
// Ondrik's real, already-working gossip menu the instant he's summoned is the real alternative.
// Forward-declared here rather than pulled into a shared header, matching this module's existing
// convention of declaring the other AddGuildProgression*Scripts() free functions right where used.
// Player and Creature are already full types by this point (Player.h/Creature.h above), so this is
// just the function signature, not a type forward-declaration.
void ShowGuildProgressionOndrikGossip(Player* player, Creature* creature);

namespace
{
    // The real, live-DB-confirmed spellid_1 of item_template entry 37863 (Direbrew's Remote) -- see
    // this file's own header comment for why it's reused as a pure "Use:" carrier, not to invoke
    // that spell's actual effect (OnUse below always intercepts before it can fire).
    constexpr uint32 CYCLOPS_EYE_CARRIER_SPELL = 49844;

    // Marshal Ondrik Cyclops -- same two creature_template rows the 2026-08-30 placement migration
    // already created (data/sql/world/updates/2026_08_30_00_guild_progression_ondrik_template.sql),
    // unchanged by this pass. See that file's own header for the real, verified faction/model source.
    constexpr uint32 ONDRIK_ENTRY_ALLIANCE = 990110;
    constexpr uint32 ONDRIK_ENTRY_HORDE    = 990111;
}

class item_guild_progression_cyclops_eye : public ItemScript
{
public:
    item_guild_progression_cyclops_eye() : ItemScript("item_guild_progression_cyclops_eye") { }

    bool OnUse(Player* player, Item* item, SpellCastTargets const& /*targets*/) override
    {
        if (!player || !item)
            return true;

        GuildProgressionConfig const& config = GuildProgressionMgr::Instance().GetConfig();

        // Hand-rolled reuse gate -- see this file's header comment for why the normal item-cooldown
        // path (inside CastItemUseSpell) doesn't apply here, and for the one disclosed edge case
        // around the shared-by-spell-id cooldown map.
        if (player->HasSpellItemCooldown(CYCLOPS_EYE_CARRIER_SPELL, item->GetEntry()))
        {
            ChatHandler(player->GetSession()).PSendSysMessage(
                "|cffff5555The Cyclops Eye is still settling. Give it a moment.|r");
            return true;
        }

        uint32 ondrikEntry = (player->GetTeamId() == TEAM_ALLIANCE) ? ONDRIK_ENTRY_ALLIANCE : ONDRIK_ENTRY_HORDE;

        float o = player->GetOrientation();
        // Spawn a step in front of the player and have him face back toward them, rather than
        // stacking directly on top of them.
        float x = player->GetPositionX() + 1.5f * std::cos(o);
        float y = player->GetPositionY() + 1.5f * std::sin(o);
        float z = player->GetPositionZ();

        Creature* ondrik = player->SummonCreature(ondrikEntry, x, y, z, o + float(M_PI),
            TEMPSUMMON_TIMED_DESPAWN, config.cyclopsEyeSummonDurationMs);

        if (!ondrik)
        {
            // Only realistic failure mode is a spawn position the temp-summon placement can't
            // resolve (e.g. wedged into geometry) -- don't burn the item's cooldown on a use that
            // visibly did nothing.
            ChatHandler(player->GetSession()).PSendSysMessage(
                "|cffff5555The Cyclops Eye flickers, but nothing comes through. Try again somewhere with more room.|r");
            return true;
        }

        // Flavor tie-in per PROGRESSIONSPINEDESIGN.md section 0g's own line: the item and the NPC
        // share one voice ("seen a lot") rather than needing two separate flavor efforts.
        ondrik->Whisper("Seen a lot through this thing. Let's see where you stand.", LANG_UNIVERSAL, player);

        // v0.4.9: open his gossip menu immediately -- no separate walk-up-and-click needed. See
        // npc_guild_progression_ondrik.cpp's own header comment on ShowGuildProgressionOndrikGossip
        // for why this has to go through Ondrik's real (post-summon) guid rather than the item.
        ShowGuildProgressionOndrikGossip(player, ondrik);

        player->AddSpellCooldown(CYCLOPS_EYE_CARRIER_SPELL, item->GetEntry(), config.cyclopsEyeReuseCooldownMs, true);
        return true;
    }
};

void AddGuildProgressionCyclopsEyeScripts()
{
    new item_guild_progression_cyclops_eye();
}
