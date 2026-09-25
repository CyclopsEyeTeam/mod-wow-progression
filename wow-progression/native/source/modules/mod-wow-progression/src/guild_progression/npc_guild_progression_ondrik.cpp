// npc_guild_progression_ondrik -- Marshal Ondrik Cyclops, the Progression Spine's guidance NPC.
//
// PROGRESSIONSPINEDESIGN.md section 7 names him the player's single hub for the whole 60->70->80
// run and lays out a four-branch gossip menu (status / achievements / rewards / DK exchange). Build
// order step 5 (section 12) scopes THIS pass to exactly one thing: "reuse the Envoy NPC pattern,
// gossip branch 1 wired to the same status read step 4 already built" -- i.e. branch 1 only, calling
// the real GuildProgressionMgr::PrintProgressionStatus() the .guildprog progression command (v0.4.0)
// already ships. Branches 2 (achievements), 3 (rewards), and 4 (Death Knight exchange) are
// deliberately NOT stubbed here -- their schemas don't exist yet (build-order steps 6/7/12), and a
// gossip option that opens onto nothing but "not implemented" is worse than not offering it at all.
// Add them here once those steps land; this file's structure (see npc_guild_progression_founder.cpp,
// the pattern this mirrors exactly) already has room for more GPO_ACTION_* cases.
//
// Same "gossip action reuses the exact chat-command backend" discipline as the Envoy: branch 1 calls
// PrintProgressionStatus() directly, the identical function `.guildprog progression` calls, so both
// entry points can never drift apart.
//
// Placement (creature_template only, see the matching SQL migration's own header comment for why
// NO spawn/creature row ships with this pass): one Ondrik per major hub city to start
// (PROGRESSIONSPINEDESIGN.md section 7's "Placement" note), reusing this project's own
// ALREADY-VERIFIED-REAL faction+model values from the existing Envoy rows (990100-990107) rather
// than guessing new ones -- faction and display model are purely cosmetic/interaction-permission
// values, independent of where an NPC is placed, so reusing a confirmed-real pair for a
// differently-located, differently-named NPC introduces no new unverified data.

#include "GuildProgressionMgr.h"

#include "Creature.h"
#include "Group.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Language.h"
#include "Log.h"
#include "Player.h"
#include "QuestDef.h"
#include "ScriptedGossip.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include <array>

namespace
{
    enum GuildProgressionOndrikGossipAction
    {
        GPO_ACTION_STATUS     = GOSSIP_ACTION_INFO_DEF + 1,
        GPO_ACTION_INFO       = GOSSIP_ACTION_INFO_DEF + 2,
        GPO_ACTION_TABARD     = GOSSIP_ACTION_INFO_DEF + 3,
        GPO_ACTION_FORM_GROUP = GOSSIP_ACTION_INFO_DEF + 4,
        GPO_ACTION_FORM_RAID_MC = GOSSIP_ACTION_INFO_DEF + 5,
        GPO_ACTION_FOUND        = GOSSIP_ACTION_INFO_DEF + 6,
        GPO_ACTION_DISMISS      = GOSSIP_ACTION_INFO_DEF + 7,
        GPO_ACTION_FORM_RAID_BWL = GOSSIP_ACTION_INFO_DEF + 8,
        GPO_ACTION_FORM_RAID_ZG  = GOSSIP_ACTION_INFO_DEF + 9,
        GPO_ACTION_CYCLOPS_TOOL  = GOSSIP_ACTION_INFO_DEF + 10,
        GPO_ACTION_GEAR_GUILD    = GOSSIP_ACTION_INFO_DEF + 11,
        GPO_ACTION_GUILD_ENCHANTER = GOSSIP_ACTION_INFO_DEF + 12,
    };

    enum GuildProgressionWorldBuffQuest : uint32
    {
        QUEST_WAR_OFFERING_DRAGONSLAYER = 990340,
        QUEST_WAR_OFFERING_ZANDALAR     = 990341,
        QUEST_WAR_OFFERING_SONGFLOWER   = 990342,
        QUEST_WAR_OFFERING_WARCHIEF     = 990343,
        QUEST_WAR_OFFERING_DIRE_MAUL    = 990344,
    };

