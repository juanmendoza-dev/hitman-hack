// Runs the mod's rule for seen and blocked on answers from outside, for sight_test.py. One line in per NPC and test: its
// number, the time in seconds, and a 1 for each ray that hit something, 0 for each that didn't. One line out: what this
// test says alone, and what the NPC counts as. Both S or B.
#include <iostream>
#include <map>
#include <string>

#include "SightRule.h"

int main() {
    std::map<int, SteadySight> s_Npcs;
    int s_Npc;
    double s_Seconds;
    std::string s_Rays;

    while (std::cin >> s_Npc >> s_Seconds >> s_Rays) {
        const bool s_IsReached = IsAnyReached(s_Rays, [](char p_Ray) { return p_Ray == '1'; });
        s_Npcs[s_Npc].Add(s_IsReached, s_Seconds);
        std::cout << (s_IsReached ? 'S' : 'B') << (s_Npcs[s_Npc].Get() == Sight::Seen ? 'S' : 'B') << '\n';
    }
}
