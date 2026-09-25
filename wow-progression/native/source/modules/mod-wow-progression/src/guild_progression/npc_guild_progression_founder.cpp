// npc_guild_progression_founder — the "no fuss" front door to Guild Progression.
//
// One creature_template per starting zone (see data/sql/world/updates/), all bound
// to this single ScriptName. Gossip-only (npcflag = UNIT_NPC_FLAG_GOSSIP), entirely
// code-driven (gossip_menu_id = 0, DEFAULT_GOSSIP_MESSAGE) so no npc_text/gossip_menu
// rows are needed.
//
// This does not duplicate `.guildprog create` -- it calls the exact same
// GuildProgressionMgr::FoundOrBindGuild() the command uses, so both entry points stay
// in lock-step (fix a bug once, it's fixed for the command and the NPC).

#include "GuildProgressionMgr.h"

#include "Creature.h"
#include "Language.h"
#include "Player.h"
#include "ScriptedGossip.h"
#include "ScriptMgr.h"

namespace
{
    enum GuildProgressionFounderGossipAction
    {
        GPF_ACTION_FOUND  = GOSSIP_ACTION_INFO_DEF + 1,
        GPF_ACTION_STATUS = GOSSIP_ACTION_INFO_DEF + 2,
        GPF_ACTION_INFO   = GOSSIP_ACTION_INFO_DEF + 3,
    };
}

class npc_guild_progression_founder : public CreatureScript
{
public:
    npc_guild_progression_founder() : CreatureScript("npc_guild_progression_founder") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        ClearGossipMenuFor(player);

        bool alreadyBound = GuildProgressionMgr::Instance().GetGuildByOwner(player->GetGUID().GetCounter()) != nullptr;

        if (alreadyBound)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Show my Progression Guild status.", GOSSIP_SENDER_MAIN, GPF_ACTION_STATUS);
        }
        else
        {
            AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Found my Progression Guild.", GOSSIP_SENDER_MAIN, GPF_ACTION_FOUND);
        }
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "What is Guild Progression?", GOSSIP_SENDER_MAIN, GPF_ACTION_INFO);

        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, creature);
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        ClearGossipMenuFor(player);

        switch (action)
        {
            case GPF_ACTION_FOUND:
            {
                // Starting-zone NPCs stay "no fuss": the bracket is whatever the
                // server has configured as the entry bracket (GuildProgression.DefaultBracket,
                // 60 unless the admin changed it), never asked as a gossip question.
                uint32 bracket = GuildProgressionMgr::Instance().GetConfig().defaultBracket;
                std::string error;
                if (GuildProgressionMgr::Instance().FoundOrBindGuild(player, bracket, "default", &error))
                {
                    creature->Whisper(
                        "It's done. Your Progression Guild is founded and bound -- your guild roster will grow "
                        "with you as you progress. Speak to me any time to check its status.",
                        LANG_UNIVERSAL, player);

                    // "No fuss" applies here too (Phase 2): whether that call just
                    // founded a brand-new guild OR bound one you already led, fill
                    // its roster on the spot rather than making you go type
                    // .guildprog fill yourself right after. This is the one call
                    // site both branches pass through, so a player who already had
                    // a guild and joins through here gets filled exactly the same
                    // as a player who founded fresh -- neither path is a dead end.
                    std::string fillResult;
                    GuildProgressionMgr::Instance().FillRoster(player, 0, &fillResult);
                    if (!fillResult.empty())
                        creature->Whisper(fillResult, LANG_UNIVERSAL, player);

                    GuildProgressionMgr::Instance().PrintStatus(player);
                }
                else
                {
                    creature->Whisper(error, LANG_UNIVERSAL, player);
                }
                CloseGossipMenuFor(player);
                return true;
            }
            case GPF_ACTION_STATUS:
            {
                GuildProgressionMgr::Instance().PrintStatus(player);
                CloseGossipMenuFor(player);
                return true;
            }
            case GPF_ACTION_INFO:
            {
                creature->Whisper(
                    "Guild Progression keeps a persistent guild at your side -- the same named guildmates "
                    "will level, gear, and clear raids with you all the way from level 60 to 70 to 80. "
                    "Found your guild here, and your roster starts growing with you. I'll pick a name for "
                    "you automatically -- if you'd rather choose your own, use the .guildprog create command "
                    "in chat instead (type .guildprog help create for the exact syntax).",
                    LANG_UNIVERSAL, player);
                return OnGossipHello(player, creature);
            }
            default:
                CloseGossipMenuFor(player);
                return true;
        }
    }
};

void AddGuildProgressionFounderScripts()
{
    new npc_guild_progression_founder();
}