    enum GuildProgressionWorldBuffSpell : uint32
    {
        SPELL_RALLYING_CRY_OF_THE_DRAGONSLAYER = 22888,
        SPELL_SPIRIT_OF_ZANDALAR                = 24425,
        SPELL_SONGFLOWER_SERENADE               = 15366,
        SPELL_WARCHIEFS_BLESSING                = 16609,
        SPELL_MOLDARS_MOXIE                     = 22818,
        SPELL_FENGUS_FEROCITY                   = 22817,
        SPELL_SLIPKIKS_SAVVY                    = 22820,
    };

    uint8 ApplyOndrikWorldBuffs(Player* target, std::array<uint32, 3> const& spellIds)
    {
        if (!target || !target->IsAlive() || !target->IsInWorld())
            return 0;

        uint8 applied = 0;
        for (uint32 spellId : spellIds)
        {
            if (!spellId)
                continue;

            // Add the aura directly. Rallying Cry's normal spell script retargets a city-wide
            // broadcast, which is correct for the original event but wrong for this deliberately
            // group-scoped offering. Direct aura application preserves the real buff while keeping
            // Ondrik's reward limited to the paying player's current company. AddAura uses the
            // core's normal refresh-or-create path, so paying again refreshes an existing blessing.
            if (target->AddAura(spellId, target))
                ++applied;
        }
        return applied;
    }
}

