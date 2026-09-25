#include "RaidLeaderCatalog.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace
{
std::string Normalize(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string out;
    out.reserve(value.size());
    for (char c : value)
    {
        if (std::isalnum(static_cast<unsigned char>(c)))
            out.push_back(c);
    }
    return out;
}

RaidLeaderProfile Native(char const* key, char const* boss, char const* raid, std::string summary = "Playerbots has native encounter handling; Raid Leader observes and avoids overriding it.")
{
    return { key, boss, raid, { boss }, RaidLeaderCoverage::NativeComplete, std::move(summary), "", {}, {}, RaidLeaderDynamicRule::None };
}

RaidLeaderProfile Manual(char const* key, char const* boss, char const* raid, std::string summary, std::string advisory)
{
    return { key, boss, raid, { boss }, RaidLeaderCoverage::ManualGap, std::move(summary), std::move(advisory), {}, {}, RaidLeaderDynamicRule::None };
}
}

std::vector<RaidLeaderProfile> const& GetRaidLeaderProfiles()
{
    static std::vector<RaidLeaderProfile> profiles = []
    {
        std::vector<RaidLeaderProfile> p;

        // Molten Core — current Playerbots guide says all bosses have implemented strategies.
        p.push_back(Native("mc-lucifron", "Lucifron", "Molten Core"));
        auto magmadar = Native("mc-magmadar", "Magmadar", "Molten Core", "Playerbots applies fire resistance; the guide additionally recommends Fear Ward and Tremor support for fear.");
        magmadar.onEngage.push_back({ RaidLeaderSelector::Shamans, "co +tremor", "Guide recommends Shamans use Tremor Totem for Magmadar fear." });
        p.push_back(std::move(magmadar));
        p.push_back(Native("mc-gehennas", "Gehennas", "Molten Core"));
        p.push_back(Native("mc-garr", "Garr", "Molten Core", "Playerbots applies fire resistance and suppresses AoE DPS to reduce simultaneous add explosions."));
        p.push_back(Native("mc-geddon", "Baron Geddon", "Molten Core", "Native strategy moves Living Bomb targets away and retreats from Inferno."));
        p.push_back(Native("mc-shazzrah", "Shazzrah", "Molten Core", "Native strategy keeps ranged bots at maximum useful distance."));
        p.push_back(Native("mc-sulfuron", "Sulfuron Harbinger", "Molten Core", "Native resistance handling; guide suggests Skull marking to focus adds."));
        p.push_back(Native("mc-golemagg", "Golemagg the Incinerator", "Molten Core", "Native strategy suppresses AoE and has off-tanks separate Core Ragers from Golemagg."));
        p.push_back(Native("mc-majordomo", "Majordomo Executus", "Molten Core", "Native resistance handling; guide suggests Skull marking to focus adds."));
        p.push_back(Native("mc-ragnaros", "Ragnaros", "Molten Core"));

        // Blackwing Lair.
        p.push_back(Manual("bwl-razorgore", "Razorgore the Untamed", "Blackwing Lair",
            "Raid Leader assigns an eligible bot to the Orb of Domination and confirms control before Phase 1.",
            "Orb activation and egg destruction are mandatory; progression pauses if bounded interaction retries fail."));
        p.push_back(Native("bwl-vael", "Vaelastrasz the Corrupt", "Blackwing Lair", "Guide reports no special coded strategy or manual bot control required."));
        p.push_back(Native("bwl-broodlord", "Broodlord Lashlayer", "Blackwing Lair", "Guide reports no special coded strategy or manual bot control required."));
        p.push_back(Native("bwl-firemaw", "Firemaw", "Blackwing Lair", "Guide reports no special coded strategy or manual bot control required."));
        p.push_back(Native("bwl-ebonroc", "Ebonroc", "Blackwing Lair", "Guide reports no special coded strategy or manual bot control required."));
        p.push_back(Native("bwl-flamegor", "Flamegor", "Blackwing Lair", "Guide reports no special coded strategy or manual bot control required."));
        p.push_back(Manual("bwl-chromaggus", "Chromaggus", "Blackwing Lair", "Playerbots clears Brood Affliction: Bronze automatically.", "Depending on gear, RTSC/LOS positioning at the doorway may still be needed for breath attacks."));
        RaidLeaderProfile nef = Manual("bwl-nefarian", "Nefarian", "Blackwing Lair", "Playerbots guide lists no complete native encounter strategy.", "Phase 2: position the main tank by the stairs with Nefarian facing away. Phase 3: tank-assist removal helps stop skeleton adds dragging the tank/boss.");
        nef.onEngage.push_back({ RaidLeaderSelector::Shamans, "co +tremor", "Guide explicitly recommends co +tremor on Shamans." });
        nef.dynamicRule = RaidLeaderDynamicRule::NefarianPhase3;
        p.push_back(std::move(nef));

        // Karazhan.
        p.push_back(Native("kara-attumen", "Attumen the Huntsman", "Karazhan", "Native strategy assigns Midnight/Attumen tanks, pauses DPS at transition and stacks non-tanks behind mounted Attumen."));
        p.back().aliases.push_back("Midnight");
        p.push_back(Native("kara-moroes", "Moroes", "Karazhan", "Native strategy marks/prioritizes Moroes adds."));
        p.push_back(Native("kara-maiden", "Maiden of Virtue", "Karazhan", "Native strategy positions tank/ranged and moves Maiden to a healer during Repentance."));
        RaidLeaderProfile opera = Native("kara-opera", "Opera Event", "Karazhan", "Native strategy handles Romulo/Julianne target swaps, Wizard of Oz kill order and Big Bad Wolf positioning/kiting.");
        opera.aliases = { "Romulo", "Julianne", "Dorothee", "Tito", "Roar", "Strawman", "Tinhead", "The Crone", "Big Bad Wolf" };
        p.push_back(std::move(opera));
        RaidLeaderProfile curator = Native("kara-curator", "The Curator", "Karazhan", "Native strategy positions the raid, kills Astral Flares and saves Bloodlust/Heroism for Evocation.");
        curator.onEngage.push_back({ RaidLeaderSelector::AllBots, "co -boost", "Guide recommends disabling other major cooldowns before Curator." });
        curator.dynamicRule = RaidLeaderDynamicRule::CuratorEvocation;
        p.push_back(std::move(curator));
        p.push_back(Native("kara-illhoof", "Terestian Illhoof", "Karazhan", "Native target priority: Demon Chains, Kil'rek, then Illhoof."));
        p.push_back(Manual("kara-aran", "Shade of Aran", "Karazhan", "Native strategy handles spread, Magnetic Pull/Arcane Explosion, Flame Wreath movement stop and Elemental priority.", "If Aran dies while Flame Wreath remains active, the native boss strategy ends; manually keep bots on stay until the aura is gone."));
        p.push_back(Manual("kara-netherspite", "Netherspite", "Karazhan", "Native strategy assigns red/blue/green beam blockers and avoids unassigned beams/Void Zones.", "Player should back up slow beam transitions, especially the Green Beam; Banish phase choice remains manual."));
        p.push_back(Manual("kara-prince", "Prince Malchezaar", "Karazhan", "Native strategy handles Enfeeble/Shadow Nova, Infernal avoidance and saves Bloodlust for phase 3.", "If bots get trapped behind an Infernal, briefly use flee to lead them around it, then remove flee."));
        p.push_back(Manual("kara-nightbane", "Nightbane", "Karazhan", "Native strategy has detailed fixed tank/ranged positions, air-phase stacking, skeleton handling and DPS pauses.", "Human leader still needs to lead bots between the ground and air-phase staging areas at the correct times."));

        // Magtheridon / Gruul.
        p.push_back(Native("mag-magtheridon", "Magtheridon", "Magtheridon's Lair", "Native strategy assigns Channeler tanks, controls Abyssals, assigns cube clickers and times Blast Nova interruptions."));
        p.push_back(Native("gruul-maulgar", "High King Maulgar", "Gruul's Lair", "Native strategy assigns conventional, Mage and Moonkin tanks and role-specific kill priorities."));
        p.push_back(Native("gruul-gruul", "Gruul the Dragonkiller", "Gruul's Lair", "Native strategy uses two tanks and spreads ranged / reacts to Ground Slam before Shatter."));

        // Serpentshrine Cavern.
        p.push_back(Native("ssc-hydross", "Hydross the Unstable", "Serpentshrine Cavern", "Native strategy swaps frost/nature tanks at marks, pauses DPS, misdirects and focuses adds."));
        RaidLeaderProfile lurker = Native("ssc-lurker", "The Lurker Below", "Serpentshrine Cavern", "Native strategy positions tank/ranged, circles Spout and assigns submerged adds.");
        lurker.onEngage.push_back({ RaidLeaderSelector::AllBots, "equip upgrade", "Guide says fishing bots may still have poles equipped when Lurker spawns." });
        p.push_back(std::move(lurker));
        p.push_back(Native("ssc-leotheras", "Leotheras the Blind", "Serpentshrine Cavern", "Native strategy handles Whirlwind retreat, Warlock tank phase, Inner Demons and phase-3 split targets."));
        p.push_back(Native("ssc-karathress", "Fathom-Lord Karathress", "Serpentshrine Cavern", "Native four-tank positioning and role-specific target priorities."));
        p.push_back(Native("ssc-morogrim", "Morogrim Tidewalker", "Serpentshrine Cavern", "Native tank positioning, phase-2 corner move and Murloc-timed Bloodlust."));
        p.push_back(Manual("ssc-vashj", "Lady Vashj", "Serpentshrine Cavern", "Native multi-phase strategy handles Static Shock, add priorities, Tainted Core passing and phase-3 hazards; raid cheats are required for the documented strategy.", "Player remains a valuable backup in dynamic Phase 2. Rare core-passing LOS/stuck cases can still require manual recovery."));

        // Tempest Keep.
        p.push_back(Manual("tk-alar", "Al'ar", "Tempest Keep", "Native strategy rotates tanks across platforms, handles Flame Quills, Embers, Melt Armor swaps and Flame Patch/Dive Bomb avoidance.", "Guide recommends pre-pull staging ranged/third tank below the west platform with nc +stay."));
        p.push_back(Native("tk-voidreaver", "Void Reaver", "Tempest Keep", "Native ranged spread/Arcane Orb avoidance and tank aggro rotation."));
        p.push_back(Native("tk-solarian", "High Astromancer Solarian", "Tempest Keep", "Native Wrath separation, add stacking and phase-2 Fear Ward."));
        RaidLeaderProfile thaladred = Manual("tk-thaladred", "Thaladred the Darkener", "Tempest Keep", "Kael'thas advisor phase: native fixation handling exists.", "Guide warns the last fixated bot can remain behind when Thaladred dies unless follow is sent again.");
        thaladred.onEnd.push_back({ RaidLeaderSelector::AllBots, "follow", "Guide explicitly recommends sending follow after Thaladred dies." });
        p.push_back(std::move(thaladred));
        RaidLeaderProfile kael = Native("tk-kael", "Kael'thas Sunstrider", "Tempest Keep", "Native five-phase strategy handles advisors, legendary weapons, tank assignments, Flame Strikes, Mind Control and Shock Barrier.");
        kael.advisory = "Positioning between advisor phases remains important. Bots that die after legendary weapons may need equip weapon.";
        kael.aliases.insert(kael.aliases.end(), { "Lord Sanguinar", "Grand Astromancer Capernian", "Master Engineer Telonicus" });
        kael.onEngage.push_back({ RaidLeaderSelector::Shamans, "co +tremor", "Guide recommends co +tremor for Sanguinar fear in phases 1 and 3." });
        p.push_back(std::move(kael));

        // Zul'Aman.
        p.push_back(Native("za-akilzon", "Akil'zon", "Zul'Aman", "Native tank positioning, ranged spread and Electrical Storm collapse."));
        p.push_back(Native("za-nalorakk", "Nalorakk", "Zul'Aman", "Native troll/bear tank swaps and ranged spread."));
        p.push_back(Native("za-janalai", "Jan'alai", "Zul'Aman", "Native fire-bomb avoidance, Hatcher marking and ranged spread; manual mark override can be useful."));
        p.push_back(Native("za-halazzi", "Halazzi", "Zul'Aman", "Native Lynx off-tank and Lightning Totem priority."));
        p.push_back(Native("za-malacrass", "Hex Lord Malacrass", "Zul'Aman", "Native add priority and several soul-siphon mechanic reactions."));
        p.push_back(Native("za-zuljin", "Zul'jin", "Zul'Aman", "Native phase-aware positioning, Whirlwind/Cyclone avoidance and phase-5 ranged spread."));

        // Hyjal Summit.
        p.push_back(Native("hyjal-winterchill", "Rage Winterchill", "Hyjal Summit", "Native tank pull, ranged spread and Death and Decay avoidance."));
        p.push_back(Native("hyjal-anetheron", "Anetheron", "Hyjal Summit", "Native Infernal handling and tank/ranged positions."));
        p.push_back(Native("hyjal-kazrogal", "Kaz'rogal", "Hyjal Summit", "Native positioning and DPS-race handling."));
        p.push_back(Native("hyjal-azgalor", "Azgalor", "Hyjal Summit", "Playerbots guide reports implemented boss strategy."));
        p.push_back(Native("hyjal-archimonde", "Archimonde", "Hyjal Summit", "Playerbots guide reports implemented strategy; native logic already coordinates fear/positioning mechanics."));

        // Black Temple.
        p.push_back(Native("bt-najentus", "High Warlord Naj'entus", "Black Temple", "Playerbots guide reports implemented encounter strategy."));
        p.push_back(Native("bt-supremus", "Supremus", "Black Temple", "Playerbots guide reports implemented encounter strategy."));
        p.push_back(Native("bt-akama", "Shade of Akama", "Black Temple", "Native melee priority on Channelers; encounter otherwise straightforward."));
        RaidLeaderProfile reliquary = Native("bt-reliquary", "Reliquary of Souls", "Black Temple", "Native phase-specific distance, healer DPS, Spellsteal and reflection behavior.");
        reliquary.aliases.insert(reliquary.aliases.end(), { "Essence of Suffering", "Essence of Desire", "Essence of Anger" });
        p.push_back(std::move(reliquary));
        p.push_back(Native("bt-gurtogg", "Gurtogg Bloodboil", "Black Temple", "Native tank positioning, ranged Bloodboil rotation and Fel Rage separation."));
        p.push_back(Native("bt-teron", "Teron Gorefiend", "Black Temple", "Native Shadow of Death handling includes Vengeful Spirit play and Construct control."));
        p.push_back(Native("bt-shahraz", "Mother Shahraz", "Black Temple", "Native tank/ranged positions and Fatal Attraction separation."));
        RaidLeaderProfile council = Manual("bt-council", "Illidari Council", "Black Temple", "Native strategy assigns Mage/tank/healer roles and target priorities.", "Guide says pre-pull nc +stay can help the Mage tank establish Zerevor aggro before releasing the raid.");
        council.aliases = { "Gathios the Shatterer", "High Nethermancer Zerevor", "Lady Malande", "Veras Darkshadow" };
        p.push_back(std::move(council));
        p.push_back(Native("bt-illidan", "Illidan Stormrage", "Black Temple", "Extensive native five-phase strategy handles Flames, spread positions, Shadowfiends/Demons, tank swaps and Maiev traps; some mechanics depend on raid cheats."));

        // Wrath guide currently contains explicit details for these encounters only.
        RaidLeaderProfile anub = Manual("naxx-anub", "Anub'Rekhan", "Naxxramas (Wrath)", "Guide reports coded strategy exists but does not document its internals.", "Guide recommends ranged disperse 20 for Impale spacing.");
        anub.onEngage.push_back({ RaidLeaderSelector::Ranged, "disperse set 20", "Guide recommends /ra @ranged disperse set 20." });
        anub.onEnd.push_back({ RaidLeaderSelector::Ranged, "disperse disable", "Return ranged disperse distance to Playerbots default after Anub'Rekhan." });
        p.push_back(std::move(anub));
        p.push_back(Manual("naxx-faerlina", "Grand Widow Faerlina", "Naxxramas (Wrath)", "Guide lists no coded strategy needed.", "Focus boss with Skull; adds are expected to die to AoE."));
        p.push_back(Manual("naxx-maexxna", "Maexxna", "Naxxramas (Wrath)", "Guide lists no coded strategy.", "Manual targeting is recommended for Web Wrap; Bloodlust/Heroism at 30% Frenzy is suggested."));
        p.push_back(Manual("naxx-patchwerk", "Patchwerk", "Naxxramas (Wrath)", "Guide lists no coded strategy.", "Favor more tanks/ranged for Hateful Strike pressure; Bloodlust/Heroism near 5% Frenzy is suggested."));
        RaidLeaderProfile koralon = Manual("voa-koralon", "Koralon the Flame Watcher", "Vault of Archavon", "Native strategy auto-applies fire resistance.", "Guide recommends ranged disperse 6 for Flaming Cinder spacing.");
        koralon.onEngage.push_back({ RaidLeaderSelector::Ranged, "disperse set 6", "Guide recommends /ra @ranged disperse set 6." });
        koralon.onEnd.push_back({ RaidLeaderSelector::Ranged, "disperse disable", "Return ranged disperse distance to Playerbots default after Koralon." });
        p.push_back(std::move(koralon));

        return p;
    }();

    return profiles;
}

