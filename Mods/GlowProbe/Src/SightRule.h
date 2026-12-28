#pragma once

#include <algorithm>
#include <cstdint>

// When an NPC counts as seen. No SDK in here: tools/glow/sight_test.cpp runs the same rule on recordings from the game.

enum class Sight : uint8_t { Unknown, Seen, Blocked };

// The rays' layer hits neither NPCs nor 47, so a ray that hits nothing got to its joint. One is enough.
template <class Points, class CastRay>
bool IsAnyReached(const Points& p_Points, CastRay p_IsHit) {
    return !std::ranges::all_of(p_Points, p_IsHit);
}

// What an NPC counts as. The first answer counts at once. Another one has to come twice in a row, some time apart, so the
// colour doesn't flicker at a wall's edge.
class SteadySight {
public:
    static constexpr double c_HoldSeconds = 0.2;

    void Add(bool p_IsReached, double p_Seconds) {
        const Sight s_Answer = p_IsReached ? Sight::Seen : Sight::Blocked;

        if (m_Sight == Sight::Unknown || s_Answer == m_Sight) {
            m_Sight = s_Answer;
            m_IsDoubted = false;
        }
        else if (!m_IsDoubted) {
            m_IsDoubted = true;
            m_DoubtedSince = p_Seconds;
        }
        else if (p_Seconds - m_DoubtedSince >= c_HoldSeconds) {
            m_Sight = s_Answer;
            m_IsDoubted = false;
        }
    }

    Sight Get() const { return m_Sight; }

private:
    Sight m_Sight = Sight::Unknown;
    bool m_IsDoubted = false;
    double m_DoubtedSince = 0.;
};
