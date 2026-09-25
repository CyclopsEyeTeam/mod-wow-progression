#ifndef CYCLOPS_CUSTOM_ROSTER_H
#define CYCLOPS_CUSTOM_ROSTER_H

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace CyclopsRoster
{
struct Slot
{
    uint32_t playerClass = 0;
    uint32_t count = 0;
    std::string role = "any";
};
struct Candidate
{
    uint32_t guid = 0;
    uint32_t playerClass = 0;
    std::string role;
};
struct Resolution
{
    std::vector<uint32_t> selected;
    std::vector<Slot> shortages;
    std::string error;
    bool Complete() const { return error.empty() && shortages.empty(); }
};
inline bool ValidClass(uint32_t value)
{
    return (value >= 1 && value <= 9) || value == 11;
}
inline std::string Validate(uint32_t size, std::vector<Slot> const& slots)
{
    if (size < 2 || size > 40 || slots.empty() || slots.size() > 40)
        return "Use 2-40 total players, including your character.";
    uint32_t total = 0;
    for (auto const& slot : slots)
    {
        if (!ValidClass(slot.playerClass) || !slot.count || slot.count > 40 ||
            (slot.role != "any" && slot.role != "tank" && slot.role != "healer" && slot.role != "damage"))
            return "Invalid class, count, or role in the formation.";
        total += slot.count;
    }
    return total == size ? "" : "Class counts must equal total group size, including your character.";
}
inline Resolution Resolve(uint32_t size, std::vector<Slot> slots, Candidate const& owner,
    std::vector<Candidate> candidates)
{
    Resolution result;
    result.error = Validate(size, slots);
    if (!result.error.empty())
        return result;
    // Constrained role slots are filled before unrestricted slots of the same class.
    std::stable_sort(slots.begin(), slots.end(), [](Slot const& left, Slot const& right)
    {
        return left.role != "any" && right.role == "any";
    });
    auto matches = [](Slot const& slot, Candidate const& candidate)
    {
        return slot.playerClass == candidate.playerClass && (slot.role == "any" || slot.role == candidate.role);
    };
    auto ownerSlot = std::find_if(slots.begin(), slots.end(), [&](Slot const& slot) { return matches(slot, owner); });
    if (ownerSlot == slots.end())
    {
        result.error = "Your character must occupy a matching class/role slot. No class will be substituted.";
        return result;
    }
    --ownerSlot->count;
    result.selected.push_back(owner.guid);
    std::set<uint32_t> used{owner.guid};
    std::sort(candidates.begin(), candidates.end(), [](Candidate const& left, Candidate const& right)
    {
        return left.guid < right.guid;
    });
    for (auto& slot : slots)
    {
        for (auto const& candidate : candidates)
        {
            if (!slot.count)
                break;
            if (used.count(candidate.guid) || !matches(slot, candidate))
                continue;
            used.insert(candidate.guid);
            result.selected.push_back(candidate.guid);
            --slot.count;
        }
        if (slot.count)
            result.shortages.push_back(slot);
    }
    return result;
}
}
#endif