std::vector<RaidLeaderRaidFlowProfile> const& GetRaidLeaderRaidFlows()
{
    static std::vector<RaidLeaderRaidFlowProfile> const flows =
    {
        {
            "mc", "Molten Core", 409,
            {
                { "mc-lucifron", 12118, RaidLeaderPullPolicy::MainTankPull, 0 },
                { "mc-magmadar", 11982, RaidLeaderPullPolicy::MainTankPull, 1 },
                { "mc-gehennas", 12259, RaidLeaderPullPolicy::MainTankPull, 2 },
                { "mc-garr", 12057, RaidLeaderPullPolicy::MainTankPull, 3 },
                { "mc-geddon", 12056, RaidLeaderPullPolicy::MainTankPull, 5,
                    RaidLeaderEncounterActivation::None, true },
                { "mc-shazzrah", 12264, RaidLeaderPullPolicy::MainTankPull, 4 },
                { "mc-sulfuron", 12098, RaidLeaderPullPolicy::MainTankPull, 6 },
                { "mc-golemagg", 11988, RaidLeaderPullPolicy::MainTankPull, 7 },
                { "mc-majordomo", 12018, RaidLeaderPullPolicy::ObserveOnly, 8 },
                { "mc-ragnaros", 11502, RaidLeaderPullPolicy::ObserveOnly, 9,
                    RaidLeaderEncounterActivation::RagnarosMajordomoGossip }
            },
            40,
            {
                { "mc-area-lucifron", "Approach to Lucifron", RaidLeaderSubGoalType::Area, 0, 76, "" },
                { "mc-boss-lucifron", "Lucifron", RaidLeaderSubGoalType::Boss, 77, 77, "mc-lucifron" },
                { "mc-area-magmadar", "Approach to Magmadar", RaidLeaderSubGoalType::Area, 78, 89, "" },
                { "mc-boss-magmadar", "Magmadar", RaidLeaderSubGoalType::Boss, 90, 90, "mc-magmadar" },
                { "mc-area-gehennas", "Approach to Gehennas", RaidLeaderSubGoalType::Area, 91, 173, "" },
                { "mc-boss-gehennas", "Gehennas", RaidLeaderSubGoalType::Boss, 174, 174, "mc-gehennas" },
                { "mc-area-garr", "Approach to Garr", RaidLeaderSubGoalType::Area, 175, 206, "" },
                { "mc-boss-garr", "Garr", RaidLeaderSubGoalType::Boss, 207, 207, "mc-garr" },
                { "mc-area-geddon", "Approach to Baron Geddon", RaidLeaderSubGoalType::Area, 208, 243, "" },
                { "mc-boss-geddon", "Baron Geddon", RaidLeaderSubGoalType::Boss, 244, 244, "mc-geddon" },
                { "mc-area-shazzrah", "Approach to Shazzrah", RaidLeaderSubGoalType::Area, 245, 259, "" },
                { "mc-boss-shazzrah", "Shazzrah", RaidLeaderSubGoalType::Boss, 260, 260, "mc-shazzrah" },
                { "mc-area-sulfuron", "Approach to Sulfuron", RaidLeaderSubGoalType::Area, 261, 319, "" },
                { "mc-boss-sulfuron", "Sulfuron Harbinger", RaidLeaderSubGoalType::Boss, 320, 320,
                    "mc-sulfuron" },
                { "mc-area-golemagg", "Approach to Golemagg", RaidLeaderSubGoalType::Area, 321, 374, "" },
                { "mc-boss-golemagg", "Golemagg", RaidLeaderSubGoalType::Boss, 375, 375, "mc-golemagg" },
                { "mc-area-majordomo", "Approach to Majordomo", RaidLeaderSubGoalType::Area, 376, 426, "" },
                { "mc-boss-majordomo", "Majordomo Executus", RaidLeaderSubGoalType::Boss, 427, 427,
                    "mc-majordomo" },
                { "mc-area-ragnaros", "Approach to Ragnaros", RaidLeaderSubGoalType::Area, 428, 603, "" },
                { "mc-boss-ragnaros", "Ragnaros", RaidLeaderSubGoalType::Boss, 604, 604, "mc-ragnaros" }
            }
        },
        {
            "bwl", "Blackwing Lair", 469,
            {
                { "bwl-razorgore", 12435, RaidLeaderPullPolicy::ObserveOnly, 0,
                    RaidLeaderEncounterActivation::RazorgoreOrbAndEggs, false,
                    RaidLeaderProgressionRequirement::Mandatory, true,
                    -7629.6636f, -1027.5193f, 411.37592f, 0.5585674f, 3.0f },
                { "bwl-vael", 13020, RaidLeaderPullPolicy::ObserveOnly, 1,
                    RaidLeaderEncounterActivation::VaelastraszGossip, false,
                    RaidLeaderProgressionRequirement::Mandatory },
                { "bwl-broodlord", 12017, RaidLeaderPullPolicy::MainTankPull },
                { "bwl-firemaw", 11983, RaidLeaderPullPolicy::MainTankPull },
                { "bwl-ebonroc", 14601, RaidLeaderPullPolicy::MainTankPull },
                { "bwl-flamegor", 11981, RaidLeaderPullPolicy::MainTankPull },
                { "bwl-chromaggus", 14020, RaidLeaderPullPolicy::MainTankPull },
                { "bwl-nefarian", 11583, RaidLeaderPullPolicy::ObserveOnly, 7,
                    RaidLeaderEncounterActivation::NefarianGossip }
            },
            40,
            {
                { "bwl-boss-razorgore", "Razorgore", RaidLeaderSubGoalType::Boss, 0, 0, "bwl-razorgore" },
                { "bwl-area-vael", "Approach to Vaelastrasz", RaidLeaderSubGoalType::Area, 1, 13, "" },
                { "bwl-boss-vael", "Vaelastrasz", RaidLeaderSubGoalType::Boss, 14, 14, "bwl-vael" },
                { "bwl-area-broodlord", "Suppression rooms", RaidLeaderSubGoalType::Area, 15, 84, "" },
                { "bwl-boss-broodlord", "Broodlord Lashlayer", RaidLeaderSubGoalType::Boss, 85, 85,
                    "bwl-broodlord" },
                { "bwl-area-firemaw", "Approach to Firemaw", RaidLeaderSubGoalType::Area, 86, 131, "" },
                { "bwl-boss-firemaw", "Firemaw", RaidLeaderSubGoalType::Boss, 132, 132, "bwl-firemaw" },
                { "bwl-area-ebonroc", "Drake laboratory", RaidLeaderSubGoalType::Area, 133, 204, "" },
                { "bwl-boss-ebonroc", "Ebonroc", RaidLeaderSubGoalType::Boss, 205, 205, "bwl-ebonroc" },
                { "bwl-area-flamegor", "Approach to Flamegor", RaidLeaderSubGoalType::Area, 206, 211, "" },
                { "bwl-boss-flamegor", "Flamegor", RaidLeaderSubGoalType::Boss, 212, 212, "bwl-flamegor" },
                { "bwl-area-chromaggus", "Approach to Chromaggus", RaidLeaderSubGoalType::Area, 213, 233, "" },
                { "bwl-boss-chromaggus", "Chromaggus", RaidLeaderSubGoalType::Boss, 234, 234,
                    "bwl-chromaggus" },
                { "bwl-area-nefarian", "Approach to Nefarian", RaidLeaderSubGoalType::Area, 235, 259, "" },
                { "bwl-boss-nefarian", "Nefarian", RaidLeaderSubGoalType::Boss, 260, 262, "bwl-nefarian" }
            }
        }
    };

    return flows;
}