// v0.4.9 (PROGRESSIONSPINEDESIGN.md section 0g follow-up -- user: "if it works good but description
// is kinda off, would be better if we click it get the options the npc has ... if not possible this
// is fine"). It IS possible, just not as a menu the ITEM holds on its own: confirmed from this
// project's own core source (NPCHandler.cpp's HandleGossipHelloOpcode and the (commented-out, but
// still the only real implementation on record of) HandleGossipSelectOptionOpcode) that both gossip
// opcodes resolve their guid ONLY through Player::GetNPCIfCanInteractWith -- a live, in-range
// Creature lookup. An Item's own guid can never survive that round trip, so an item can't host an
// independent gossip session end-to-end.
//
// What it CAN do: skip the "walk up and click him" step. The instant item_guild_progression_
// cyclops_eye.cpp's OnUse summons Ondrik, he's a real in-world Creature with a real guid -- so
// opening HIS already-working gossip menu right then, against that real guid, is just triggering
// the exact same OnGossipHello a manual click would fire, one beat earlier. Pulled out to external
// linkage (deliberately NOT in the anonymous namespace above) so both entry points -- a manual
// click on Ondrik, and the item's OnUse -- share this one body and can never drift apart, the same
// "one backend, multiple entry points" discipline this file already uses for
// GuildProgressionMgr::PrintProgressionStatus.
void ShowGuildProgressionOndrikGossip(Player* player, Creature* creature)
{
    ClearGossipMenuFor(player);

    // v0.4.10 (user: "start filling out the cyclops npc with quests ... fill it out with
    // relevant content and rewards up to level 60"). Ondrik now carries the level-milestone
    // quest ladder (data/sql/world/updates/2026_09_02_00_guild_progression_ondrik_quests.sql),
    // real quest_template rows offered/turned in natively rather than through this file's own
    // gossip switch. The standard AzerothCore idiom for a hybrid gossip+questgiver NPC --
    // confirmed real and necessary from this repo's own Player.h (`void PrepareQuestMenu
    // (ObjectGuid guid);`, line 1451) and Unit.h (`IsQuestGiver()` checks
    // UNIT_NPC_FLAG_QUESTGIVER, line 806) -- is to populate the player's quest menu before
    // building the custom gossip options; PlayerTalkClass->SendGossipMenu (which
    // SendGossipMenuFor wraps) then folds both lists into the one packet the client renders as
    // a single window. This is required here specifically because OnGossipHello returning true
    // (as this script's does) skips the core's own default PrepareGossipMenu/SendPreparedGossip
    // path in NPCHandler.cpp's HandleGossipHelloOpcode -- so nothing populates the quest menu
    // unless this script does it itself.
    if (creature->IsQuestGiver())
        player->PrepareQuestMenu(creature->GetGUID());

    // PROGRESSIONSPINEDESIGN.md section 7's gossip menu, branch 1 only this pass:
    //   "1. How's my guild doing? (progression status)"
    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "How's my guild doing?", GOSSIP_SENDER_MAIN, GPO_ACTION_STATUS);
    AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Who are you?", GOSSIP_SENDER_MAIN, GPO_ACTION_INFO);

    // v0.5.4: the Cyclops Eye is now the one front door to Guild Progression. It opens this menu
    // immediately after summoning Ondrik, so moving the Envoy's founding action here puts the
    // function in the item flow without inventing a second item-specific gossip implementation.
    // Existing guild leaders may bind their guild through the same backend; a guildless player
    // receives the normal automatically named progression guild.
    if (!GuildProgressionMgr::Instance().GetGuildByOwner(player->GetGUID().GetCounter()))
        AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Found or bind my Progression Guild",
            GOSSIP_SENDER_MAIN, GPO_ACTION_FOUND);

    // v0.4.11 (user: "if we can can we get the guild form npc to be able to create guild tabard
    // that would be great also so its not hidden away in the city but apart of our guild
    // progression npc"). Only offered to characters actually in a guild -- a guildless
    // character clicking "design our tabard" has nothing to design, so the option simply
    // doesn't appear rather than opening onto an error. Leadership itself is NOT re-checked
    // here (Player::GetGuild()/Guild::GetMember() are real, verified functions -- see
    // OnGossipSelect's GPO_ACTION_TABARD case below for why the leadership check belongs
    // there instead, not in menu construction).
    if (player->GetGuildId())
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Design our guild tabard", GOSSIP_SENDER_MAIN, GPO_ACTION_TABARD);

    // v0.4.12 (user: "we still need the form group function for the guild. The key is it forming
    // a group relative to role, so example if we are damge it need tank healer other damage, if
    // we tank it needs healer and damgage and so forth"). Same "guild-bound only" gate as the
    // tabard option above -- GuildProgressionMgr::FormGroupForOwner already re-checks
    // GetGuildByOwner internally and fails gracefully with its own "no managed guild" message, but
    // there's no reason to offer the option at all to a character with no managed progression
    // guild bound to them in the first place. Unlike the tabard option this isn't leadership-gated
    // -- any member drawing from their own guild's active roster is the whole point of the feature
    // (the user's own examples are phrased from an ordinary raider's point of view: "if we are
    // damge...", not "if I am guild master").
    bool ownsManagedGuild =
        GuildProgressionMgr::Instance().GetGuildByOwner(
            player->GetGUID().GetCounter()) != nullptr;
    if (ownsManagedGuild)
    {
        AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, "Gear My Guild",
            GOSSIP_SENDER_MAIN, GPO_ACTION_GEAR_GUILD);
        AddGossipItemFor(player, GOSSIP_ICON_MONEY_BAG, "Enchant My Equipped Gear",
            GOSSIP_SENDER_MAIN, GPO_ACTION_GUILD_ENCHANTER);
    }

    // Party/raid formation, preparation status, and dismissal are ordinary automation controls
    // in the Cyclops addon. Do not duplicate them in this quest-bearing gossip window: client
    // gossip has a finite option budget, and those buttons were crowding out Ondrik's quests.

    AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Replace my Cyclops Tool",
        GOSSIP_SENDER_MAIN, GPO_ACTION_CYCLOPS_TOOL);

    SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, creature);
}

class npc_guild_progression_ondrik : public CreatureScript
{
public:
    npc_guild_progression_ondrik() : CreatureScript("npc_guild_progression_ondrik") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        ShowGuildProgressionOndrikGossip(player, creature);
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        ClearGossipMenuFor(player);

