#include "ScriptMgr.h"
#include "Chat.h"
#include "WowProgressionVersion.h"

#include <string>

using namespace Acore::ChatCommands;

namespace
{
class cs_wow_progression : public CommandScript
{
public:
    cs_wow_progression() : CommandScript("cs_wow_progression") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable wowProgressionCommands =
        {
            { "guild", HandleGuild, SEC_PLAYER, Console::No },
            { "raid", HandleRaid, SEC_PLAYER, Console::No },
            { "status", HandleStatus, SEC_PLAYER, Console::No },
            { "version", HandleStatus, SEC_PLAYER, Console::No }
        };
        static ChatCommandTable commands =
        {
            { "wowprog", wowProgressionCommands }
        };
        return commands;
    }

private:
    static bool Forward(ChatHandler* handler, Tail arguments, char const* legacyRoot)
    {
        std::string command = legacyRoot;
        if (!arguments.empty())
        {
            command += " ";
            command.append(arguments.data(), arguments.size());
        }
        return handler->ParseCommands(command);
    }

    static bool HandleGuild(ChatHandler* handler, Tail arguments)
    {
        return Forward(handler, arguments, ".guildprog");
    }

    static bool HandleRaid(ChatHandler* handler, Tail arguments)
    {
        return Forward(handler, arguments, ".raidleader");
    }

    static bool HandleStatus(ChatHandler* handler)
    {
        handler->PSendSysMessage(
            "WoW Progression v{} (Raid Leader v{}, Guild Progression v{}).",
            WowProgression::Version, WowProgression::RaidLeaderVersion,
            WowProgression::GuildProgressionVersion);
        handler->SendSysMessage(
            "Unified commands: .wowprog raid <command> and .wowprog guild <command>. "
            "Compatibility aliases .raidleader and .guildprog remain available.");
        return true;
    }
};
}

void AddWowProgressionCommandScripts()
{
    new cs_wow_progression();
}