RaidLeaderRaidFlowProfile const* FindRaidLeaderRaidFlow(uint32 mapId)
{
    for (RaidLeaderRaidFlowProfile const& flow : GetRaidLeaderRaidFlows())
        if (flow.mapId == mapId)
            return &flow;
    return nullptr;
}

RaidLeaderEncounterStep const* FindRaidLeaderEncounterStep(std::string const& profileKey)
{
    for (RaidLeaderRaidFlowProfile const& flow : GetRaidLeaderRaidFlows())
        for (RaidLeaderEncounterStep const& encounter : flow.encounters)
            if (encounter.profileKey == profileKey)
                return &encounter;
    return nullptr;
}

RaidLeaderSubGoal const* FindRaidLeaderSubGoal(RaidLeaderRaidFlowProfile const& flow,
    std::string const& subGoalKey)
{
    for (RaidLeaderSubGoal const& subGoal : flow.subGoals)
        if (subGoal.key == subGoalKey)
            return &subGoal;
    return nullptr;
}

RaidLeaderProfile const* FindRaidLeaderProfile(std::string const& creatureName)
{
    std::string needle = Normalize(creatureName);
    if (needle.empty())
        return nullptr;

    for (RaidLeaderProfile const& profile : GetRaidLeaderProfiles())
    {
        for (std::string const& alias : profile.aliases)
        {
            std::string candidate = Normalize(alias);
            if (needle == candidate || (!candidate.empty() && needle.find(candidate) != std::string::npos))
                return &profile;
        }
    }

    return nullptr;
}

char const* RaidLeaderCoverageName(RaidLeaderCoverage coverage)
{
    switch (coverage)
    {
        case RaidLeaderCoverage::NativeComplete: return "native/observe";
        case RaidLeaderCoverage::NativePartial:  return "native/partial";
        case RaidLeaderCoverage::ManualGap:      return "manual-gap overlay";
        default:                                 return "unknown";
    }
}