        switch (action)
        {
            case GPO_ACTION_GUILD_ENCHANTER:
            {
                std::string resultMessage;
                bool ok = GuildProgressionMgr::Instance().EnchantPlayerEquipment(player, resultMessage);
                if (!resultMessage.empty())
                    GuildProgressionMgr::Instance().Tell(player, resultMessage);
                if (ok)
                    creature->Whisper(
                        "Your guild's own enchanter has fitted the strongest improvements they truly know.",
                        LANG_UNIVERSAL, player);
                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_GEAR_GUILD:
            {
                std::string resultMessage;
                bool ok = GuildProgressionMgr::Instance().ReconcileGuildGear(player, resultMessage);
                if (!resultMessage.empty())
                    GuildProgressionMgr::Instance().Tell(player, resultMessage);
                if (ok)
                    creature->Whisper(
                        "I checked every kit against what your company has earned. Nothing borrowed; nothing duplicated.",
                        LANG_UNIVERSAL, player);
                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_CYCLOPS_TOOL:
            {
                constexpr uint32 cyclopsToolItem = 990204;
                if (player->HasItemCount(cyclopsToolItem, 1, false))
                {
                    creature->Whisper("The Eye sees one in your keeping already.", LANG_UNIVERSAL, player);
                }
                else if (player->AddItem(cyclopsToolItem, 1))
                {
                    creature->Whisper(
                        "One tool for every craft. Keep the adventure; remove the errands.",
                        LANG_UNIVERSAL, player);
                }
                else
                {
                    creature->Whisper("Make one space in your bags, then ask me again.", LANG_UNIVERSAL, player);
                }
                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_FOUND:
            {
                uint32 bracket = GuildProgressionMgr::Instance().GetConfig().defaultBracket;
                std::string error;
                if (!GuildProgressionMgr::Instance().FoundOrBindGuild(player, bracket, "default", &error))
                {
                    creature->Whisper(error, LANG_UNIVERSAL, player);
                    return OnGossipHello(player, creature);
                }

                creature->Whisper(
                    "It is done. Your Progression Guild is bound to the Eye; now let us call its roster.",
                    LANG_UNIVERSAL, player);

                // Preserve the Envoy's no-fuss behavior: founding and filling are one operation
                // from the player's point of view, backed by the same manager calls as before.
                std::string fillResult;
                GuildProgressionMgr::Instance().FillRoster(player, 0, &fillResult);
                if (!fillResult.empty())
                    creature->Whisper(fillResult, LANG_UNIVERSAL, player);

                GuildProgressionMgr::Instance().PrintStatus(player);
                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_STATUS:
            {
                // Identical backend to `.guildprog progression` (v0.4.0) -- see this file's own
                // header comment. Handles "no managed guild bound" gracefully on its own already
                // (GuildProgressionMgr::PrintProgressionStatus), so no separate check is needed here.
                GuildProgressionMgr::Instance().PrintProgressionStatus(player);
                CloseGossipMenuFor(player);
                return true;
            }
            case GPO_ACTION_TABARD:
            {
                // v0.4.11. Real client<->server flow, confirmed from this repo's own
                // NPCHandler.cpp: the tabard-design window is opened by a SEPARATE client opcode
                // (CMSG_TABARDVENDOR_ACTIVATE -> WorldSession::HandleTabardVendorActivateOpcode
                // -> WorldSession::SendTabardVendorActivate(guid)), NOT folded into the gossip
                // packet the way quests/vendor lists are. That means Ondrik's OnGossipHello
                // returning true (which blocks the DEFAULT quest-menu/gossip-prepare path, see
                // the PrepareQuestMenu comment above) does NOT block this -- it's a structurally
                // independent opcode this script never touches. Calling
                // WorldSession::SendTabardVendorActivate directly (real, public function,
                // NPCHandler.cpp) is the same real function the core's own opcode handler calls,
                // just invoked one step earlier from our own gossip click instead of a second
                // client-sent packet -- exactly the "trigger the same real entry point" pattern
                // this file already uses for GuildProgressionMgr::PrintProgressionStatus.
                //
                // Guild-master gate: real requirement, confirmed from Guild.cpp's own
                // Guild::HandleSetEmblem (EMBLEM_PRICE = 10 gold, ERR_GUILDEMBLEM_NOTGUILDMASTER
                // if the saving player isn't the guild leader) -- that check fires again,
                // authoritatively, the moment the player actually tries to SAVE a design, no
                // matter what this script does. Checking here first is purely a friendlier
                // whisper instead of a client-side error the player might not understand, using
                // Player::GetGuild() (real, Player.h) + Guild::GetMember()/Member::GetRankId()
                // (real, public, Guild.h) against GR_GUILDMASTER (real, Guild.h) -- the same
                // rank-0-is-guild-master convention the core itself uses.
                Guild* guild = player->GetGuild();
                Guild::Member const* member = guild ? guild->GetMember(player->GetGUID()) : nullptr;
                bool isGuildMaster = member && member->GetRankId() == GR_GUILDMASTER;

                if (!guild || !isGuildMaster)
                {
                    creature->Whisper(
                        "Only your guild master can commission a new tabard design -- have them "
                        "come see me.",
                        LANG_UNIVERSAL, player);
                    return OnGossipHello(player, creature);
                }

                // Real npcflag gate the core's own opcode handler checks too
                // (GetNPCIfCanInteractWith(..., UNIT_NPC_FLAG_TABARDDESIGNER) in
                // HandleTabardVendorActivateOpcode) -- mirrored here as a defensive check since
                // we're calling SendTabardVendorActivate directly rather than going through that
                // handler. See the migration SQL's own header comment for the disclosed caveat on
                // this flag's exact numeric value.
                if (!creature->IsTabardDesigner())
                {
                    creature->Whisper("Hm, I seem to be out of tabard-design supplies right now.",
                        LANG_UNIVERSAL, player);
                    return OnGossipHello(player, creature);
                }

                player->GetSession()->SendTabardVendorActivate(creature->GetGUID());
                CloseGossipMenuFor(player);
                return true;
            }
            case GPO_ACTION_FORM_GROUP:
            {
                // v0.4.12. Real backend, GuildProgressionMgr::FormGroupForOwner (see that
                // function's own header comment in GuildProgressionMgr.h for the full composition
                // rule and the disclosed offline/online-candidate handling boundary). Same
                // "gossip action calls a manager method, whispers the result" pattern this file
                // already uses for GPO_ACTION_STATUS -> PrintProgressionStatus.
                //
                // AiFactory::GetPlayerRoles(player) reads the player's OWN live talent spec, so
                // "relative to role" (the user's own phrasing) means exactly what it says: a tank
                // player gets +healer+3 damage, a healer gets +tank+3 damage, anyone else
                // (including an unspecced/BOT_ROLE_NONE character) gets +tank+healer+2 damage --
                // the composition rule the user described with their own damage/tank examples.
                std::string resultMessage;
                bool ok = GuildProgressionMgr::Instance().FormGroupForOwner(player, resultMessage);

                if (ok)
                {
                    creature->Whisper(
                        "Say no more -- I've sent word to the rest of your party. They'll be with "
                        "you shortly.",
                        LANG_UNIVERSAL, player);
                }
                else if (!resultMessage.empty())
                {
                    GuildProgressionMgr::Instance().Tell(player, resultMessage);
                }
                else
                {
                    creature->Whisper(
                        "I couldn't put a group together for you right now -- try again once "
                        "more of the guild is online.",
                        LANG_UNIVERSAL, player);
                }

                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_FORM_RAID_MC:
            case GPO_ACTION_FORM_RAID_BWL:
            case GPO_ACTION_FORM_RAID_ZG:
            {
                char const* contentKey = action == GPO_ACTION_FORM_RAID_BWL ? "bwl"
                    : action == GPO_ACTION_FORM_RAID_ZG                     ? "zg"
                                                                            : "mc";
                char const* contentName = action == GPO_ACTION_FORM_RAID_BWL ? "Blackwing Lair"
                    : action == GPO_ACTION_FORM_RAID_ZG                      ? "Zul'Gurub"
                                                                             : "Molten Core";
                std::string resultMessage;
                bool ok = GuildProgressionMgr::Instance().FormRaidForOwner(player, contentKey, resultMessage);
                if (ok)
                {
                    creature->Whisper(
                        std::string("The full raid has been summoned for ") + contentName +
                            ". Give them a moment to assemble.",
                        LANG_UNIVERSAL, player);
                }
                else if (!resultMessage.empty())
                    GuildProgressionMgr::Instance().Tell(player, resultMessage);
                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_DISMISS:
            {
                std::string resultMessage;
                bool ok = GuildProgressionMgr::Instance().DismissGroupForOwner(player, resultMessage);
                if (ok)
                    creature->Whisper("Stand down, company. You are dismissed.", LANG_UNIVERSAL, player);
                if (!resultMessage.empty())
                    GuildProgressionMgr::Instance().Tell(player, resultMessage);
                return OnGossipHello(player, creature);
            }
            case GPO_ACTION_INFO:
            {
                // Flavor drawn directly from PROGRESSIONSPINEDESIGN.md section 7's own description
                // of the character (an old campaigner who tracks every guild's climb), not invented
                // fresh here.
                creature->Whisper(
                    "Marshal Ondrik Cyclops. I've watched more guilds climb from level one to the "
                    "Lich King than I care to count, and I keep score on every one of them. Ask how "
                    "yours is doing, and I'll tell you straight -- no dressing it up, no dressing it "
                    "down.",
                    LANG_UNIVERSAL, player);
                return OnGossipHello(player, creature);
            }
            default:
                CloseGossipMenuFor(player);
                return true;
        }
    }

    bool OnQuestReward(Player* player, Creature* creature, Quest const* quest, uint32 /*slot*/) override
    {
        std::array<uint32, 3> spellIds = { 0, 0, 0 };
        char const* offeringName = nullptr;
        switch (quest->GetQuestId())
        {
            case QUEST_WAR_OFFERING_DRAGONSLAYER:
                spellIds[0] = SPELL_RALLYING_CRY_OF_THE_DRAGONSLAYER;
                offeringName = "Dragonslayer offering";
                break;
            case QUEST_WAR_OFFERING_ZANDALAR:
                spellIds[0] = SPELL_SPIRIT_OF_ZANDALAR;
                offeringName = "Zandalar offering";
                break;
            case QUEST_WAR_OFFERING_SONGFLOWER:
                spellIds[0] = SPELL_SONGFLOWER_SERENADE;
                offeringName = "Songflower offering";
                break;
            case QUEST_WAR_OFFERING_WARCHIEF:
                spellIds[0] = SPELL_WARCHIEFS_BLESSING;
                offeringName = "Warchief offering";
                break;
            case QUEST_WAR_OFFERING_DIRE_MAUL:
                spellIds = { SPELL_MOLDARS_MOXIE, SPELL_FENGUS_FEROCITY, SPELL_SLIPKIKS_SAVVY };
                offeringName = "Dire Maul tribute";
                break;
            default:
                return true;
        }

        uint32 playersBuffed = 0;
        uint32 aurasApplied = 0;
        if (Group* group = player->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                uint8 memberAuras = ApplyOndrikWorldBuffs(member, spellIds);
                if (memberAuras)
                {
                    ++playersBuffed;
                    aurasApplied += memberAuras;
                }
            }
        }
        else
        {
            uint8 memberAuras = ApplyOndrikWorldBuffs(player, spellIds);
            if (memberAuras)
            {
                playersBuffed = 1;
                aurasApplied = memberAuras;
            }
        }

        LOG_INFO("module.wowprogression.guildprogression",
            "[GuildProgressionWorldBuff] offering={} quest={} purchaser={} playersBuffed={} aurasApplied={} group={}",
            offeringName, quest->GetQuestId(), player->GetName(), playersBuffed, aurasApplied,
            player->GetGroup() ? player->GetGroup()->GetGUID().ToString() : "none");

        creature->Whisper("The offering is accepted. The Eye's blessing rests upon your company.",
            LANG_UNIVERSAL, player);
        return true;
    }
};

void AddGuildProgressionOndrikScripts()
{
    new npc_guild_progression_ondrik();
}
