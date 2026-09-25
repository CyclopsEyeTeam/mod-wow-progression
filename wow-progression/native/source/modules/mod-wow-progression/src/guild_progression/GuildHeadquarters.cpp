#include "GuildHeadquarters.h"
#include "CustomRoster.h"
#include "GuildProgressionMgr.h"
#include "AiFactory.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "GroupMgr.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "PlayerbotMgr.h"
#include "RandomPlayerbotMgr.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include <boost/bind/placeholders.hpp>
#include <boost/property_tree/json_parser.hpp>

using Acore::ChatCommands::ChatCommandTable;
using Acore::ChatCommands::Console;
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace
{
using Tree = boost::property_tree::ptree;
struct Formation
{
    uint32 id = 0;
    uint32 owner = 0;
    uint32 guild = 0;
    uint32 size = 0;
    std::string name;
    std::string source;
    std::vector<CyclopsRoster::Slot> slots;
};
std::vector<Formation> formations;
std::set<uint32> customGuilds;
std::set<uint32> customOwners;
bool loaded = false;
bool healthy = true;
std::filesystem::path const storePath = "../etc/cyclops-custom-rosters.json";

Tree Encode(Formation const& formation)
{
    Tree tree, slots;
    tree.put("id", formation.id);
    tree.put("owner", formation.owner);
    tree.put("guild", formation.guild);
    tree.put("size", formation.size);
    tree.put("name", formation.name);
    tree.put("source", formation.source);
    for (auto const& slot : formation.slots)
    {
        Tree row;
        row.put("class", slot.playerClass);
        row.put("count", slot.count);
        row.put("role", slot.role);
        slots.push_back({"", row});
    }
    tree.add_child("composition", slots);
    return tree;
}
Formation Decode(Tree const& tree)
{
    Formation formation;
    formation.id = tree.get<uint32>("id", 0);
    formation.owner = tree.get<uint32>("owner", 0);
    formation.guild = tree.get<uint32>("guild", 0);
    formation.size = tree.get<uint32>("size");
    formation.name = tree.get<std::string>("name");
    formation.source = tree.get<std::string>("source");
    for (auto const& row : tree.get_child("composition"))
        formation.slots.push_back({row.second.get<uint32>("class"), row.second.get<uint32>("count"),
            row.second.get<std::string>("role", "any")});
    std::string error = CyclopsRoster::Validate(formation.size, formation.slots);
    if (!error.empty())
        throw std::runtime_error(error);
    if (formation.name.empty() || formation.name.size() > 48 ||
        !std::all_of(formation.name.begin(), formation.name.end(), [](unsigned char c)
        { return c >= 32 && c < 127; }))
        throw std::runtime_error("Use a printable roster name of 1-48 characters.");
    if (formation.source != "guild" && formation.source != "world")
        throw std::runtime_error("Choose progression guild members or eligible world Playerbots.");
    return formation;
}
void Load()
{
    if (loaded)
        return;
    loaded = true;
    try
    {
        if (!std::filesystem::exists(storePath))
            return;
        if (std::filesystem::file_size(storePath) > 1024 * 1024)
            throw std::runtime_error("Formation store exceeds size limit");
        Tree root;
        boost::property_tree::read_json(storePath.string(), root);
        if (root.get<uint32>("version") != 1)
            throw std::runtime_error("Unsupported formation store version");
        for (auto const& row : root.get_child("rosters"))
            formations.push_back(Decode(row.second));
        for (auto const& row : root.get_child("customGuilds"))
            customGuilds.insert(row.second.get_value<uint32>());
        for (auto const& row : root.get_child("customOwners"))
            customOwners.insert(row.second.get_value<uint32>());
    }
    catch (std::exception const& error)
    {
        healthy = false;
        LOG_ERROR("module.wowprogression.guildprogression", "Custom roster store unavailable: {}", error.what());
    }
}
void Save()
{
    if (!healthy)
        throw std::runtime_error("Custom roster storage needs repair; no formation was changed.");
    Tree root, rosterRows, guildRows, ownerRows;
    root.put("version", 1);
    for (auto const& formation : formations)
        rosterRows.push_back({"", Encode(formation)});
    for (uint32 id : customGuilds)
    {
        Tree value;
        value.put_value(id);
        guildRows.push_back({"", value});
    }
    for (uint32 id : customOwners)
    {
        Tree value;
        value.put_value(id);
        ownerRows.push_back({"", value});
    }
    root.add_child("rosters", rosterRows);
    root.add_child("customGuilds", guildRows);
    root.add_child("customOwners", ownerRows);
    std::filesystem::path temporary = storePath.string() + ".tmp";
    std::ofstream stream(temporary, std::ios::trunc);
    boost::property_tree::write_json(stream, root, false);
    stream.flush();
    if (!stream.good())
        throw std::runtime_error("Could not save custom rosters.");
    stream.close();
    std::filesystem::permissions(temporary, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
    std::filesystem::rename(temporary, storePath);
}
std::string Hex(std::string const& text)
{
    char const* digits = "0123456789abcdef";
    std::string result;
    for (unsigned char c : text)
    {
        result += digits[c >> 4];
        result += digits[c & 15];
    }
    return result;
}
std::string Unhex(std::string const& text)
{
    if (text.size() > 2800 || text.size() % 2)
        throw std::runtime_error("Request exceeds the command size limit.");
    auto digit = [](char c) -> uint32
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        throw std::runtime_error("Invalid request encoding.");
    };
    std::string result;
    for (size_t i = 0; i < text.size(); i += 2)
        result += char((digit(text[i]) << 4) | digit(text[i + 1]));
    return result;
}
std::string Role(Player* player)
{
    BotRoles role = AiFactory::GetPlayerRoles(player);
    return role & BOT_ROLE_TANK ? "tank" : role & BOT_ROLE_HEALER ? "healer" : "damage";
}
Tree Reply(std::string const& message, std::string const& state = "done")
{
    Tree reply;
    reply.put("state", state);
    reply.put("message", message);
    return reply;
}
Tree ResolveFormation(Player* owner, GuildProgressionGuild const& guild, Formation const& formation, bool assemble)
{
    if (owner->IsInCombat() || owner->GetMap()->IsDungeon())
        throw std::runtime_error("Leave combat and instances before changing formation.");
    Group* group = owner->GetGroup();
    if (group && (group->GetLeaderGUID() != owner->GetGUID() || group->isLFGGroup() || group->isBGGroup()))
        throw std::runtime_error("You must lead a normal group to assemble this roster.");
    std::set<uint32> canonical;
    auto& manager = GuildProgressionMgr::Instance();
    for (auto const& member : manager.GetMembers(guild.id))
        canonical.insert(member.characterGuidLow);
    // Only the online random-bot pool is considered for world formations. A bot
    // bound to any persistent progression guild is excluded from that source.
    std::vector<CyclopsRoster::Candidate> candidates;
    std::vector<Player*> pool;
    if (formation.source == "guild")
    {
        for (uint32 id : canonical)
            if (Player* bot = ObjectAccessor::FindConnectedPlayer(ObjectGuid(HighGuid::Player, id)))
                pool.push_back(bot);
    }
    else
        for (auto const& entry : RandomPlayerbotMgr::instance().GetAllBots())
            pool.push_back(entry.second);
    for (Player* bot : pool)
    {
        if (!bot || bot == owner || !bot->IsInWorld() || !bot->IsAlive() || bot->IsInCombat() ||
            bot->GetMap()->IsDungeon() || bot->GetTeamId() != owner->GetTeamId() || bot->IsBeingTeleported())
            continue;
        uint32 id = bot->GetGUID().GetCounter();
        if (formation.source == "guild" && !canonical.count(id))
            continue;
        if (formation.source == "world" && (bot->GetGuildId() || canonical.count(id)))
            continue;
        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
        Player* master = ai ? ai->GetMaster() : nullptr;
        if (!ai || (master && master != owner && !PlayerbotsMgr::instance().GetPlayerbotAI(master)) ||
            (bot->GetGroup() && bot->GetGroup() != group))
            continue;
        candidates.push_back({id, bot->getClass(), Role(bot)});
    }
    auto resolved = CyclopsRoster::Resolve(formation.size, formation.slots,
        {owner->GetGUID().GetCounter(), owner->getClass(), Role(owner)}, candidates);
    if (!resolved.error.empty())
        throw std::runtime_error(resolved.error);
    Tree reply = Reply(resolved.Complete() ? "Formation resolved against existing online Playerbots." :
        "Not enough eligible online Playerbots. No group changes or class substitutions were made.",
        resolved.Complete() ? "resolved" : "shortage");
    Tree shortages;
    for (auto const& slot : resolved.shortages)
    {
        Tree row;
        row.put("class", slot.playerClass);
        row.put("role", slot.role);
        row.put("missing", slot.count);
        shortages.push_back({"", row});
    }
    reply.add_child("shortages", shortages);
    reply.put("eligible", resolved.selected.size());
    reply.put("required", formation.size);
    if (!assemble || !resolved.Complete())
        return reply;
    std::set<uint32> selected(resolved.selected.begin(), resolved.selected.end());
    if (group)
        for (auto const& member : group->GetMemberSlots())
            if (!selected.count(member.guid.GetCounter()))
                throw std::runtime_error("Existing group has members outside this exact formation. Leave it first.");
    // Persist the no-credit mode BEFORE any gameplay change. A crash/restart
    // must never turn a custom group into a canonical progression run.
    customGuilds.insert(guild.id);
    customOwners.insert(guild.ownerGuidLow);
    Save();
    manager.ClearPreparedGroupForCustom(guild.ownerGuidLow);
    // Level sync may change a bot's talents. Confirm the exact role composition
    // again before adding anybody; never silently accept a changed role.
    std::vector<CyclopsRoster::Candidate> synced;
    for (uint32 id : resolved.selected)
    {
        if (id == owner->GetGUID().GetCounter())
            continue;
        if (Player* bot = ObjectAccessor::FindConnectedPlayer(ObjectGuid(HighGuid::Player, id)))
        {
            manager.SyncCustomRosterBot(owner, bot);
            synced.push_back({id, bot->getClass(), Role(bot)});
        }
    }
    auto confirmed = CyclopsRoster::Resolve(formation.size, formation.slots,
        {owner->GetGUID().GetCounter(), owner->getClass(), Role(owner)}, synced);
    if (!confirmed.Complete())
        throw std::runtime_error("Level sync changed the available role composition. No members were added. Check availability again.");
    if (!group)
    {
        group = new Group;
        if (!group->Create(owner))
        {
            delete group;
            throw std::runtime_error("Group could not be created. Custom no-credit mode remains protected.");
        }
        sGroupMgr->AddGroup(group);
    }
    if (formation.size > 5 && !group->isRaidGroup())
        group->ConvertToRaid();
    uint32 joined = 1;
    for (uint32 id : resolved.selected)
    {
        if (id == owner->GetGUID().GetCounter())
            continue;
        Player* bot = ObjectAccessor::FindConnectedPlayer(ObjectGuid(HighGuid::Player, id));
        if (!bot)
            continue;
        if (bot->GetGroup() == group || group->AddMember(bot))
        {
            PlayerbotsMgr::instance().GetPlayerbotAI(bot)->SetMaster(owner);
            ++joined;
        }
    }
    // AddMember is a synchronous world-thread operation. No invitation is
    // reported as a completed formation before the actual membership exists.
    return Reply("Custom roster: " + std::to_string(joined) + "/" + std::to_string(formation.size) +
        " assembled. No teleport. Canonical progression credit is disabled until a canonical roster is ready.",
        joined == formation.size ? "done" : "partial");
}
Tree HandleRequest(uint32 ownerGuid, uint32 guildId, std::string const& action, Tree const& payload)
{
    Load();
    if (action == "capabilities")
    {
        Tree reply = Reply("Guild Headquarters backend v1 available.");
        reply.put("version", 1);
        return reply;
    }
    auto& manager = GuildProgressionMgr::Instance();
    auto const* managed = manager.GetGuildByOwner(ownerGuid);
    Guild* guild = managed ? sGuildMgr->GetGuildById(managed->realGuildId) : nullptr;
    if (!managed || !guild || managed->realGuildId != guildId || guild->GetLeaderGUID().GetCounter() != ownerGuid)
        throw std::runtime_error("Selected character is not the owner of this canonical progression guild.");
    if (!healthy)
        throw std::runtime_error("Custom roster storage needs repair before guild actions can continue.");
    if (action == "save")
    {
        Formation formation = Decode(payload);
        if (formation.id)
            throw std::runtime_error("Creating a custom roster cannot overwrite an existing roster.");
        uint32 count = 0, next = 1;
        for (auto const& existing : formations)
        {
            next = std::max(next, existing.id + 1);
            if (existing.owner == ownerGuid)
            {
                ++count;
                if (existing.name == formation.name)
                    throw std::runtime_error("A custom roster already has this name.");
            }
        }
        if (count >= 20)
            throw std::runtime_error("This guild already has 20 saved custom rosters.");
        formation.id = next;
        formation.owner = ownerGuid;
        formation.guild = guildId;
        formations.push_back(formation);
        try { Save(); }
        catch (...) { formations.pop_back(); throw; }
        Tree reply = Reply("Custom roster saved. Canonical progression roster is unchanged.");
        reply.put("rosterId", next);
        return reply;
    }
    if (action == "rename-guild")
    {
        std::string name = payload.get<std::string>("name");
        if (sGuildMgr->GetGuildByName(name) || !guild->SetName(name))
            throw std::runtime_error("Guild name is invalid, unchanged, or already in use.");
        manager.RefreshIdentityNames();
        return Reply("Guild rename accepted; waiting for persistence confirmation.", "verify-guild-name");
    }
    if (action == "rename-member")
    {
        uint32 guidLow = payload.get<uint32>("guid");
        auto const& members = manager.GetMembers(managed->id);
        if (std::none_of(members.begin(), members.end(), [guidLow](auto const& member)
            { return member.characterGuidLow == guidLow; }))
            throw std::runtime_error("Character is not a member of this canonical roster.");
        ObjectGuid guid(HighGuid::Player, guidLow);
        if (ObjectAccessor::FindConnectedPlayer(guid))
            throw std::runtime_error("This member is online. Offline rename is supported; no player was kicked or changed.");
        std::string name = payload.get<std::string>("name");
        if (!normalizePlayerName(name) || ObjectMgr::CheckPlayerName(name) != CHAR_NAME_SUCCESS)
            throw std::runtime_error("Invalid WoW character name.");
        auto* check = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
        check->SetData(0, name);
        if (CharacterDatabase.Query(check))
            throw std::runtime_error("Character name is already in use.");
        auto transaction = CharacterDatabase.BeginTransaction();
        auto* remove = CharacterDatabase.GetPreparedStatement(CHAR_DEL_DECLINED_NAME);
        remove->SetData(0, guidLow);
        transaction->Append(remove);
        auto* rename = CharacterDatabase.GetPreparedStatement(CHAR_UPD_NAME_BY_GUID);
        rename->SetData(0, name);
        rename->SetData(1, guidLow);
        transaction->Append(rename);
        CharacterDatabase.DirectCommitTransaction(transaction);
        sCharacterCache->UpdateCharacterData(guid, name);
        if (auto* member = guild->GetMember(guid))
            member->SetStats(name, member->GetLevel(), member->GetClass(), member->GetGender(), member->GetZoneId(), member->GetAccountId());
        manager.RefreshIdentityNames();
        Tree reply = Reply("Offline member rename accepted; waiting for persistence confirmation.", "verify-member-name");
        reply.put("name", name);
        return reply;
    }
    Player* owner = ObjectAccessor::FindConnectedPlayer(ObjectGuid(HighGuid::Player, ownerGuid));
    if (!owner)
        throw std::runtime_error("Log into WoW on the selected guild owner before resolving or assembling a roster.");
    if (action == "gear")
    {
        std::string message;
        if (!manager.ReconcileGuildGear(owner, message))
            throw std::runtime_error(message);
        return Reply(message.empty() ? "Reconciled equipment against progression already earned." : message);
    }
    if (action == "canonical")
    {
        std::string message;
        if (!manager.FormRaidForOwner(owner, "", message))
            throw std::runtime_error(message);
        return Reply("Canonical raid assembly queued; waiting for the actual group.", "assembling");
    }
    if (action == "status")
    {
        auto const* prepared = manager.GetPreparedGroup(ownerGuid);
        if (!prepared)
            throw std::runtime_error("No canonical assembly is pending.");
        return Reply(prepared->detail, prepared->state == GuildProgressionGroupPreparationState::Ready ? "done" :
            prepared->state == GuildProgressionGroupPreparationState::Failed ? "error" : "assembling");
    }
    if (action == "resolve" || action == "assemble")
    {
        uint32 id = payload.get<uint32>("id");
        auto found = std::find_if(formations.begin(), formations.end(), [&](Formation const& formation)
        { return formation.id == id && formation.owner == ownerGuid && formation.guild == guildId; });
        if (found == formations.end())
            throw std::runtime_error("Saved custom roster not found for this guild.");
        return ResolveFormation(owner, *managed, *found, action == "assemble");
    }
    throw std::runtime_error("Unsupported guild action.");
}
}
namespace GuildHeadquarters
{
bool IsCustomRun(uint32 managedGuildId)
{
    Load();
    return !healthy || customGuilds.count(managedGuildId);
}
void CanonicalReady(uint32 managedGuildId)
{
    Load();
    if (!customGuilds.count(managedGuildId))
        return;
    // The existing prepared-group validator has confirmed all canonical slots,
    // including Main Tank, before we can restore canonical credit.
    customGuilds.erase(managedGuildId);
    if (auto const* guild = GuildProgressionMgr::Instance().GetGuildById(managedGuildId))
        customOwners.erase(guild->ownerGuidLow);
    try { Save(); }
    catch (std::exception const& error)
    {
        customGuilds.insert(managedGuildId);
        if (auto const* guild = GuildProgressionMgr::Instance().GetGuildById(managedGuildId))
            customOwners.insert(guild->ownerGuidLow);
        LOG_ERROR("module.wowprogression.guildprogression", "Could not persist canonical mode: {}", error.what());
    }
}
}
class guild_headquarters_commands : public CommandScript
{
public:
    guild_headquarters_commands() : CommandScript("guild_headquarters_commands") { }
    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commands = {{"cyclopsguild", Handle, SEC_ADMINISTRATOR, Console::Yes}};
        return commands;
    }
    static bool Handle(ChatHandler* handler, std::string request, uint32 owner, uint32 guild,
        std::string action, std::string encoded)
    {
        if (handler->GetSession() || request.size() != 32 || !std::all_of(request.begin(), request.end(),
            [](unsigned char c) { return std::isxdigit(c); }))
            return false;
        Tree reply;
        try
        {
            std::istringstream input(Unhex(encoded));
            Tree payload;
            boost::property_tree::read_json(input, payload);
            reply = HandleRequest(owner, guild, action, payload);
        }
        catch (std::exception const& error)
        {
            reply = Reply(error.what(), "error");
        }
        std::ostringstream output;
        boost::property_tree::write_json(output, reply, false);
        handler->PSendSysMessage("CYCLOPS_GUILD_V1 {} {}", request, Hex(output.str()));
        return true;
    }
};
class guild_headquarters_world : public WorldScript
{
public:
    guild_headquarters_world() : WorldScript("guild_headquarters_world") { }
    void OnStartup() override
    {
        Load();
        GuildProgressionMgr::Instance().RefreshIdentityNames();
        Tree capabilities;
        capabilities.put("version", 1);
        capabilities.put("enabled", GuildProgressionMgr::Instance().GetConfig().enable);
        char const* invocation = std::getenv("INVOCATION_ID");
        capabilities.put("invocation", invocation ? invocation : "");
        try
        {
            boost::property_tree::write_json("../etc/cyclops-guild-capabilities.json.tmp", capabilities);
            std::filesystem::rename("../etc/cyclops-guild-capabilities.json.tmp", "../etc/cyclops-guild-capabilities.json");
        }
        catch (std::exception const& error)
        {
            LOG_ERROR("module.wowprogression.guildprogression", "Could not publish launcher capabilities: {}", error.what());
        }
    }
};
void AddGuildHeadquartersScripts()
{
    new guild_headquarters_commands();
    new guild_headquarters_world();
}
