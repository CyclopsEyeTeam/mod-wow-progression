#include "CustomRoster.h"
#include <cassert>
#include <iostream>
using namespace CyclopsRoster;
int main()
{
    std::vector<Candidate> mages;
    for (uint32_t id = 2; id <= 30; ++id)
        mages.push_back({id, 8, "damage"});
    auto exact = Resolve(30, {{8, 30, "any"}}, {1, 8, "damage"}, mages);
    assert(exact.Complete() && exact.selected.size() == 30);
    mages.pop_back();
    mages.push_back({99, 1, "damage"});
    auto shortfall = Resolve(30, {{8, 30, "any"}}, {1, 8, "damage"}, mages);
    assert(!shortfall.Complete() && shortfall.shortages[0].count == 1);
    assert(shortfall.shortages[0].playerClass == 8);
    assert(std::find(shortfall.selected.begin(), shortfall.selected.end(), 99) == shortfall.selected.end());
    assert(!Resolve(30, {{8, 30, "any"}}, {1, 4, "damage"}, mages).Complete());
    auto roles = Resolve(3, {{8, 1, "any"}, {1, 1, "any"}, {1, 1, "tank"}},
        {1, 8, "damage"}, {{2, 1, "tank"}, {3, 1, "damage"}});
    assert(roles.Complete() && roles.selected[1] == 2);
    auto duplicate = Resolve(3, {{8, 3, "any"}}, {1, 8, "damage"}, {{2, 8, "damage"}, {2, 8, "damage"}});
    assert(!duplicate.Complete() && duplicate.selected.size() == 2);
    assert(!Validate(41, {{8, 41, "any"}}).empty());
    assert(!Validate(5, {{8, 4, "any"}}).empty());
    assert(!Validate(2, {{10, 2, "any"}}).empty());
    std::cout << "Custom roster resolver: exact composition, shortages, roles, owner slot, duplicate prevention passed.\n";
}
